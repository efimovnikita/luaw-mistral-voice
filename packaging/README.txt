LUAW Mistral Voice — Steam Companion App & GDExtension DLL
===========================================================

Drop-in Mistral Voxtral TTS replacement for Line Up and Wait (Godot 4.8).
Replaces the local Pocket TTS model with cloud Mistral Voxtral TTS without
modifying Line Up and Wait.exe.

Archive contents
----------------
  luaw-mistral-voice.exe
  payload/libluawvoice.windows.template_release.x86_64.dll
  README.txt

Quick start
-----------
1. Extract this entire ZIP to any folder (do NOT delete the payload/ folder).
2. Run luaw-mistral-voice.exe.
   - It opens the configuration UI in your default browser.
   - It automatically closes a few seconds after you close the browser tab.
     Nothing stays running in the background or system tray while you play.
3. Click "Install / Enable" to install the mod DLL into Line Up and Wait.
   - Your original DLL is safely backed up as .bak and is never overwritten
     by the mod DLL.
4. Enter your Mistral API key (stored in Windows Credential Manager by default)
   and click "Test Connection".
5. Optionally click "Load Voices" to browse/preview voices and configure
   Game Slots, Voice Pools, and Speech Pacing & Expressiveness.
6. Close the browser tab and launch Line Up and Wait from Steam.

After a Steam game update
-------------------------
If Steam updates the game and overwrites the mod DLL with the original file,
open luaw-mistral-voice.exe and click "Re-apply". Your settings, API key, and
voice cache are preserved.

To restore the original game voices
-----------------------------------
Open luaw-mistral-voice.exe and click "Restore Original (.bak)", or use
Steam -> Properties -> Installed Files -> Verify integrity of game files.

Data locations
--------------
  Config: %APPDATA%\luaw-mistral-voice\mistral_voice.json
  Cache:  %LOCALAPPDATA%\luaw-mistral-voice\cache\
  Logs:   %LOCALAPPDATA%\luaw-mistral-voice\mistral_voice.log
  API Key: Windows Credential Manager (target: LUAW-Mistral-Voice:api_key)

Portable Mode: if you place mistral_voice.json next to Line Up and Wait.exe,
the DLL uses that local file instead of %APPDATA%.

Proxifier (optional)
--------------------
If your network requires Proxifier to reach api.mistral.ai, add rules for:
  Applications: "Line Up and Wait.exe"; "luaw-mistral-voice.exe"
  Target hosts: api.mistral.ai
  Action:       your HTTPS proxy

Verification
------------
Check SHA256SUMS.txt on the GitHub Release page to verify archive and binary
integrity. Both binaries are built cleanly with MSVC x64 from public source
without UPX packing.
