# Android local debugging on a non-rooted device

## Supported security model

DEBUGGER-stone runs on the Android device itself. It must never claim that an ordinary Android application can ptrace every other application's process. Android app UIDs, SELinux domains, ptrace policy, and /proc visibility restrict cross-application inspection.

Three distinct target classes exist:

1. **DEBUGGER-stone itself and processes it launches.** This is the baseline no-root target. A native debugger backend can launch a child process and trace it under the app's own UID, subject to Android linker, executable, and SELinux restrictions.
2. **A separately installed debuggable application.** Android's run-as mechanism can grant the target application's UID for its own debuggable package when invoked by an authorized shell. A normal app process cannot simply impersonate adb shell. An on-device shell bridge such as Shizuku may expose shell-identity execution after the user explicitly starts and authorizes its service. This must be an optional, visible integration, not a hidden privilege escalation.
3. **Arbitrary non-debuggable or protected third-party applications.** Not supported on a stock, non-rooted device. Do not bypass SELinux, exploit vulnerabilities, or advertise unrestricted process attachment.

## Implementation requirements

- Detect Android API level, ABI, app debuggability, and available execution identity before enabling attach actions.
- Make the no-root baseline explicit: self/child-process debugging only.
- Add an optional Shizuku bridge only after the user installs Shizuku, starts its service (for example using Android Wireless debugging), and grants DEBUGGER-stone permission. The bridge must query its actual UID and permissions and fail closed if shell identity is unavailable.
- For a debuggable target, use a shell-identity run-as <package> operation to start the ARM64 NDK lldb-server under the target app UID, after checking that run-as is permitted. Do not try to run lldb-server as the debugger app UID and assume it can ptrace a different app.
- Connect the local GDB Remote Protocol client to the local lldb-server endpoint. Do not require a desktop LLDB-DAP process for on-device mode.
- Keep memory writes and process control disabled until the target attach is confirmed and the user explicitly selects the target process.
- Report permission-denied, package-not-debuggable, SELinux, missing-server, and unsupported-ABI errors separately.

## Validation matrix

| Target | Stock Android, no root | Expected behavior |
|---|---|---|
| DEBUGGER-stone own process | Restricted self inspection; no self-ptrace assumption | Support only operations verified by device tests |
| Child process launched by DEBUGGER-stone | Potentially allowed under same UID | Primary local ptrace backend test target |
| Other app marked debuggable | Not attachable by ordinary app identity alone | Optional Shizuku shell bridge + run-as, subject to Android policy |
| Other app not debuggable | Denied | Explain the platform restriction |
| Protected/system process | Denied | Never attempt privilege bypass |

A successful Android APK build is not proof of ptrace or LLDB operation. Release validation requires a physical non-rooted Android device and tests for attach, stop/continue, register read, memory read/write, breakpoint, thread enumeration, detach, and cleanup. Each test must record the Android version, target package, target debuggable state, execution identity, and result. No feature should be labelled supported until that matrix passes.

## Current implementation status

The Android ARM64 Qt target now includes an initial in-app ptrace probe backend. It forks a disposable child from DEBUGGER-stone, has that child request tracing by its parent, and exposes UI actions for continue, stop, single-step, AArch64 register reads (PTRACE_GETREGSET), and one fixed 64-bit test-memory read/write with read-back verification. Detach terminates this disposable child to avoid leaving a background process. This is a controlled self-test only: it does not attach to another installed application, does not provide a general process picker, and does not yet implement software breakpoints or a general memory-map reader. Android build success alone does not prove runtime ptrace permission.

## Explicit validation status

- Android compilation of the current debugger changes: **not tested / not verified**.
- Memory reading and writing on a physical Android phone: **not tested**.
- Shizuku integration and debugging other explicitly authorized applications: **to be developed; not implemented**.

The in-app status message must retain these exact distinctions until successful build evidence and physical-device test results are recorded. Source code presence is not validation. Do not describe the local ptrace probe as operational on Android until tested on the target device.

## Shizuku integration status and gate

Shizuku is not yet integrated. Before adding its Java/Binder bridge, the Android package must include and pin a reviewed Shizuku API dependency, register the provider correctly, implement permission-request and binder-death handling, and expose only operations actually granted by the shell identity. The first Shizuku milestone must be read-only capability discovery and `run-as` checks for an explicitly selected debuggable package. It must not attempt arbitrary non-debuggable apps or protected/system processes. Do not enable cross-app attach until a physical non-rooted device confirms the effective UID, `run-as` behavior, lldb-server execution, SELinux result, attach/detach and cleanup.
