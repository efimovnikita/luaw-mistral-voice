# Ship mod DLL as a separate payload file and build releases with MSVC

Status: accepted

Release archives ship `luaw-mistral-voice.exe` alongside a separate `payload/libluawvoice.windows.template_release.x86_64.dll` copied via `CopyFileW`, and official CI releases are compiled with MSVC (`cl.exe`) with Win32 `VERSIONINFO` and `asInvoker` manifests (never UPX-packed), moving toward OSS code signing via SignPath.io. Embedding a DLL inside an unsigned `.exe` that writes it next to another executable triggers Windows Defender and AV "Trojan Dropper / DLL sideloading" heuristics, and static MinGW executables suffer higher baseline false-positive rates than MSVC builds.

## Considered Options

- **Single `.exe` with embedded DLL byte array**: Slightly simpler for end users (one file), but directly mimics malware dropper behavior and increases AV false-positive risk before code signing.
- **Separate payload DLL built with MinGW-w64**: Removes the dropper heuristic, but retains MinGW's higher false-positive rate in Windows Defender compared to MSVC.
