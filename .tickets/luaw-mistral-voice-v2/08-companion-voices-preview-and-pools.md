# 08: Companion UI: каталог голосов Mistral, фильтры, Preview, редактор слотов, Voice Pools и выразительности

**What to build:** Добавить в Companion App загрузку списка публичных и кастомных голосов Mistral (`GET /api/voices` → прокси к `GET /v1/audio/voices`), текстовый поиск и фильтры (Preset/Custom, язык/акцент, пол), предпрослушивание каждого голоса (`POST /api/preview` → возврат `audio/wav` в HTML5 `<audio>` с редактируемой ATC-фразой), редактор режимов `slots` / `callsign_pool` (6 игровых слотов + чекбоксы для `male` и `female` Voice Pools), а также настройки `clean_pocket_text` и Speech Pacing & Expressiveness.

**Blocked by:** 03: Гендерные Voice Pools, парсер позывных и сессионный Callsign Binding (shuffle bag); 04: Speech Pacing & Expressiveness и дисковый LRU-кэш (100 МБ); 07: Companion UI: API-ключ (Credential Manager), выбор модели и Test Connection / диагностика прокси

**Status:** ready-for-agent

- [ ] `GET /api/voices` загружает и публичные, и пользовательские (custom) голоса через серверный WinHTTP (API-ключ не передаётся в браузер); в UI работают поиск по имени/ID и фильтры по типу (Preset/Custom), языку/акценту и полу.
- [ ] Кнопка **Preview** рядом с каждым голосом вызывает `POST /api/preview` с редактируемой тестовой ATC-фразой и воспроизводит полученный WAV через `<audio>`.
- [ ] В UI можно переключать `voice_mode` (`slots` / `callsign_pool`), назначать все 6 Game Slots (`voices`), формировать `male` и `female` Voice Pools, а также настраивать `clean_pocket_text`, `expressiveness`, `pace`, `insert_pauses` и `emergency_heuristics`.
- [ ] Сохранение записывает валидный `mistral_voice.json` v2 (подхватывается игрой на лету через hot-reload).
- [ ] Эндпоинты `/api/voices`, `/api/preview` и сохранение слотов/пулов/выразительности покрыты автотестами HTTP-шва в `ctest` с mock Mistral API.
