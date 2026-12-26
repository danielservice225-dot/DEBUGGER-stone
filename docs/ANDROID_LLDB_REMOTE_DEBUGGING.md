# Android native debugging (ARM64)

This repository now includes a host-side bootstrap script for the Android NDK's
real `lldb-server`. It does not emulate a debugger and it does not bypass
Android's process isolation.

## Requirements

- A physical ARM64 Android device with USB debugging enabled.
- Android platform-tools (`adb`) on the desktop host. The portable Android ZIP includes the ARM64 `lldb-server`; otherwise install the Android NDK.
- A host `lldb-dap` executable on Windows, macOS or Linux. The desktop GUI launches this adapter locally.
- The target app must be a debuggable build installed on the device.
- The host user must have authorized the device through the Android USB prompt.

If using the portable ZIP, keep `android-lldb-attach.sh` and `lldb-server-arm64` in the same directory. Otherwise set `ANDROID_NDK_HOME` to the NDK directory (the directory containing `toolchains/`). Launch the target app before attaching.

From the desktop GUI, choose **Débogage → Connecter un Android via ADB + LLDB...** and provide the package name, optional PID, port, script, Bash command, and host `lldb-dap` command. You can optionally select the local ELF binary to load symbols. The dialog also supports choosing a device serial when more than one device is connected.

For command-line use:

```bash
chmod +x tools/android-lldb-attach.sh
tools/android-lldb-attach.sh com.example.yourdebuggableapp
```

You may pass a PID and port explicitly:

```bash
tools/android-lldb-attach.sh com.example.yourdebuggableapp 12345 5039
```

The script first looks for the bundled `lldb-server-arm64` beside itself, then falls back to the NDK. It copies the ARM64 server into the target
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

## Platform boundary and acceptance status

The Android APK currently provides the Qt application shell and binary-analysis UI; it does not embed a complete on-device LLDB-DAP host. Android's application sandbox also prevents attaching to arbitrary non-debuggable third-party processes. The supported design here is remote debugging of an authorized debuggable Android app from the Windows/macOS/Linux desktop GUI.

The GUI now invokes the ADB helper and starts LLDB-DAP with the documented `attachCommands: ["gdb-remote host:port"]` configuration. The helper verifies an ARM64 device and checks that the selected PID is accessible to the target app UID. This source integration still requires CI compilation and a physical Redmi 14C end-to-end attach test; it must not be treated as device-verified until registers, memory read/write, breakpoints and disassembly are exercised on that phone.
