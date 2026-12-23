# 02: Конфигурация v2 (voxtral-mini-tts-3-1, %APPDATA%/%LOCALAPPDATA%, Portable Mode, Credential Manager, Hot-Reload)

**What to build:** Перевести модель по умолчанию на `voxtral-mini-tts-3-1`, внедрить полную схему `mistral_voice.json` v2 на базе `nlohmann/json` (с обратной совместимостью для конфигов v1), реализовать разделённое хранение (`%APPDATA%\luaw-mistral-voice\` для конфига, `%LOCALAPPDATA%\luaw-mistral-voice\` для кэша и логов) с приоритетным Portable Mode override при наличии `mistral_voice.json` рядом с DLL, добавить чтение API-ключа из Windows Credential Manager с чётким приоритетом источников, реализовать hot-reload конфигурации на лету и логирование всех вызовов `add_voice(name)`.

**Blocked by:** 01: Каркас CMake (MSVC/MinGW) и вынос ядра PocketVoice с тестовым швом ITtsTransport

**Status:** done (commit `45cb8cc`)

- [x] Модель по умолчанию — `voxtral-mini-tts-3-1`; конфиг v1 без новых полей загружается без ошибок с безопасными дефолтами.
- [x] Если рядом с DLL есть `mistral_voice.json`, активен Portable Mode (переопределяет `%APPDATA%`); иначе используется `%APPDATA%\luaw-mistral-voice\mistral_voice.json`, а кэш и логи по умолчанию пишутся в `%LOCALAPPDATA%\luaw-mistral-voice\`.
- [x] Приоритет чтения API-ключа: `mistral_voice.json` (если непустой) → Windows Credential Manager (`LUAW-Mistral-Voice:api_key`) → `MISTRAL_API_KEY` (process env) → `HKCU\Environment`.
- [x] Hot-reload проверяет `last_write_time` активного конфига (не чаще раза в 1.5 с) и атомарно подменяет конфигурацию без перезапуска игры; при битом JSON сохраняется предыдущий валидный конфиг и пишется ошибка в лог.
- [x] Каждый вызов `PocketVoice::add_voice(name)` фиксируется в логе.
- [x] Все перечисленные сценарии (пути, Portable Mode, приоритет ключей, hot-reload и битый JSON) покрыты автотестами в `ctest`.
