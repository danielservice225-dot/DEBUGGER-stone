# Android native debugging (ARM64)

This repository now includes a host-side bootstrap script for the Android NDK's
real `lldb-server`. It does not emulate a debugger and it does not bypass
Android's process isolation.

## Requirements

- A physical ARM64 Android device with USB debugging enabled.
- Android platform-tools (`adb`) and an installed Android NDK.
- The target app must be a debuggable build installed on the device.
- The host user must have authorized the device through the Android USB prompt.

Set `ANDROID_NDK_HOME` to the NDK directory (the directory containing
`toolchains/`). Then launch the target app and run:

```bash
chmod +x tools/android-lldb-attach.sh
tools/android-lldb-attach.sh com.example.yourdebuggableapp
```

You may pass a PID and port explicitly:

```bash
tools/android-lldb-attach.sh com.example.yourdebuggableapp 12345 5039
```

The script locates the NDK's ARM64 `lldb-server`, copies it into the target
application's private files directory using `run-as`, starts its GDB remote
stub under that app UID, and forwards the TCP port with ADB.

In another host terminal:

```text
lldb
(lldb) gdb-remote 127.0.0.1:5039
```

After connection, LLDB can inspect the stopped process and expose registers,
threads, memory, and disassembly according to the target and server capabilities.

## Android security boundary

This workflow is intentionally restricted to debuggable applications. It is
not a method for attaching to arbitrary third-party or protected processes.
If `run-as` fails, verify that the package is your own debuggable build. Do not
disable SELinux or root the device as a workaround.

## Current integration boundary

The script is a real host-side ADB/LLDB bootstrap. It is not yet wired into the
DEBUGGER-stone Qt interface, and it does not by itself prove successful attach
on every Android vendor build. The GUI's DAP remote-attach flow and a physical
Redmi 14C end-to-end test remain separate acceptance criteria.
