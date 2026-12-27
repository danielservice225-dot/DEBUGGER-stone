# DEBUGGER stone

Native C++20 binary inspection, executable parsing and read-only disassembly tools.

## Current scope (0.4.0 development)

- Signature detection for PE, ELF, Mach-O and ZIP/APK containers.
- Bounds-checked PE, ELF and 64-bit thin Mach-O parsing.
- Architecture detection, executable-section enumeration and entry-point mapping where available.
- Read-only file metadata and hexadecimal view.
- Capstone disassembly for x86, x64 and ARM64.
- CLI: \`debugger-cli <file> [--hex]\` and \`debugger-cli <file> --disasm <x86|x64|arm64>\`.
- Qt 6 desktop GUI: binary metadata, executable-section selector, virtual addresses and section-based disassembly.
- Qt 6 Android arm64 build target and GitHub Actions validation for Android arm64-v8a.
- Desktop LLDB-DAP client: launch a local executable, stop at entry, continue, pause, step over/into/out, enumerate threads and display stack frames (requires an installed `lldb-dap` executable).

## Desktop GUI

1. Open a PE, ELF or supported Mach-O executable.
2. Review the detected format, architecture, entry point and executable sections.
3. Select an executable section.
4. Disassemble the selected section or inspect the hexadecimal bytes.

The GUI limits file loading to 256 MiB and disassembly to the first 4 MiB of a selected section (4096 instructions). The parser is read-only. Unsupported or malformed files remain available for hexadecimal inspection when they can be read.

## Native Windows debugging with x64dbg

On the development branch, the Windows CI builds the pinned official x64dbg source (including its own GUI and engine) as a separate native application. The Windows installer downloads and bundles that runtime under `tools/x64dbg/`. The Qt desktop app exposes **Débogage → Ouvrir x64dbg officiel (application externe)** and starts the real `x64dbg.exe` on Windows. This is a separate process, not an embedded x64dbg interface. x64dbg uses its own Qt 5 runtime while DEBUGGER-stone uses Qt 6. The desktop app also has an initial LLDB-DAP client for local launch, stop-at-entry, continue, pause, step over/into/out, thread enumeration and stack-trace display. Install LLVM/LLDB and provide the `lldb-dap` executable path when prompted. This is a first functional debugger slice, not yet a complete x64dbg replacement.

The x64dbg engine is intended for debugging software you own or are authorized to test. It does not turn the Android APK or the non-Windows builds into live process debuggers.

## Android / Redmi 14C

The Android build targets \`arm64-v8a\` with Qt 6. It is a static file-analysis application, not an Android live-process debugger. The Android CI job checks whether the application can be cross-compiled; a successful CI build does not replace installation and testing on a physical Redmi 14C.

To build locally, install Qt 6.8.2 for Android, Android SDK platform 35, build-tools 35.0.0, NDK 26.1.10909125, Java 17 and CMake, then configure with the Android NDK CMake toolchain:

    cmake -S . -B build-android \
      -DCMAKE_TOOLCHAIN_FILE="$ANDROID_HOME/ndk/26.1.10909125/build/cmake/android.toolchain.cmake" \
      -DANDROID_ABI=arm64-v8a \
      -DANDROID_PLATFORM=android-26 \
      -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
      -DDEBUGGER_STONE_BUILD_GUI=ON \
      -DDEBUGGER_STONE_BUILD_TESTS=OFF
    cmake --build build-android --target debugger-gui --parallel

## Android validation status (honest current state)

The Android local-debugging controls are an unvalidated prototype. The following status is shown in the Android application itself:

- **Compilation Android of these modifications:** not tested / not yet verified by a successful Android build.
- **Memory read and write on a physical phone:** not tested on the Redmi 14C or another physical Android device.
- **Shizuku integration and debugging other authorized applications:** to be developed; not implemented.

The current ptrace code is only an attempted child-process probe. Its presence in the source or menu is not evidence that it compiles, runs, or can inspect another application. Do not treat Android live debugging as a supported feature until the Android build and physical-device test matrix have passed.

## CLI

    debugger-cli ./program --disasm x64
    debugger-cli ./program --disasm x86
    debugger-cli ./program --disasm arm64
    debugger-cli ./program --hex

## Build (desktop)

Capstone 5.0.3 is fetched by CMake during configuration. A network connection is needed on first configuration unless it is cached.

    cmake -S . -B build -DDEBUGGER_STONE_BUILD_GUI=OFF
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure

For the desktop GUI, install Qt 6 Widgets and configure with \`-DDEBUGGER_STONE_BUILD_GUI=ON\`.

## Limitations and safety

APK detection is based on ZIP magic bytes; it does not validate the APK package or its signature. Mach-O support is currently limited to 64-bit thin images, not universal/fat containers. The parser does not yet cover every executable variant or extended ELF numbering. DEBUGGER-stone's binary parser remains read-only. The LLDB-DAP client currently implements local launch and basic execution control plus thread/stack display; process attach, full process memory maps, a dedicated symbol browser, scripting, plugin API and Android remote debugging are not implemented in the integrated Qt interface yet. The separate official x64dbg process remains available on Windows. Use debugging features only on software and systems you own or are authorized to test.

## Roadmap

1. Complete and test the LLDB-DAP request/event lifecycle, including failures and process termination.
2. Add source and instruction breakpoints, register/variable views, live memory and module maps.
3. Complete the Android ARM64 local ptrace engine and validate it on a physical non-rooted Redmi 14C; then add a permission-checked Shizuku bridge for debuggable targets only.
4. Validate macOS/Linux native sessions and package the matching LLDB runtime where licensing permits.
5. Reproduce the remaining x64dbg panes, symbol handling, scripting and plugin facilities without faking unsupported features.


### LLDB-DAP live inspection panels (initial implementation)

The desktop Qt interface now creates dockable CPU-register, process-memory, loaded-module and source-breakpoint panels backed by LLDB-DAP requests, plus a live disassembly panel:
- CPU registers are requested from the selected stopped stack frame through the DAP `scopes` and `variables` requests (the adapter must expose a Registers scope).
- Memory inspection uses DAP `readMemory` and renders returned bytes in hexadecimal and ASCII. Memory writes use `writeMemory` and are only reported successful after a second `readMemory` returns the exact bytes written.
- Live disassembly uses the DAP `disassemble` request at the stopped frame's instruction pointer, with symbol resolution requested from LLDB-DAP.
- Source breakpoints are sent through DAP `setBreakpoints` for a selected source file and line. This is not a hardware-breakpoint implementation.
- Register refresh is available from the Debugging menu; the first stopped event requests the selected frame's register scope.

This is an initial live-panel integration, not yet a verified x64dbg-equivalent debugger. Runtime behavior depends on LLDB-DAP capabilities and must be validated against a real owned test program. Thread selection, register editing, memory writing, disassembly from live process memory, conditional/hardware breakpoints and a full breakpoint list remain unimplemented.


### LLDB-DAP: memory editing, register editing and watchpoints

The desktop LLDB-DAP client now sends real DAP requests for:
- Memory writes using `writeMemory`, with a 1–4096 byte limit, explicit user confirmation in the UI, and a read-back after a successful response.
- Register edits use LLDB's native `register write` command through the documented LLDB-DAP REPL command-escape prefix, then read the register back and compare the returned value. Values are restricted to decimal or hexadecimal numbers; command text is not accepted from the register editor.
- LLDB data watchpoints through `dataBreakpointInfo` and `setDataBreakpoints`, only when the adapter advertises the required capabilities and verifies the request. A verified data watchpoint is not, by itself, proof that every platform uses a hardware debug register; hardware behavior depends on LLDB's backend, target architecture and available debug resources.

A Linux CI integration job builds a small debug-symbol demonstration program and exercises LLDB-DAP launch, stop, threads, stack, register enumeration and native register-write/read-back, a verified source breakpoint, memory read/write/read-back, then installs a data breakpoint and requires the process to stop because the watched memory is written. This is a real-process integration test for the CI runner architecture only; it does not prove hardware watchpoint support on every OS/CPU. Run `python tools/x64dbg_parity_audit.py --format markdown` to compare the application source against the official x64dbg feature list; source presence is reported separately from runtime test evidence.


## Native live-debugging backend (experimental)

The project also contains a native x86-64 live-debugging backend:
- Linux x86-64: ptrace, process launch, software breakpoints, register inspection, memory read/write with read-back verification, continue and stepping.
- Windows x64: Windows Debug API, process launch, software breakpoints, register inspection, memory read/write, continue and stepping.
- The backend is exposed through include/debugger/live_session.hpp and is covered by debugger-live-tests on supported CI runners.

This native backend is intentionally separate from the Qt GUI LLDB-DAP client. It is not a replacement for LLDB-DAP, does not yet provide general attach-to-process, hardware breakpoints or complete multithreaded debugging, and is not available for macOS or Android. A successful CI build/test is not equivalent to validation on every physical target machine. Windows live tests must pass in GitHub Actions before the Windows engine is considered runtime-validated.


## Static analysis tools

The analysis menu provides ASCII string extraction, direct-call target discovery, and byte-pattern search with `??` wildcards. Search results distinguish file offsets from virtual addresses. These are heuristic static-analysis results, not proof that every function or reference in a binary has been identified. The Android interface exposes the same read-only analysis actions; this does not enable debugging of arbitrary Android applications.
