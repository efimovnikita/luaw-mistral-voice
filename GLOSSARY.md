# LUAW Mistral Voice

Domain vocabulary for `luaw-mistral-voice`, a drop-in Mistral Voxtral TTS voice replacement mod and companion configurator for *Line Up and Wait*.

## Language

**Game Slot**:
One of the six fixed pilot voice identifiers (`george`, `michael`, `bill_boerst`, `eve`, `mary`, `jane`) passed by *Line Up and Wait* into `PocketVoice::say()`.
_Avoid_: Voice channel, built-in voice, speaker ID

**Mistral Voice**:
A preset or custom cloned voice identifier served by the Mistral Audio API (for example, `gb_oliver_neutral` or a user-created voice ID).
_Avoid_: TTS voice, remote voice, API speaker

**Companion App**:
The standalone Windows executable distributed alongside the prebuilt mod DLL that provides installation, configuration, voice preview, and diagnostics outside the game process.
_Avoid_: Installer, GUI tool, configurator app

**Portable Mode**:
An override mode activated when a `mistral_voice.json` file is placed directly next to the mod DLL in the game directory, taking precedence over the default `%APPDATA%` configuration.
_Avoid_: Local mode, legacy mode

**Original DLL Backup**:
The local `.bak` copy of the game's unmodified `libluawvoice.windows.template_release.x86_64.dll` saved on the player's machine before installing or re-applying the mod.
_Avoid_: Vanilla backup, stock copy

**Voice Pool**:
A gender-partitioned collection (`male` and `female`) of Mistral Voices from which pilot voices are drawn without replacement during a game session.
_Avoid_: Voice list, speaker bank

**Callsign Binding**:
The session-scoped sticky assignment that pairs an extracted aircraft callsign with a single Mistral Voice for the duration of radio communications.
_Avoid_: Voice cache, speaker lock

**Speech Pacing & Expressiveness**:
Optional synthesis modifiers (`expressiveness` scale, speaking pace, pause insertion, and emergency-phrase heuristics) applied to pilot text before calling the Mistral API.
_Avoid_: Voice effects, TTS filters
