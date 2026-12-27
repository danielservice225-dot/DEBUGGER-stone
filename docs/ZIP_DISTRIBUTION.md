# DEBUGGER-stone — ZIP distribution policy

## User-facing format

The primary release format is a portable ZIP archive, following the familiar extract-and-run workflow used by x64dbg. Do not require an installer for the standard distribution.

## Planned release archives

| Target | Archive | Contents |
|---|---|---|
| Windows x64 | `DEBUGGER-stone-Windows-x64.zip` | GUI executable, required runtime/dependency DLLs, plugins directory, licenses, README |
| Linux x64 | `DEBUGGER-stone-Linux-x64.zip` | GUI executable, required shared libraries or documented runtime requirements, plugins directory, licenses, README |
| macOS universal or per-architecture | `DEBUGGER-stone-macOS-<arch>.zip` | app bundle or portable app layout, required non-system dependencies, licenses, README |
| Android ARM64 | `DEBUGGER-stone-Android-arm64.zip` | signed APK, SHA256SUMS, licenses, install/readme instructions |

The macOS release may be split into Apple Silicon and Intel archives if a verified universal build is not practical. Android users install the APK contained in the ZIP; Android does not launch a desktop-style executable directly from an extracted archive.

## Archive layout

Desktop archives should use a predictable structure:

```
DEBUGGER-stone/
  debugger-stone[.exe]
  plugins/
  scripts/
  licenses/
  README.txt
  VERSION
```

Include only dependencies required by the build and permitted by their licenses. Do not bundle operating-system components that must be supplied by the platform.

## Build and release requirements

- Build each platform on a native or officially supported CI runner.
- Package only after the corresponding build and functional test jobs pass.
- Include version, target architecture, build commit and dependency/license inventory.
- Generate SHA-256 checksums for every archive.
- Keep debug symbols as a separate optional symbols archive where practical.
- Publish archives as GitHub Release assets; CI artifacts are for validation and are not stable public releases.
- Never label a cross-compiled artifact as device-tested until it has been installed and tested on the actual target device.

## Current status

This file specifies the intended distribution contract. It does not claim that these archives currently exist. The current project baseline is still a read-only binary inspector; live-debugger functionality and platform-specific release packaging must be implemented and verified before publishing production ZIPs.
