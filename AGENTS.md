# AGENTS.md — FastSnip Engineering & Release Rules

FastSnip is an ultra-low-latency native C++20 / Direct2D / DXGI Windows desktop screenshot & annotation tool (`R0ll1ngSt0ne/fastsnip`).

## Core Invariants
1. **Zero Bloat & Zero External Dependencies**: Build strictly against the Windows SDK + MSVC `/MT` static CRT (`fastsnip_core` -> `fastsnip_engine` -> `FastSnip`). Never introduce third-party C++ packages, DLLs, or idle background threads.
2. **Instant Startup & Low Idle Footprint**: Keep tray idle CPU at `0%`, keep normal snipping UI uncluttered, and never block the UI thread on disk/network I/O.
3. **General-Purpose Design**: FastSnip must remain 100% project-agnostic — never couple it to any specific downstream game or application.
4. **SOLID OOP & Clean Modularity**: Keep `fastsnip_core` UI-free and unit-testable, separate rendering/capture/storage/review engines in `fastsnip_engine`, and keep UI windows thin by delegating to focused collaborators. Target `< 700` lines per module.
5. **Zero-Warning Builds & Mandatory Tests**: Compile Release x64 with MSVC `/W4 /permissive- /std:c++20` (`build.cmd`), pass 100% of CTest unit/pixel regression tests, and add focused tests in `tests/test_*.cpp` for every new feature or bug fix.
6. **Branch-First Conventional Commits & Full Release Verification**: Never push directly to `main`. Follow `.agents/skills/fastsnip-dev-and-release/SKILL.md` for PRs, CI, Semantic Release, SHA-256 installer verification, silent per-user install, and interactive tray relaunch.
