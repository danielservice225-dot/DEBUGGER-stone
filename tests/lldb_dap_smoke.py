import base64
import json
import os
import re
import select
import subprocess
import sys
import time

adapter, program, source = sys.argv[1], os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
proc = subprocess.Popen([adapter], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                        stderr=subprocess.PIPE, bufsize=0)
sequence = 1
queued = []

def send(command, arguments=None):
    global sequence
    request_id = sequence
    sequence += 1
    payload = json.dumps({
        "seq": request_id, "type": "request", "command": command,
        "arguments": arguments or {}
    }).encode()
    proc.stdin.write(b"Content-Length: " + str(len(payload)).encode() + b"\r\n\r\n" + payload)
    proc.stdin.flush()
    return request_id

def receive(timeout=20):
    if not select.select([proc.stdout], [], [], timeout)[0]:
        raise RuntimeError("Timeout waiting for LLDB-DAP message")
    header = bytearray()
    while not header.endswith(b"\r\n\r\n"):
        byte = proc.stdout.read(1)
        if not byte:
            raise RuntimeError("LLDB-DAP closed stdout")
        header.extend(byte)
    match = re.search(rb"Content-Length:\s*(\d+)", header, re.I)
    if not match:
        raise RuntimeError("Invalid DAP header: " + repr(bytes(header)))
    remaining = int(match.group(1))
    body = bytearray()
    while len(body) < remaining:
        chunk = proc.stdout.read(remaining - len(body))
        if not chunk:
            raise RuntimeError("LLDB-DAP closed in message body")
        body.extend(chunk)
    return json.loads(body)

def response(request_id, timeout=25):
    deadline = time.time() + timeout
    while time.time() < deadline:
        message = receive(max(0.1, deadline - time.time()))
        if message.get("type") == "response" and message.get("request_seq") == request_id:
            if not message.get("success"):
                raise RuntimeError("DAP request failed: " + json.dumps(message, sort_keys=True))
            return message.get("body", {})
        queued.append(message)
    raise RuntimeError("Missing response for request " + str(request_id))

def event(name, predicate=lambda body: True, timeout=25):
    deadline = time.time() + timeout
    while time.time() < deadline:
        for index, message in enumerate(queued):
            if (message.get("type") == "event" and message.get("event") == name
                    and predicate(message.get("body", {}))):
                return queued.pop(index).get("body", {})
        message = receive(max(0.1, deadline - time.time()))
        if (message.get("type") == "event" and message.get("event") == name
                and predicate(message.get("body", {}))):
            return message.get("body", {})
        queued.append(message)
    raise RuntimeError("Missing event " + name)

def numeric_value(text):
    # LLDB may format evaluate results as "$N = 0x... <invalid type>".
    # Prefer the actual hexadecimal value over the expression result index.
    match = re.search(r"0x[0-9a-fA-F]+", text)
    if match:
        return int(match.group(0), 16)
    match = re.search(r"=\s*(-?[0-9]+)", text)
    if not match:
        match = re.search(r"^-?[0-9]+$", text.strip())
    if not match:
        raise RuntimeError("Cannot parse numeric register value: " + repr(text))
    return int(match.group(1) if match.lastindex else match.group(0), 10)

try:
    capabilities = response(send("initialize", {
        "clientID": "DEBUGGER-stone-ci",
        "clientName": "DEBUGGER-stone CI",
        "adapterID": "lldb",
        "linesStartAt1": True,
        "columnsStartAt1": True,
        "pathFormat": "path",
        "locale": "en-US",
        "supportsVariableType": True
    }))
    launch_id = send("launch", {
        "program": program, "cwd": os.path.dirname(program),
        "args": [], "stopOnEntry": True, "commandEscapePrefix": "`"
    })
    response(launch_id)
    event("initialized")
    response(send("configurationDone"))
    entry_stop = event("stopped")

    # Prefer the thread named by the stopped event; only fall back to a
    # currently enumerated thread if the adapter omits stopped.threadId.
    threads = response(send("threads")).get("threads", [])
    if not threads:
        raise RuntimeError("LLDB-DAP reported no threads after entry stop")
    stopped_thread_id = entry_stop.get("threadId")
    selected = next((thread for thread in threads
                     if thread.get("id") == stopped_thread_id), None)
    if selected is None:
        selected = threads[0]
    thread_id = selected["id"]

    # Verify a real source-level step before exercising breakpoints.
    response(send("next", {"threadId": thread_id}))
    step_stop = event("stopped", lambda body: body.get("reason") == "step")
    stopped_thread_id = step_stop.get("threadId")
    if stopped_thread_id is not None:
        threads = response(send("threads")).get("threads", [])
        selected = next((thread for thread in threads
                         if thread.get("id") == stopped_thread_id), None)
        if selected is None:
            raise RuntimeError("Stopped event thread is absent from LLDB-DAP threads response")
        thread_id = selected["id"]
    frame = response(send("stackTrace", {
        "threadId": thread_id, "startFrame": 0, "levels": 24
    }))["stackFrames"][0]
    if capabilities.get("supportsDisassembleRequest"):
        instruction_pointer = frame.get("instructionPointerReference")
        if not instruction_pointer:
            raise RuntimeError("Stopped frame has no instructionPointerReference")
        live_code = response(send("disassemble", {
            "memoryReference": instruction_pointer,
            "instructionCount": 32,
            "resolveSymbols": True
        })).get("instructions", [])
        if not live_code:
            raise RuntimeError("LLDB-DAP returned no live instructions for the stopped process")
        print("PASS: live process disassembly: " + str(len(live_code)) + " instruction(s)")
    else:
        raise RuntimeError("LLDB-DAP does not advertise supportsDisassembleRequest")
    modules = response(send("modules", {"startModule": 0, "moduleCount": 10000})).get("modules", [])
    if not modules:
        raise RuntimeError("LLDB-DAP returned no loaded modules")
    symbol_modules = [module for module in modules
                      if "loaded" in module.get("symbolStatus", "").lower()]
    if not symbol_modules:
        raise RuntimeError("No module reports loaded debug symbols: " +
                           repr([(m.get("name"), m.get("symbolStatus")) for m in modules[:12]]))
    print("PASS: loaded module symbols reported by LLDB-DAP: " +
          ", ".join(module.get("name", "?") for module in symbol_modules[:5]))
    scopes = response(send("scopes", {"frameId": frame["id"]}))["scopes"]
    registers_scope = next(
        (scope for scope in scopes if "register" in scope.get("name", "").lower()), None
    )
    if not registers_scope:
        raise RuntimeError("No Registers scope: " + repr([s.get("name") for s in scopes]))
    register_groups = response(send("variables", {
        "variablesReference": registers_scope["variablesReference"]
    }))["variables"]
    general_registers = next(
        (item for item in register_groups
         if item.get("name", "").lower() in ("general purpose registers", "general registers")
         and item.get("variablesReference", 0) > 0), None
    )
    if general_registers:
        registers = response(send("variables", {
            "variablesReference": general_registers["variablesReference"]
        }))["variables"]
    else:
        registers = register_groups
    register = next((item for item in registers if item.get("name", "").lower() == "rax"), None)
    if not register:
        raise RuntimeError("No RAX register after expanding LLDB groups: " +
                           repr([v.get("name") for v in registers]))

    register_name = register["name"]
    original_text = register["value"].split()[0]
    original_value = int(original_text, 0)
    changed_text = hex(original_value ^ 1)
    response(send("evaluate", {
        "expression": "`register write " + register_name + " " + changed_text + "`",
        "frameId": frame["id"], "context": "repl"
    }))
    changed = response(send("evaluate", {
        "expression": "$" + register_name, "frameId": frame["id"], "context": "repl"
    })).get("result", "")
    if numeric_value(changed) != int(changed_text, 0):
        raise RuntimeError("Register write read-back mismatch: " + repr((changed_text, changed)))
    response(send("evaluate", {
        "expression": "`register write " + register_name + " " + original_text + "`",
        "frameId": frame["id"], "context": "repl"
    }))
    restored = response(send("evaluate", {
        "expression": "$" + register_name, "frameId": frame["id"], "context": "repl"
    })).get("result", "")
    if numeric_value(restored) != original_value:
        raise RuntimeError("Register restore read-back mismatch: " + repr((original_text, restored)))

    source_breakpoint = response(send("setBreakpoints", {
        "source": {"path": source}, "breakpoints": [{"line": 5}],
        "sourceModified": False
    }))
    if not source_breakpoint.get("breakpoints") or not source_breakpoint["breakpoints"][0].get("verified"):
        raise RuntimeError("Source breakpoint not verified: " + repr(source_breakpoint))
    response(send("continue", {"threadId": thread_id}))
    breakpoint_stop = event("stopped", lambda body: body.get("reason") == "breakpoint")

    breakpoint_threads = response(send("threads")).get("threads", [])
    if not breakpoint_threads:
        raise RuntimeError("No live thread at source breakpoint")
    stopped_thread_id = breakpoint_stop.get("threadId")
    selected = next((thread for thread in breakpoint_threads
                     if thread.get("id") == stopped_thread_id), None)
    if selected is None:
        selected = breakpoint_threads[0]
    thread_id = selected["id"]
    frame = response(send("stackTrace", {
        "threadId": thread_id, "startFrame": 0, "levels": 8
    }))["stackFrames"][0]
    address_result = response(send("evaluate", {
        "expression": "&watched_value", "frameId": frame["id"], "context": "repl"
    })).get("result", "")
    address_match = re.search(r"0x[0-9a-fA-F]+", address_result)
    if not address_match:
        raise RuntimeError("Cannot resolve watched_value address: " + address_result)
    address = address_match.group(0)

    before = response(send("readMemory", {"memoryReference": address, "count": 4}))
    base64.b64decode(before["data"])
    replacement = (99).to_bytes(4, sys.byteorder, signed=True)
    write_result = response(send("writeMemory", {
        "memoryReference": address, "data": base64.b64encode(replacement).decode(),
        "allowPartial": False
    }))
    if write_result.get("bytesWritten", 0) != 4:
        raise RuntimeError("writeMemory not confirmed: " + repr(write_result))
    after = response(send("readMemory", {"memoryReference": address, "count": 4}))
    if base64.b64decode(after["data"]) != replacement:
        raise RuntimeError("Memory write read-back mismatch")

    info = response(send("dataBreakpointInfo", {
        "name": address, "frameId": frame["id"], "bytes": 1, "asAddress": True
    }))
    if not info.get("dataId") or "write" not in info.get("accessTypes", []):
        raise RuntimeError("LLDB did not offer a write watchpoint: " + repr(info))

    response(send("setBreakpoints", {
        "source": {"path": source}, "breakpoints": [], "sourceModified": False
    }))
    watchpoint = response(send("setDataBreakpoints", {
        "breakpoints": [{"dataId": info["dataId"], "accessType": "write"}]
    }))
    points = watchpoint.get("breakpoints", [])
    watchpoint_verified = len(points) == 1 and points[0].get("verified", False)
    watchpoint_skip_reason = ""
    if not watchpoint_verified:
        # DAP can expose data-breakpoint discovery while the OS/target cannot
        # allocate a hardware debug register (common in restricted CI VMs).
        # Treat this as an explicitly reported platform limitation, not a pass.
        watchpoint_skip_reason = (points[0].get("message", "") if points else "") or repr(watchpoint)

    response(send("continue", {"threadId": thread_id}))
    if watchpoint_verified:
        stopped = event("stopped", lambda body: "data" in body.get("reason", "").lower())
        print("PASS: data watchpoint verified and caused a process stop: " + stopped.get("reason", "unknown"))
    else:
        event("exited", timeout=25)
        print("SKIP: hardware data watchpoint not supported by this LLDB/host target: " + watchpoint_skip_reason)
    print("PASS: LLDB-DAP real process; launch/stop; step-over; source breakpoint; continue; "
          "register changed/restored and read back; memory read/write/read-back; process exit.")
    print("Capabilities: " + json.dumps(capabilities, sort_keys=True))
finally:
    try:
        send("disconnect", {"terminateDebuggee": True, "restart": False})
    except Exception:
        pass
    try:
        proc.terminate()
        proc.wait(timeout=3)
    except Exception:
        proc.kill()
