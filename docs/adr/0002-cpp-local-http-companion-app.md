# Build Companion App as a zero-resident C++17 local HTTP server with system browser UI

Status: accepted

We implement the Companion App as a single C++17 executable serving an embedded HTML/CSS/JS interface on `127.0.0.1` via `cpp-httplib` and opening the user's system browser, with strict zero-resident behavior: no system tray icon, automatic exit a few seconds after the browser tab closes, and no Steam `--launch %command%` wrapper. This keeps the repository on one language and native toolchain with minimal dependencies (~1–2 MB binary), guarantees nothing runs in memory during gameplay (only the game and our GDExtension DLL), and avoids AV heuristics triggered by launcher wrappers that overwrite a DLL right before spawning another executable.

## Considered Options

- **Tauri (Rust + WebView2)**: Native window without a browser, but introduces Rust (and typically Node) into local development and CI for a lightweight configurator.
- **Go (`net/http` + `embed`) + system browser**: Clean standard library implementation, but adds a second compiler toolchain to a C++ repository.
- **Win32 C++ + WebView2**: Native window on the same language, but adds substantial COM/WebView2 boilerplate and depends on the OS WebView2 runtime.
- **Steam `--launch %command%` auto-reapply wrapper**: Automatically recovers from Steam patches, but requires a resident parent process during gameplay (for Steam playtime tracking) and raises AV false-positive risk; a 1-click Re-apply in the Companion App after occasional patches is simpler and cleaner.
