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