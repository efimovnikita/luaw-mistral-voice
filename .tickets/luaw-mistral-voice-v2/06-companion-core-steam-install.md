# 06: Zero-Resident Companion App: HTTP-сервер, автовыход, Steam Auto-Detect и Install/Re-apply/Restore

**What to build:** Реализовать исполняемый файл `luaw-mistral-voice.exe` на C++17 (`cpp-httplib`, Win32 `VERSIONINFO`, манифест `asInvoker`) со встроенным базовым веб-UI и отдельным `payload/libluawvoice.windows.template_release.x86_64.dll`: single-instance защита, автооткрытие системного браузера, автоматическое завершение процесса через 5–10 с после закрытия последней вкладки (ноль процессов в трее/памяти во время игры), автопоиск папки *Line Up and Wait* в Steam (`libraryfolders.vdf` / `appmanifest_*.acf`), ручной выбор папки, инспекция DLL через `GetFileVersionInfoW` (без `LoadLibrary`), защита `.bak` от перезаписи мод-DLL и 1-клик Install / Re-apply / Restore через `CopyFileW`.

**Blocked by:** 02: Конфигурация v2 (voxtral-mini-tts-3-1, %APPDATA%/%LOCALAPPDATA%, Portable Mode, Credential Manager, Hot-Reload)

**Status:** ready-for-agent

- [ ] `luaw-mistral-voice.exe` запускает HTTP-сервер на `127.0.0.1` (случайный порт) с CSRF/session-токеном для `POST`-запросов, открывает URL в браузере и автоматически завершается через 5–10 с после закрытия вкладки (плюс кнопка **Exit**); повторный запуск открывает уже существующий URL.
- [ ] Автопоиск находит *Line Up and Wait* через реестр Steam и `libraryfolders.vdf` / `appmanifest_*.acf`, а `POST /api/game-dir` позволяет указать папку вручную.
- [ ] `GET /api/status` точно различает состояния DLL через `GetFileVersionInfoW` + SHA-256: *Original Pocket TTS*, *Mistral Voice Active (vX.Y.Z)*, *Update Available*, *Overwritten by Steam (Re-apply needed)*, *Restored from .bak*.
- [ ] `POST /api/install` копирует DLL из `payload/` через `CopyFileW` и обновляет `.bak` только если текущий файл — оригинальный DLL игры (никогда не перезаписывает `.bak` нашей DLL); `POST /api/restore` восстанавливает оригинал из `.bak`.
- [ ] Все сценарии (статусы DLL, защита `.bak`, цикл Install -> Restore -> Steam Patch Simulation -> Re-apply, автовыход) покрыты автотестами HTTP-шва в `ctest`.
