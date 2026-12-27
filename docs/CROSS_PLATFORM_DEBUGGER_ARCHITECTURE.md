# DEBUGGER-stone — cross-platform debugger port

## Accepted direction

The project is moving from a read-only binary inspector toward a real, multi-platform user-mode debugger. The Windows implementation will be based on the actual x64dbg project and its upstream components where technically appropriate. The existing inspector is retained as a separate analysis subsystem; it is not represented as a live debugger.

## Upstream and license obligations

- Upstream debugger: https://github.com/x64dbg/x64dbg (GPL-3.0).
- Windows debug engine: TitanEngine Community Edition (LGPL-3.0).
- Disassembly: Zydis.
- Assembly: XEDParse and asmjit.
- Import reconstruction: Scylla.
- Other upstream components must retain their individual licenses and notices.

Before redistributing binaries or source, preserve copyright notices, include the applicable license texts, document modifications, and satisfy the corresponding source-offer/source-distribution requirements. A dependency is not relicensed merely because it is integrated here. Review each dependency's current license and compatibility before shipping.

## Platform architecture

| Platform | Debugging backend | Notes |
|---|---|---|
| Windows x64/x86 | x64dbg/TitanEngine-derived Windows backend | Primary full-featured implementation. |
| Linux | LLDB with native Linux process control | Separate backend; Linux permissions and ptrace policy apply. |
| macOS | LLDB with macOS process/debug entitlements | Signing, Hardened Runtime and entitlement constraints apply. |
| Android | NDK LLDB and Android-supported debugging interfaces | App sandbox, debuggable-build status, ABI and device policy constrain attach/debug capabilities. |

A shared Qt front end and platform-neutral debugger API may provide a consistent workflow, but backend capabilities must be reported honestly. Windows-only components such as TitanEngine must not be presented as portable to the other systems.

## Core debugger contract

The backend API must expose capability discovery and explicit results for:
- launch, attach, detach, terminate, continue, pause and single-step;
- software/hardware breakpoints where supported;
- process, thread and module enumeration;
- register contexts by target architecture;
- memory regions, read/write permissions and guarded memory operations;
- live memory read/write subject to target permissions;
- disassembly of target memory;
- stack frames, symbols and source information when available;
- exception/event handling and debugger state transitions.

Unsupported operations must return a clear unsupported/permission error, never simulated success.

## Delivery gates

1. Import and pin upstream source and dependencies with license inventory.
2. Establish a reproducible Windows x64 build from the upstream base.
3. Add DEBUGGER-stone branding and improvements without breaking upstream debugger behavior.
4. Build/test Windows launch, attach, breakpoints, stepping, registers and memory against owned test programs.
5. Add LLDB-backed Linux and macOS adapters and test each on its native runner.
6. Add Android NDK/LLDB adapter; test on an authorized debuggable app and physical ARM64 device.
7. Produce signed/packaged installers only after platform-specific functional tests pass.

## Current baseline (not yet a live debugger)

The existing main branch is a C++20/Qt 6 read-only PE/ELF/Mach-O inspector using Capstone. It does not yet implement process debugging, breakpoints, live registers, live memory, or attach. The new port work is isolated on branch `port/x64dbg-cross-platform`; the default `main` branch is unchanged.

## Security scope

Use only processes and binaries owned by the operator or explicitly authorized for testing. This project is for debugging, reverse engineering and security validation; it must not add features intended to defeat third-party licensing, activation or access controls.
