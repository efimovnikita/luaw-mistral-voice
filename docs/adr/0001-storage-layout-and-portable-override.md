# Store configuration in %APPDATA% and cache/logs in %LOCALAPPDATA% with portable override

Status: accepted

We store the canonical `mistral_voice.json` in `%APPDATA%\luaw-mistral-voice\` and runtime artifacts (`cache/`, `mistral_voice.log`) in `%LOCALAPPDATA%\luaw-mistral-voice\`, while allowing a `mistral_voice.json` placed next to the DLL to override `%APPDATA%` as Portable Mode. Keeping user data out of the Steam game directory protects settings and API keys from game reinstalls or folder sharing and avoids polluting Steam's install tree, while the local override preserves predictable portable/dev workflows.

## Considered Options

- **Everything in the Steam game directory (v1 behavior)**: Simple, but mixes user secrets and gigabytes of cached PCM into Steam's managed folder and risks accidental key leaks when sharing the game directory.
- **Strict `%APPDATA%` priority with local fallback**: Confusing for users who keep or edit a `mistral_voice.json` next to the DLL, because `%APPDATA%` would silently shadow their local edits.
