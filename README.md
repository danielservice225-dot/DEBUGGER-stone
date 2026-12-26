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

## Desktop GUI

1. Open a PE, ELF or supported Mach-O executable.
2. Review the detected format, architecture, entry point and executable sections.
3. Select an executable section.
4. Disassemble the selected section or inspect the hexadecimal bytes.

The GUI limits file loading to 256 MiB and disassembly to the first 4 MiB of a selected section (4096 instructions). The parser is read-only. Unsupported or malformed files remain available for hexadecimal inspection when they can be read.

## Native Windows debugging with x64dbg

On the development branch, the Windows CI builds the pinned official x64dbg source (including its own GUI and engine) as a separate native application. The Windows installer downloads and bundles that runtime under `tools/x64dbg/`. The Qt desktop app exposes **Debugging → Launch with x64dbg engine** and starts the real `x64dbg.exe`, passing the currently opened file when one is selected. This is a process-level integration, not an in-process Qt widget embedding; x64dbg uses its own Qt 5 runtime while DEBUGGER-stone uses Qt 6. The x64dbg runtime is Windows-only. Linux, macOS and Android still require separate native debugger backends and are not made live debuggers by this integration.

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

APK detection is based on ZIP magic bytes; it does not validate the APK package or its signature. Mach-O support is currently limited to 64-bit thin images, not universal/fat containers. The parser does not yet cover every executable variant or extended ELF numbering. DEBUGGER-stone's own cross-platform core remains a read-only file analyzer. Its Windows installer separately bundles the official x64dbg live debugger as described above; process attach, registers, live memory and breakpoints are provided by that separate Windows application, not by the current Qt 6 analysis window. Android process debugging is not implemented. Use debugging features only on software and systems you own or are authorized to test.

## Roadmap

1. Expand parser fixtures and malformed-file coverage.
2. Validate the Android APK on a physical Redmi 14C.
3. Add platform-specific live-debugging backends with explicit user permissions.
4. Add breakpoints, registers, memory maps, scripting and plugins.
