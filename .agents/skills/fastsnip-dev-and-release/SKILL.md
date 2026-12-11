---
name: fastsnip-dev-and-release
description: >-
  End-to-end FastSnip development, Release x64 build/CTest verification,
  CHANGELOG update, Conventional Commit PR & CI gate, GitHub Semantic Release,
  SHA-256 installer verification, silent per-user Inno Setup install, and
  interactive desktop tray relaunch via cua-driver. MUST read before releasing
  or installing FastSnip updates.
---

# FastSnip Development, Release & Local Install Workflow

Follow this exact end-to-end pipeline whenever shipping a FastSnip feature or bug fix in `C:\Work\fastsnip` (`R0ll1ngSt0ne/fastsnip`).

## 1. Branch, Code, Docs & Local Build Gate
1. Branch off clean `main` (never commit directly to `main`):
   - `git checkout main; git pull --ff-only origin main --tags`
   - `git checkout -b feat/<slug>` (or `fix/<slug>`)
2. Keep FastSnip native C++20 / Win32 / Direct2D with zero third-party deps, zero idle threads, and modular OOP (`fastsnip_core` / `fastsnip_engine` / `FastSnip`).
3. Add or extend focused regression tests in `tests/test_*.cpp`.
4. Update `CHANGELOG.md` with the upcoming SemVer section matching the Conventional Commit bump (`feat:` -> minor, `fix:`/`perf:`/`refactor:` -> patch, `feat!:` -> major), and update `README.md` / `docs/` for user-facing changes.
5. Build Release x64 and run the full test suite:
   ```powershell
   Set-Location C:\Work\fastsnip
   & .\build.cmd
   ```
   Confirm **0 compiler errors**, **0 `/W4` warnings**, and **100% CTest pass**.

## 2. Pull Request & CI Verification
1. Commit with a **Conventional Commit** subject (`feat: ...` or `fix: ...`), push the branch, and open a PR against `main`:
   ```powershell
   git push -u origin <branch>
   gh pr create --base main --head <branch> --title "<conventional title>" --body "<summary + verification>"
   ```
2. Watch GitHub Actions CI (`ci.yml`) until `build-windows-x64` passes:
   ```powershell
   gh pr checks <PR_NUM> --watch --interval 5
   ```

## 3. Squash-Merge & Semantic Release (`release.yml`)
1. Squash-merge using the exact Conventional Commit subject (this drives automatic SemVer calculation in `.github/workflows/release.yml`):
   ```powershell
   gh pr merge <PR_NUM> --squash --delete-branch --subject "<conventional title>"
   ```
2. Wait ~5s, locate the triggered `release.yml` run on `main`, and watch it to completion:
   ```powershell
   Start-Sleep -Seconds 5
   $runId = gh run list --workflow release.yml --branch main --limit 1 --json databaseId --jq ".[0].databaseId"
   gh run watch $runId --exit-status --interval 5
   ```
3. Sync local `main` and fetch the newly created `vX.Y.Z` tag:
   ```powershell
   git checkout main
   git pull --ff-only origin main --tags
   $verTag = git tag --list "v*.*.*" --sort=-v:refname | Select-Object -First 1
   $ver = $verTag.TrimStart("v")
   ```

## 4. Verify SHA-256 & Silently Install Locally
1. Download the published Inno Setup installer and `SHA256SUMS.txt` into `dist\`:
   ```powershell
   gh release download $verTag --dir C:\Work\fastsnip\dist --clobber `
     --pattern "FastSnip-Setup-$ver-x64.exe" --pattern "SHA256SUMS.txt"
   ```
2. Verify the installer SHA-256 strictly matches `SHA256SUMS.txt` before running it:
   ```powershell
   $installer = "C:\Work\fastsnip\dist\FastSnip-Setup-$ver-x64.exe"
   $actualHash = (Get-FileHash $installer -Algorithm SHA256).Hash.ToLowerInvariant()
   $expected = Select-String -Path C:\Work\fastsnip\dist\SHA256SUMS.txt -Pattern ("FastSnip-Setup-" + [regex]::Escape($ver) + "-x64\.exe")
   if (-not ($expected.Line.ToLowerInvariant().Contains($actualHash))) { throw "SHA256 mismatch!" }
   Write-Host "SHA256 VERIFIED: $actualHash"
   ```
3. Stop any running tray process and install silently for the current user (preserving autostart & `.fsnip` file association):
   ```powershell
   Get-Process -Name FastSnip -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
   Start-Sleep -Milliseconds 400
   $p = Start-Process -FilePath $installer `
     -ArgumentList '/CURRENTUSER','/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/CLOSEAPPLICATIONS','/TASKS="autostart,associate"' `
     -Wait -PassThru
   if ($p.ExitCode -ne 0) { throw "Installer failed with exit code $($p.ExitCode)" }
   $fi = Get-Item "$env:LOCALAPPDATA\Programs\FastSnip\FastSnip.exe"
   Write-Host "Installed version: $($fi.VersionInfo.FileVersion) ($($fi.FullName))"
   ```

## 5. Interactive Desktop Tray Relaunch (CRITICAL)
Do **NOT** launch the resident tray app via `run_command` (sandboxed shells run on an isolated `exebox` desktop, not the user's real taskbar/tray!).
Instead, launch the installed binary on the user's interactive desktop via the `cua-driver` MCP tool:
- Tool: `cua-driver:launch_app` with `{"path": "C:\\Users\\micha\\AppData\\Local\\Programs\\FastSnip\\FastSnip.exe"}` (or `%LOCALAPPDATA%\Programs\FastSnip\FastSnip.exe` expanded).
- Then confirm the live tray process (`Id`, `WorkingSet64` MB, `FileVersionInfo.FileVersion`) and report the release link, SHA-256 hash, installed version, and running PID to the user.
