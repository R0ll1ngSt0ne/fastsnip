# Building & Packaging FastSnip

## Prerequisites

- **Windows 10 / 11 (x64)**
- **Visual Studio 2022** or **Visual Studio 2022 Build Tools** with the **Desktop development with C++** workload (MSVC v143, Windows 10/11 SDK, CMake, Ninja)
- *(Optional, for building the `.exe` installer)* [**Inno Setup 6**](https://jrsoftware.org/isinfo.php) (`ISCC.exe`)

No third-party C++ packages (vcpkg, Conan, Qt, Boost, etc.) are required — FastSnip builds purely against the Windows SDK (`d3d11`, `dxgi`, `d2d1`, `dwrite`, `windowscodecs`, `dwmapi`, `winmm`).

---

## Quick Local Build & Test

Run the bundled batch script from the repository root:

```cmd
build.cmd
```

Or configure and build manually inside an **x64 Native Tools Command Prompt for VS 2022**:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFASTSNIP_VERSION=1.0.0
cmake --build build
ctest --test-dir build --output-on-failure -V
```

### Outputs
- `build\FastSnip.exe` — statically linked (`/MT`) standalone Release executable (requires zero VC++ Redistributable DLLs)
- `build\fastsnip_tests.exe` — unit tests + live multi-monitor GDI/DXGI capture benchmark

> **Note on running the capture benchmark:** Run `build\fastsnip_tests.exe` from a regular interactive Windows terminal (`Default` desktop) to measure live multi-monitor `BitBlt` and `DXGI Desktop Duplication` burst latency on your GPU. On isolated CI/headless desktops, the test automatically verifies the multi-frame alpha-fix and crop pipeline instead.

---

## Packaging Portable ZIP & Windows Installer

```powershell
powershell -ExecutionPolicy Bypass -File scripts\package_release.ps1 -Version 1.0.0
```

Outputs placed in `dist\`:
- `FastSnip-1.0.0-win64-portable.zip`
- `FastSnip-Setup-1.0.0-x64.exe` *(when Inno Setup 6 is installed; pass `-RequireInstaller` to enforce)*
- `SHA256SUMS.txt`

---

## CI/CD & Cutting a New Release

GitHub Actions automatically builds, tests, and packages both the Inno Setup installer and portable ZIP:

1. **Continuous Integration (`.github/workflows/ci.yml`)**: Runs on every push to `main` and every pull request. Compiles Release x64, runs `ctest`, builds the installer + portable ZIP, and uploads them as workflow artifacts.
2. **Automated Semantic Release (`.github/workflows/release.yml`)**: Triggered automatically on every merge/push to `main` using **Conventional Commits**:
   - `feat:` → bumps minor version (e.g. `v1.1.0` → `v1.2.0`)
   - `fix:` / `perf:` / `refactor:` → bumps patch version (e.g. `v1.2.0` → `v1.2.1`)
   - `feat!:` or `BREAKING CHANGE:` → bumps major version (e.g. `v1.2.0` → `v2.0.0`)
   - `docs:` / `chore:` / `ci:` / `test:` → skips release cleanly
   - Also supports manual tag pushes (`v*.*.*`) and `workflow_dispatch`.
   GitHub Actions injects the computed version into CMake (`VS_VERSION_INFO`) and Inno Setup, runs tests, builds `FastSnip-Setup-<version>-x64.exe`, `FastSnip-<version>-win64-portable.zip`, and `SHA256SUMS.txt`, creates the git tag, and publishes them on **GitHub Releases**.
