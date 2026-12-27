# Android native debugging (ARM64)

DEBUGGER-stone supports remote native debugging of an Android phone connected
to a Windows, macOS, or Linux computer by USB/ADB. The desktop application
runs LLDB-DAP; the phone runs the real ARM64 lldb-server supplied by the
Android NDK. The Android APK is not the debugger host.

## Requirements

- Android ARM64 phone with USB debugging enabled and the desktop authorized.
- Android Platform-tools (adb) available on the desktop PATH.
- Python 3 available on the desktop PATH.
- Host lldb-dap available on Windows, macOS, or Linux.
- The target application must be a debuggable build installed on the phone.
- The target app must be running before attaching.

The Android portable ZIP contains android_lldb_attach.py and
lldb-server-arm64. Keep both files in the same folder. The helper also
supports an installed NDK: pass its root directory in the GUI or use
--ndk on the command line.

## Attach from DEBUGGER-stone

1. Connect the phone over USB, enable USB debugging, unlock it, and accept
   the computer authorization prompt.
2. Launch the debuggable application on the phone.
3. In the desktop GUI, select **Débogage → Connecter un Android via ADB + LLDB...**.
4. Enter the package name, optional PID, and a free local port (default 5039).
5. If multiple devices are connected, enter the serial shown by adb devices.
6. Select the Python helper, enter the Python 3 command and the host
   lldb-dap command. Select the local ELF file only if you have matching
   unstripped symbols for the installed build.

The helper validates the authorized device and ARM64 ABI, checks that Android
allows run-as for the target package, verifies that the PID belongs to that
app UID, deploys lldb-server, starts its GDB remote stub, and configures
ADB port forwarding. DEBUGGER-stone then starts LLDB-DAP and sends the
gdb-remote 127.0.0.1:PORT attach command.

## Command-line use

    python tools/android_lldb_attach.py com.example.yourdebuggableapp

With an explicit PID, port, device serial, and NDK:

    python tools/android_lldb_attach.py com.example.yourdebuggableapp 12345 5039 --serial DEVICE_SERIAL --ndk /path/to/Android/Sdk/ndk/26.1.10909125

The helper prints diagnostics and leaves the ADB forward active for the
debugging session. Remove it after stopping the session:

    adb forward --remove tcp:5039

## Android security boundary

This workflow is restricted to debuggable applications for which Android's
run-as policy grants access. It does not attach to arbitrary protected
third-party processes and does not bypass Android sandboxing or SELinux.
Do not disable SELinux or root the phone as a workaround.

## Validation status

CI can validate the Python helper, package the ARM64 NDK server, build the
Android APK, and exercise LLDB-DAP against a real Linux process. Those checks
do not replace a physical USB/ADB attach test on the Redmi 14C. The phone test
is only certified after a real session verifies registers, memory read/write,
breakpoints, threads, and disassembly on that device.
