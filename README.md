# DEBUGGER stone

Native C++20 binary-inspection foundation, designed for gradual expansion into a cross-platform debugger.

## Current scope (0.1.0)

- Detects common PE, ELF, Mach-O and ZIP/APK signatures.
- Reports file size and format metadata.
- Generates a bounded, read-only hexadecimal dump.
- CLI tool: `debugger-cli <file> [--hex]`.
- Optional Qt 6 Widgets desktop viewer.
- CTest smoke tests and GitHub Actions builds for Windows, Linux and macOS.

**Important:** APK identification is based on the ZIP signature and is therefore reported as a *possible* APK, not verified package contents. Format detection is signature-level only. This release does not yet attach to processes, disassemble instructions, manage registers, set breakpoints, modify binaries, or bypass licensing/access controls.

## Build

```sh
cmake -S . -B build -DDEBUGGER_STONE_BUILD_GUI=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

To build the desktop interface, install Qt 6 Widgets and configure with `-DDEBUGGER_STONE_BUILD_GUI=ON`.

## Safety

Use future debugging and patch-analysis capabilities only on software and systems you own or are explicitly authorized to test. The current viewer opens files read-only.

## Roadmap

1. Hardened binary parsing with bounds checks and architecture metadata.
2. Disassembly integration behind a portable interface.
3. OS-specific debugging backends (Windows, Linux, macOS).
4. Android device/process tooling as a separate target and permission-aware workflow.
5. Breakpoints, registers, memory maps, scripting and plugin API.
