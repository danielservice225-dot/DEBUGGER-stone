# DEBUGGER stone

Native C++20 binary-inspection foundation, designed for gradual expansion into a cross-platform debugger.

## Current scope (0.2.0)

- Detects common PE, ELF, Mach-O and ZIP/APK signatures.
- Reports file size and format metadata.
- Generates a bounded, read-only hexadecimal dump.
- Capstone-backed instruction disassembly for explicitly selected x86, x64 and ARM64 architectures.
- CLI commands: debugger-cli <file> [--hex] and debugger-cli <file> --disasm <x86|x64|arm64>.
- Optional Qt 6 Widgets desktop viewer.
- CTest checks for ELF detection, hex output, x64 instructions and ARM64 instructions.
- GitHub Actions builds for Windows, Linux and macOS.

## Disassembly usage

The disassembler currently reads at most the first 4096 bytes and decodes at most 256 instructions. It starts at address zero. This is a raw-byte view: it does not yet parse executable sections, resolve entry points, or automatically detect machine architecture. Choose the correct architecture yourself.

Examples:

    debugger-cli ./program --disasm x64
    debugger-cli ./program --disasm x86
    debugger-cli ./program --disasm arm64

Capstone 5.0.3 is fetched by CMake during configuration, so a network connection is required on the first configure unless the dependency is already cached.

## Build

    cmake -S . -B build -DDEBUGGER_STONE_BUILD_GUI=OFF
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure

To build the desktop interface, install Qt 6 Widgets and configure with DEBUGGER_STONE_BUILD_GUI=ON.

## Important limitations

APK identification is based on the ZIP signature and is therefore reported as a possible APK, not verified package contents. Binary format detection remains signature-level only. Disassembly is raw-byte based and requires an explicit architecture. This release does not yet attach to processes, inspect live registers or memory, manage breakpoints, modify binaries, or bypass licensing/access controls. The GUI currently displays metadata and a hex view; disassembly is currently available in the CLI.

## Safety

Use debugging and patch-analysis capabilities only on software and systems you own or are explicitly authorized to test. The current viewer and disassembler open files read-only.

## Roadmap

1. Hardened binary parsing with bounds checks, architecture metadata and executable-section discovery.
2. Integrate disassembly into the Qt interface and map file offsets to virtual addresses.
3. OS-specific debugging backends (Windows, Linux, macOS).
4. Android device/process tooling as a separate target and permission-aware workflow.
5. Breakpoints, registers, memory maps, scripting and plugin API.