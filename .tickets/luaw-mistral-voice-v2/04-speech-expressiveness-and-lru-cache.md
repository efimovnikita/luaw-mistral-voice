# 04: Speech Pacing & Expressiveness и дисковый LRU-кэш (100 МБ)

**What to build:** Добавить в пайплайн синтеза опциональные параметры Speech Pacing & Expressiveness (`expressiveness`, `pace`, вставка `[pause]`, выключенные по умолчанию эвристики срочности для `"going around"`, `"mayday"`, `"pan-pan"`, `"unable"`), обновить ключ кэша с учётом всех параметров синтеза и реализовать автоматическую фоновую LRU-очистку дискового кэша по квоте `cache_max_mb` (по умолчанию `100` МБ, `0` = без лимита) с обновлением `last_write_time` при cache hit.

**Blocked by:** 02: Конфигурация v2 (voxtral-mini-tts-3-1, %APPDATA%/%LOCALAPPDATA%, Portable Mode, Credential Manager, Hot-Reload)

**Status:** ready-for-agent

- [ ] При дефолтных настройках (`expressiveness: null`, `pace: "normal"`, `insert_pauses: false`, `emergency_heuristics: false`) текст после `clean_pocket_rewrites` отправляется без лишних тегов, а поле `expressiveness` не включается в JSON-запрос.
- [ ] При включении опций корректно применяются `[pause]`, `[pace=fast]`/`[pace=slow]`, эвристики срочности и числовой параметр `expressiveness` (`1.0–4.0`) в теле запроса `POST /v1/audio/speech`.
- [ ] Ключ дискового кэша учитывает `model | voice_id | expressiveness | final_text`, исключая коллизии при смене настроек.
- [ ] При старте `PocketVoice::start()` при превышении `cache_max_mb` старые `.pcm` файлы удаляются по `last_write_time` до ~85% квоты; при `cache_max_mb == 0` автоочистка отключена; при попадании в кэш время модификации файла обновляется.
- [ ] Все сценарии пайплайна текста, формирования JSON-запроса и LRU-кэша покрыты автотестами в `ctest`.

**Implementation notes (from #02, `45cb8cc`):**
- `SpeechConfig` (`expressiveness`, `pace`, `insert_pauses`, `emergency_heuristics`) и `cache_max_mb` уже добавлены и парсятся в `src/core/config.hpp`.
- Добавить валидацию/клампинг `expressiveness` (`1.0–4.0`) и допустимых значений `pace` (`"normal"` | `"fast"` | `"slow"`).
- `PocketVoice::update_cache_path_locked()` уже обновляет `cache_path_` при старте и hot-reload.
