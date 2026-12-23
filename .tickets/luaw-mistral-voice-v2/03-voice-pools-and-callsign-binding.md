# 03: Гендерные Voice Pools, парсер позывных и сессионный Callsign Binding (shuffle bag)

**What to build:** Реализовать в ядре DLL режим `callsign_pool` с извлечением авиационных позывных из текста реплики (авиакомпания + номер рейса, GA-позывные), гендерным разделением пулов (`male` для `george`/`michael`/`bill_boerst`, `female` для `eve`/`mary`/`jane`) и сессионным shuffle bag, который закрепляет случайный свободный Mistral Voice за каждым новым позывным до конца запуска игры (Callsign Binding), сбрасывается при изменении `voice_pools` через hot-reload и откатывается на `voices[slot]` для реплик без позывного или в режиме `slots`.

**Blocked by:** 02: Конфигурация v2 (voxtral-mini-tts-3-1, %APPDATA%/%LOCALAPPDATA%, Portable Mode, Credential Manager, Hot-Reload)

**Status:** ready-for-agent

- [ ] Парсер корректно извлекает и нормализует позывные из типичных ATC-фраз (например, `United 412`, `Lufthansa 804 Heavy`, `Speedbird 12A`, `November 4 2 8 Bravo`, `Skyhawk 72A`) и возвращает пустой результат для фраз без позывного (`"Roger"`, `"Unable"`, ATIS).
- [ ] В режиме `callsign_pool` один и тот же позывной получает один и тот же голос на протяжении всей сессии, а разные позывные одного пола получают разные голоса без повторов, пока в соответствующем пуле есть неиспользованные голоса.
- [ ] При исчерпании колоды shuffle bag она перетасовывается и продолжает выдачу без ошибок; при пустом пуле одного пола используется fallback на другой непустой пул, а если оба пула пусты — на `voices[slot]`.
- [ ] При изменении `voice_pools` через hot-reload сессионная таблица Callsign Binding сбрасывается.
- [ ] В режиме `slots` сохранён точный 1-в-1 маппинг по 6 Game Slot.
- [ ] Все сценарии покрыты автотестами в `ctest`.

**Implementation notes (from #02, `45cb8cc`):**
- `MistralConfig::voice_mode` (`"callsign_pool"` / `"slots"`) и `VoicePoolsConfig` (`male`, `female`) уже добавлены и парсятся в `src/core/config.hpp`.
- В `PocketVoice::maybe_reload_config_locked()` (`src/dll/pocket_voice.cpp`) при подмене `cfg_ = next;` нужно добавить проверку изменения `voice_pools` и сброс таблицы `callsign_bindings_`.
- По возможности валидировать `voice_mode` (ожидаются `"callsign_pool"` или `"slots"`).
