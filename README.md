# DEBUGGER stone

Native C++20 binary inspection, executable parsing and early disassembly tools.

## Current scope (0.3.0)

- Signature detection for PE, ELF, Mach-O and ZIP/APK.\n- Bounds-checked PE, ELF and 64-bit thin Mach-O parser with architecture detection, executable-section enumeration and entry-point mapping where available.
- File metadata and bounded read-only hexadecimal dump.
- Capstone disassembly for explicitly selected x86, x64 and ARM64 architectures.
- CLI: `debugger-cli <file> [--hex]` and `debugger-cli <file> --disasm <x86|x64|arm64>`.
- Qt 6 desktop interface: open a file, display metadata/hex, select an architecture and disassemble.
- GitHub Actions builds the core on Windows, Linux and macOS and the Qt interface on Linux.

## Desktop GUI

1. Open a binary using **File → Open**.
2. Select x86, x64 or ARM64.
3. Choose **Désassembler** or **Vue hexadécimale**.

The GUI and CLI currently decode at most the first 4096 bytes and at most 256 instructions. The base address is zero. The architecture is selected manually; the parser API now exposes executable sections and entry-point mappings; automatic GUI/CLI disassembly integration is the next step.

## CLI

    debugger-cli ./program --disasm x64
    debugger-cli ./program --disasm x86
    debugger-cli ./program --disasm arm64
    debugger-cli ./program --hex

## Build

Capstone 5.0.3 is fetched by CMake during configuration. A network connection is needed on first configuration unless it is cached.

    cmake -S . -B build -DDEBUGGER_STONE_BUILD_GUI=OFF
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure

For the desktop application, install Qt 6 Widgets and configure with `-DDEBUGGER_STONE_BUILD_GUI=ON`.

## Limitations and safety

APK detection is based on ZIP magic bytes and is not package validation. Mach-O currently supports 64-bit thin images, not universal/fat containers. Disassembly is raw-byte based and requires a manually selected architecture. This is not yet a live process debugger: process attach, registers, live memory, breakpoints, executable-section parsing, and Android device debugging are not implemented. The application reads files without modifying them. Use it only on software and systems you own or are authorized to test.

## Roadmap

1. Parse PE/ELF/Mach-O headers and executable sections safely.
2. Map file offsets to virtual addresses and locate entry points.
3. Add OS-specific live-debugging backends.
4. Develop Android tooling as a separate permission-aware target.
5. Add breakpoints, registers, memory maps, scripting and plugins.