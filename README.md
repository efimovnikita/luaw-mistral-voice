# Line Up and Wait — Mistral Voxtral TTS Voice Mod

Drop-in replacement for `libluawvoice.windows.template_release.x86_64.dll` in **Line Up and Wait** (Godot 4.8).  
Replaces the built-in local 7M Kyutai Pocket TTS ONNX model with cloud **Mistral Voxtral TTS (`voxtral-mini-tts-2603`)** without modifying `Line Up and Wait.exe`.

## Features

- **Drop-in GDExtension DLL** (`luaw_voice_init` / `PocketVoice` class) — zero changes to the game executable.
- **Native 24 kHz 16-bit mono PCM** — exact 1:1 match with the game's `AudioStreamWAV` format, no transcoding or resampling.
- **Concurrent async worker pool** (3 threads) — never blocks the Godot main thread.
- **Disk cache** (`mistral_voice_cache/`) — repeated ATC phrases play instantaneously (`0.00 s`) and save API calls.
- **Configurable voice mapping** (`mistral_voice.json`) — map any of the 6 game pilot slots (`george`, `michael`, `bill_boerst`, `eve`, `mary`, `jane`) to any supported Mistral voice.
- **PocketText cleanup** — optionally reverses Pocket TTS phonetic workarounds (`Luft-hansa`, `clozed`, `O Hair`, etc.) back to natural English before sending to Mistral.
- **Zero external runtime dependencies** — statically linked C++17 DLL using only Windows WinHTTP.

## Requirements

- Windows x64
- MinGW-w64 `g++` (C++17) for building
- Mistral API key in the `MISTRAL_API_KEY` environment variable (or inside `mistral_voice.json`)

## Build & Install

```powershell
# Build only
.\build.ps1

# Build and install into Steam game folder (automatically backs up original DLL to .bak)
.\build.ps1 -Install

# Restore original Pocket TTS DLL
.\build.ps1 -Restore
```

By default `build.ps1` targets `X:\Steam\SteamApps\common\Line Up and Wait`. Override with `-GameDir "C:\Path\To\Line Up and Wait"`.

## Configuration (`mistral_voice.json`)

Created automatically next to `Line Up and Wait.exe` on first launch (or copy from `mistral_voice.example.json`):

```json
{
  "api_key": "",
  "model": "voxtral-mini-tts-2603",
  "cache_enabled": true,
  "cache_dir": "mistral_voice_cache",
  "clean_pocket_text": true,
  "voices": {
    "george": "gb_oliver_neutral",
    "michael": "en_paul_neutral",
    "bill_boerst": "en_paul_confident",
    "eve": "gb_jane_confident",
    "mary": "fr_marie_neutral",
    "jane": "gb_jane_neutral"
  }
}
```

- Leave `"api_key": ""` to read from the `MISTRAL_API_KEY` environment variable (supports both process env and `HKCU\Environment`).
- Only speech v1 compatible voices (`en_paul_*`, `gb_oliver_*`, `gb_jane_*`, `fr_marie_*`, or custom voices) are supported by `voxtral-mini-tts-2603`.

## Proxifier Setup

If your connection to `api.mistral.ai` requires Proxifier, add a rule in Proxifier:
- **Applications**: `"Line Up and Wait.exe"` (double quotes are required because of spaces)
- **Target hosts**: `api.mistral.ai`
- **Action**: your HTTPS proxy

## Testing

The game includes a built-in `--voice-check` CLI mode that synthesizes a test ATC line for all 6 voices and saves WAV files:

```powershell
& "X:\Steam\SteamApps\common\Line Up and Wait\Line Up and Wait.exe" -- "--voice-check=.\voice_check"
```

Runtime logs are written to `mistral_voice.log` in the game directory.
