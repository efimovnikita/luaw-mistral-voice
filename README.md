# Line Up and Wait — Mistral Voxtral TTS Voice Mod (v2)

Drop-in replacement for `libluawvoice.windows.template_release.x86_64.dll` in **Line Up and Wait** (Godot 4.8).  
Replaces the built-in local 7M Kyutai Pocket TTS ONNX model with cloud **Mistral Voxtral TTS (`voxtral-mini-tts-3-1`)** without modifying `Line Up and Wait.exe`.

## What's New in v2

- **Zero-resident Companion App (`luaw-mistral-voice.exe`)** — local HTTP UI that opens in your default browser and automatically exits a few seconds after you close the tab. Nothing runs in the tray or background while you play.
- **`voxtral-mini-tts-3-1` by default** — configurable model with optional **Speech Pacing & Expressiveness** (`expressiveness`, `pace`, `insert_pauses`, `emergency_heuristics`).
- **Voice Pools & session Callsign Binding** — assigns each aircraft callsign (`United 412`, `Lufthansa 804`, `November 4 2 8 Bravo`, etc.) a consistent voice from gendered shuffle bags for the entire game session, with fallback to the 6 base Game Slots (`george`, `michael`, `bill_boerst`, `eve`, `mary`, `jane`) or classic `slots` mode.
- **Hot-reload config** — edits to `mistral_voice.json` apply live during gameplay (checked at most once every 1.5 s). Invalid JSON keeps the last valid config active.
- **Clean Steam folder** — config lives in `%APPDATA%\luaw-mistral-voice\`, cache and logs live in `%LOCALAPPDATA%\luaw-mistral-voice\`, and the Mistral API key is stored in **Windows Credential Manager** by default. **Portable Mode** is still supported by placing `mistral_voice.json` next to `Line Up and Wait.exe`.
- **100 MB LRU disk cache** — automatic oldest-first pruning on startup so random callsigns do not grow disk usage forever.
- **Safe DLL backup & restore** — Win32 `VERSIONINFO` inspection ensures `.bak` is never overwritten by the mod DLL and detects when a Steam game update overwrites the mod.

---

## Installation for Steam Players

No compiler, Git, Node, Rust, or PowerShell required.

1. Download `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` from [GitHub Releases](../../releases) (and optionally `SHA256SUMS.txt` to verify integrity).
2. Extract the **entire archive** to any folder. Keep `payload/libluawvoice.windows.template_release.x86_64.dll` next to `luaw-mistral-voice.exe`.
3. Run `luaw-mistral-voice.exe`.
   - Your default browser opens the local configuration UI (`http://127.0.0.1:<port>`).
   - If you launch `luaw-mistral-voice.exe` again while it is already running, it simply reopens the existing tab.
4. Confirm the auto-detected **Line Up and Wait** Steam directory (or select it manually) and click **Install / Enable**.
   - The original DLL is backed up to `libluawvoice.windows.template_release.x86_64.dll.bak`.
5. Enter your Mistral API key (masked input, saved to Windows Credential Manager by default) and click **Test Connection**.
6. Close the browser tab and launch *Line Up and Wait* from Steam. The Companion App exits automatically a few seconds after the tab closes.

### After a Steam Game Update

Steam updates may overwrite `libluawvoice.windows.template_release.x86_64.dll` with the latest original file. Open `luaw-mistral-voice.exe` and click **Re-apply**:
- Your fresh original DLL is backed up to `.bak` automatically.
- Your configuration, API key, and disk cache are preserved.

### Restoring Original Game Voices

Open `luaw-mistral-voice.exe` and click **Restore Original (.bak)**, or use Steam's *Properties -> Installed Files -> Verify integrity of game files*.

---

## Companion App Overview

- **Install & Status**: auto-detects Steam via the Windows Registry and `libraryfolders.vdf` / `appmanifest_*.acf`. Displays DLL state (*Original Pocket TTS*, *Active vX.Y.Z*, *Update Available*, *Overwritten by Steam*).
- **API Key & Connection**: saves your key in Windows Credential Manager (target `LUAW-Mistral-Voice:api_key`) with an optional Portable Mode toggle to write to JSON, plus **Test Connection** diagnostics for WinHTTP proxy / Proxifier.
- **Voice Catalog & Preview**: **Load Voices** fetches public and custom/cloned voices from `GET /v1/audio/voices` through the local backend (your API key is never exposed to the browser), supports filtering by text, type (*Preset / Custom*), language/accent, and gender, and plays editable ATC phrase previews via `<audio>`.
- **Slots, Voice Pools & Expressiveness**: switch between `callsign_pool` and `slots` modes, map all 6 base Game Slots, toggle voices in `male` / `female` pools, and tune `clean_pocket_text` and speech pacing/expressiveness options.
- **Cache & Logs**: inspect cache location, file count, size, and quota; change `cache_max_mb` / `cache_enabled`; run **Clear Cache**; and view/copy redacted lines from `mistral_voice.log`.

---

## Data Locations & Configuration (`mistral_voice.json`)

| Item | Default Path |
| --- | --- |
| Config | `%APPDATA%\luaw-mistral-voice\mistral_voice.json` |
| Cache | `%LOCALAPPDATA%\luaw-mistral-voice\cache\` |
| Logs | `%LOCALAPPDATA%\luaw-mistral-voice\mistral_voice.log` |
| API Key | Windows Credential Manager (`LUAW-Mistral-Voice:api_key`) |

**Portable Mode**: placing `mistral_voice.json` directly inside the *Line Up and Wait* folder overrides `%APPDATA%`.  
**API key lookup order**: non-empty `api_key` in `mistral_voice.json` -> Windows Credential Manager -> `MISTRAL_API_KEY` process env -> `HKCU\Environment\MISTRAL_API_KEY`.

Default v2 schema (see [`mistral_voice.example.json`](mistral_voice.example.json)):

```json
{
  "schema_version": 2,
  "api_key": "",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "callsign_pool",
  "cache_enabled": true,
  "cache_max_mb": 100,
  "cache_dir": "",
  "clean_pocket_text": true,
  "speech": {
    "expressiveness": null,
    "pace": "normal",
    "insert_pauses": false,
    "emergency_heuristics": false
  },
  "voices": {
    "george": "gb_oliver_neutral",
    "michael": "en_paul_neutral",
    "bill_boerst": "en_paul_cheerful",
    "eve": "gb_jane_confident",
    "mary": "gb_oliver_confident",
    "jane": "gb_jane_neutral"
  },
  "voice_pools": {
    "male": [
      "gb_oliver_neutral",
      "en_paul_neutral",
      "en_paul_cheerful",
      "gb_oliver_confident"
    ],
    "female": [
      "gb_jane_neutral",
      "gb_jane_confident"
    ]
  }
}
```

---

## Proxifier Setup

If your connection to `api.mistral.ai` requires Proxifier, add a rule in Proxifier:
- **Applications**: `"Line Up and Wait.exe"; "luaw-mistral-voice.exe"` (double quotes are required because of spaces in the game executable name)
- **Target hosts**: `api.mistral.ai`
- **Action**: your HTTPS proxy

---

## Building Locally (Developers)

Requirements:
- Windows x64
- CMake 3.20+
- MSVC Build Tools (Visual Studio 2022, recommended — matches CI release builds) or MinGW-w64 `g++` (C++17)

Using [`build.ps1`](build.ps1) (automatically locates *Line Up and Wait* via Steam registry and `libraryfolders.vdf`):

```powershell
# Build Release (CMake, default build dir: build-msvc)
.\build.ps1

# Build and run all unit & integration tests (ctest)
.\build.ps1 -Test

# Build and install DLL into auto-detected Steam folder
.\build.ps1 -Install

# Override game directory or version explicitly
.\build.ps1 -Install -GameDir "C:\Path\To\Line Up and Wait" -Version 2.1.0

# Restore original Pocket TTS DLL from .bak
.\build.ps1 -Restore
```

Or invoke CMake directly:

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64 -DLUAW_VERSION=2.0.0 -DBUILD_TESTING=ON
cmake --build build-msvc --config Release --parallel
ctest --test-dir build-msvc --build-config Release --output-on-failure
```

### Testing with the Real Game

The game includes a built-in `--voice-check` CLI mode that synthesizes a test ATC line for all 6 slots and writes WAV files:

```powershell
& "C:\Path\To\Line Up and Wait\Line Up and Wait.exe" -- "--voice-check=.\voice_check"
```

---

## Releases, Code Signing & Distribution

### GitHub Actions CI / Release

[`.github/workflows/release.yml`](.github/workflows/release.yml) runs on `windows-latest`:
- On every `push` and `pull_request` to `main`/`master`: builds both binaries with MSVC x64 (static CRT, `asInvoker` manifest, Win32 `VERSIONINFO`, no UPX), runs `ctest`, verifies `VERSIONINFO` and ZIP contents (ensuring no game files are bundled), and uploads build artifacts.
- On pushing a version tag `vX.Y.Z`: injects `X.Y.Z` into `LUAW_VERSION` (both Win32 `VERSIONINFO` resources), packages `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` + `SHA256SUMS.txt`, and publishes a GitHub Release.

To cut a release:

```powershell
git tag v2.0.0
git push origin v2.0.0
```

Verify a downloaded release archive on Windows PowerShell:

```powershell
Get-FileHash -Algorithm SHA256 .\LUAW-Mistral-Voice-v2.0.0-win64.zip
Get-Content .\SHA256SUMS.txt
```

### SignPath.io (Free OSS Code Signing)

To eliminate Windows SmartScreen warnings for unsigned binaries, the project can use [SignPath.io](https://signpath.io/) for open-source projects:

1. **Apply for an Open Source account** at SignPath.io and link this public GitHub repository (ensure a clear OSS license file is committed and CI builds are reproducible from GitHub Actions).
2. **Create a Signing Policy & Project** in SignPath targeting the release artifact `LUAW-Mistral-Voice-*-win64.zip` containing `luaw-mistral-voice.exe` and `payload/libluawvoice.windows.template_release.x86_64.dll`.
3. **Add repository secrets** in GitHub (`SIGNPATH_API_TOKEN`, `SIGNPATH_ORGANIZATION_ID`, `SIGNPATH_PROJECT_SLUG`, `SIGNPATH_SIGNING_POLICY_SLUG`).
4. **Insert the signing step** in `.github/workflows/release.yml` (using `signpath/github-action-submit-signing-request`) right after building and before generating `SHA256SUMS.txt`, so the published checksums match the signed binaries.
5. **Interim mitigation before signing is approved**: keep releases built cleanly with MSVC (no UPX), ship `SHA256SUMS.txt`, link public GitHub Actions build logs, and submit any false-positive detections to [Microsoft Security Intelligence](https://www.microsoft.com/en-us/wdsi/filesubmission).

### Nexus Mods Mirroring

To mirror a release on Nexus Mods (recommended for discoverability alongside GitHub Releases):

1. Download the exact verified `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` and `SHA256SUMS.txt` from the GitHub Release (never repack with local game files).
2. On the Nexus Mods page for *Line Up and Wait*, upload `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` as a **Main File** with matching version `X.Y.Z`.
3. Paste the SHA-256 hash from `SHA256SUMS.txt` and link back to the GitHub Release page and source code in the file description / changelog.
4. Keep the description clear about requirements (Windows x64, user-supplied Mistral API key, internet access to `api.mistral.ai`) and include the *Restore Original* / *Verify integrity of game files* rollback instructions.

---

## Code Signing Policy

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

- **Committers and Reviewers:** `efimovnikita` (Nikita Efimov)
- **Approvers:** `efimovnikita` (Nikita Efimov)
- **Build & Signing Source:** Release binaries (`luaw-mistral-voice.exe` and `payload/libluawvoice.windows.template_release.x86_64.dll`) are built exclusively from public source code in this repository via GitHub Actions (`.github/workflows/release.yml`).
- **Removal:** You can restore the original game DLL at any time using **Restore Original (.bak)** in the Companion App or via Steam's *Properties -> Installed Files -> Verify integrity of game files*.

## Privacy

- **No telemetry or analytics:** Neither `luaw-mistral-voice.exe` nor `libluawvoice.windows.template_release.x86_64.dll` collects telemetry, usage statistics, or crash reports.
- **External requests:** Requests are sent exclusively to `https://api.mistral.ai` using the user's own Mistral API key (only synthesized ATC text, voice selection, and model parameters needed for TTS).
- **Local storage:** Your API key is stored in **Windows Credential Manager** by default (never sent to the Companion App browser UI or written to logs; logs redact known secret patterns). Configuration, cache, and logs remain strictly on your machine.
