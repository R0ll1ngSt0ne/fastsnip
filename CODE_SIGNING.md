# Code Signing Policy

## Overview

Official Windows binaries and installers for **FastSnip** are intended to be digitally signed via **SignPath** so users and Windows Defender SmartScreen can verify publisher authenticity and ensure binaries have not been tampered with since build time.

- **Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).**

## What Gets Signed

Only official release artifacts built cleanly from the public `R0ll1ngSt0ne/fastsnip` repository on GitHub-hosted Windows runners are submitted for production signing:

1. **Inner application binaries:** `FastSnip.exe` and `FastSnipShellExt.dll` (bundled inside both the Inno Setup installer and the Portable ZIP).
2. **Windows Installer:** `FastSnip-Setup-<version>-x64.exe` (built by Inno Setup 6 using the signed inner binaries from Stage 1).

Pull request previews, forked builds, and binaries compiled on local developer workstations are **never** signed with the production certificate.

## Build, Verification & Approval Pipeline

- All release builds execute exclusively on GitHub-hosted `windows-latest` runners via [`.github/workflows/release.yml`](.github/workflows/release.yml) from commits on the protected `main` branch or signed/verified release tags (`v*.*.*`).
- Every build runs the full native CTest unit test suite (`FastSnipUnitTests`) before packaging or signing.
- Release artifacts are uploaded through `actions/upload-artifact@v4` so SignPath independently verifies build origin (`github-artifact-id`) directly with GitHub before signing via its Hardware Security Module (HSM).
- Production signing requests require authorization under the project's SignPath `release-signing` policy and maintainer multi-factor authentication (MFA) on both GitHub and SignPath.
- After signing, the release workflow verifies every Authenticode signature (`Get-AuthenticodeSignature` status `Valid`) and computes `SHA256SUMS.txt` over the final signed artifacts.

## Team Roles

- **Author, Committer & Reviewer:** Michael Kostukov (`@R0ll1ngSt0ne`)
- **Signing Approver:** Michael Kostukov (`@R0ll1ngSt0ne`)

All external pull requests require explicit code review by a project maintainer before merging to `main`.

## Privacy Policy

FastSnip is a local-first native desktop utility and **does not collect, store, or transmit personal data, telemetry, analytics, crash reports, or screenshots to any external server**.

- **Zero Telemetry:** No analytics SDKs, crash-reporting endpoints, or background tracking exist anywhere in the codebase.
- **Optional Update Check:** FastSnip includes a lightweight, rate-limit-free update check that performs at most one anonymous HTTPS `HEAD` request every 24 hours to `https://github.com/R0ll1ngSt0ne/fastsnip/releases/latest` (reading only the `Location` redirect header to compare release tag versions). No user or machine identifiers are sent, and automatic update checking can be disabled at any time in **Settings → Updates & About → Automatically check for updates**.
- **User-Requested URLs:** FastSnip only downloads remote images when explicitly invoked by the user (e.g., passing an `http(s)://` URL via CLI or Visual Review Mode).
- **Clean Uninstall:** The Inno Setup installer registers a standard Windows uninstaller (`Apps & Features`) that cleanly removes binaries, per-user `.fsnip` file associations, the Explorer thumbnail shell extension registration, and optional startup entries.

## Verifying Official Releases

To verify a downloaded installer or executable on Windows PowerShell:

```powershell
Get-AuthenticodeSignature .\FastSnip-Setup-*-x64.exe | Format-List Status, SignerCertificate, TimeStamperCertificate
Get-FileHash .\FastSnip-Setup-*-x64.exe -Algorithm SHA256
```

Compare the SHA-256 hash against `SHA256SUMS.txt` attached to the matching [GitHub Release](https://github.com/R0ll1ngSt0ne/fastsnip/releases).

## Reporting a Security or Signing Issue

If you encounter a binary signed with this certificate that does not match an official release on `R0ll1ngSt0ne/fastsnip`, or suspect any security issue, please open an issue on [GitHub Issues](https://github.com/R0ll1ngSt0ne/fastsnip/issues) immediately.

---

## Maintainer Setup Guide (SignPath Foundation Onboarding)

The release workflow (`.github/workflows/release.yml`) is pre-wired for two-stage SignPath signing and automatically activates once configured:

1. **Apply at SignPath Foundation:** Submit the free OSS application at [https://signpath.org/apply/](https://signpath.org/apply/) referencing:
   - Repository: `https://github.com/R0ll1ngSt0ne/fastsnip` (MIT License)
   - Code Signing Policy: `https://github.com/R0ll1ngSt0ne/fastsnip/blob/main/CODE_SIGNING.md`
2. **Install the SignPath GitHub App:** Grant access to `R0ll1ngSt0ne/fastsnip` (required by `signpath/github-action-submit-signing-request@v3`).
3. **Configure SignPath Project (`fastsnip`):**
   - Create signing policy **`release-signing`** linked to the GitHub Actions trusted build system (`main` / `v*.*.*`).
   - Create two Artifact Configurations (or use SignPath's defaults and override slugs via repo variables):
     - **`fastsnip-binaries`** — Authenticode-signs `FastSnip.exe` and `FastSnipShellExt.dll` inside the uploaded ZIP artifact.
     - **`fastsnip-installer`** — Authenticode-signs `FastSnip-Setup-*-x64.exe`.
4. **Add GitHub Repository Secret & Variables** (*Settings → Secrets and variables → Actions*):
   - **Secret:** `SIGNPATH_API_TOKEN` — CI user API token from SignPath.
   - **Variable:** `SIGNPATH_ORGANIZATION_ID` — your SignPath Organization GUID (setting this enables signing in `release.yml`).
   - **Optional Variables** (override defaults if you named them differently in SignPath):
     - `SIGNPATH_PROJECT_SLUG` *(default: `fastsnip`)*
     - `SIGNPATH_SIGNING_POLICY_SLUG` *(default: `release-signing`)*
     - `SIGNPATH_BINARIES_ARTIFACT_CONFIG` *(default: `fastsnip-binaries`)*
     - `SIGNPATH_INSTALLER_ARTIFACT_CONFIG` *(default: `fastsnip-installer`)*
