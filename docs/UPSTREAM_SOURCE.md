# Upstream debugger source integration

This repository tracks the upstream x64dbg source as a pinned Git submodule.

- Upstream: https://github.com/x64dbg/x64dbg
- Upstream branch at integration time: `development`
- Pinned upstream commit: `e77968e1d34efdda59ca50260a4d1dcfdfbca5fa`
- Location after recursive clone: `vendor/x64dbg/`
- Upstream license: GPL-3.0 with project-specific additional terms in its LICENSE file.

## Clone the complete source tree

Use a recursive clone so the x64dbg repository and its own submodules are retrieved:

```sh
git clone --recurse-submodules https://github.com/danielservice225-dot/DEBUGGER-stone.git
cd DEBUGGER-stone
git checkout port/x64dbg-cross-platform
git submodule update --init --recursive
```

If the repository was cloned without submodules, run:

```sh
git submodule update --init --recursive
```

## Platform scope

The upstream x64dbg project is a Windows user-mode debugger. Its source is the reference implementation and Windows debugger base; it is not itself a macOS, Linux, or Android debugger. The cross-platform product requires separate native debug backends and platform-specific builds. The existing Qt/Capstone analyzer remains separate until a tested integration is implemented.

## Licensing

Keep the upstream LICENSE and all notices intact in `vendor/x64dbg/`. Keep each nested dependency's own license and notices. Do not assume every nested dependency has the same license. Before redistributing a combined binary or source package, generate and review a complete third-party license inventory and comply with the applicable source, notice, and distribution requirements.

## Verification status

Adding this submodule pins and exposes upstream source to recursive clones. It does not claim that the upstream project has been ported, integrated with the current GUI, built, or tested on all target platforms.
