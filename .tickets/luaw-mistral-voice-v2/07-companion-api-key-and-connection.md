# 07: Companion UI: API-ключ (Credential Manager), выбор модели и Test Connection / диагностика прокси

**What to build:** Добавить в Companion App API и веб-интерфейс для безопасного управления Mistral API-ключом (маскированный ввод, сохранение по умолчанию в Windows Credential Manager с опцией записи в `mistral_voice.json` для Portable Mode), выбора модели (`voxtral-mini-tts-3-1` по умолчанию + ручной ввод) и проверки соединения `POST /api/test-connection` с диагностикой системного прокси WinHTTP и подсказкой по настройке Proxifier при сетевой ошибке.

**Blocked by:** 06: Zero-Resident Companion App: HTTP-сервер, автовыход, Steam Auto-Detect и Install/Re-apply/Restore

**Status:** ready-for-agent

- [ ] В UI есть маскированное поле `Mistral API Key` (с кнопкой показать/скрыть) и переключатель места хранения (Windows Credential Manager по умолчанию / `mistral_voice.json` для Portable Mode); `GET /api/config` не возвращает открытый ключ из Credential Manager, только статус наличия/источника.
- [ ] Поле модели позволяет выбрать `voxtral-mini-tts-3-1` или ввести произвольный идентификатор модели; сохранение атомарно обновляет активный `mistral_voice.json`.
- [ ] `POST /api/test-connection` проверяет валидность ключа и доступность `api.mistral.ai` через WinHTTP и при сетевом сбое/таймауте возвращает диагностику системного прокси и подсказку по правилу Proxifier для `"Line Up and Wait.exe"`.
- [ ] Эндпоинты `/api/config` и `/api/test-connection` покрыты автотестами HTTP-шва в `ctest` с mock Mistral API.

**Implementation notes (from #02, `45cb8cc`):**
- Функции `read_credential_api_key()`, `write_credential_api_key()`, `delete_credential_api_key()`, `resolve_api_key()` и константа `kCredentialTarget` (`L"LUAW-Mistral-Voice:api_key"`) уже реализованы в `src/core/credentials.hpp`.
- Атомарное сохранение конфига доступно через `MistralConfig::save_to_file()` (`src/core/config.cpp`, запись в `.tmp` + `MoveFileExW`).
- Проверить выбор `cred.Persist` в `write_credential_api_key()` (сейчас стоит `CRED_PERSIST_LOCAL_MACHINE`).
