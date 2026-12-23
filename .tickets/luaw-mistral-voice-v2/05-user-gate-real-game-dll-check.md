# 05: [Ручная приёмка пользователем] Проверка DLL v2 на реальной игре Line Up and Wait

**What to build:** Обязательный ручной гейт приёмки, выполняемый **пользователем** (не агентом): собрать и установить DLL v2 в реальную Steam-установку *Line Up and Wait*, прогнать встроенный CLI-тест игры `--voice-check` и провести живую игровую сессию, чтобы подтвердить работу `voxtral-mini-tts-3-1`, sticky Callsign Binding, hot-reload и логов в реальном Godot-процессе.

**Blocked by:** 03: Гендерные Voice Pools, парсер позывных и сессионный Callsign Binding (shuffle bag); 04: Speech Pacing & Expressiveness и дисковый LRU-кэш (100 МБ)

**Status:** done (2026-12-23)

- [x] Пользователь собрал и установил `libluawvoice.windows.template_release.x86_64.dll` v2 в реальную папку *Line Up and Wait*.
- [x] Пройден `Line Up and Wait.exe -- --voice-check=...`: все 6 слотов синтезированы через `voxtral-mini-tts-3-1` без ошибок и искажений звука.
- [x] В реальной игровой сессии разные борта говорят разными голосами из гендерных Voice Pools, и голос остаётся закреплённым за конкретным позывным от начала до конца радиообмена.
- [x] Изменение `mistral_voice.json` во время запущенной игры подхватывается через hot-reload без перезапуска игры.
- [x] Проверен `mistral_voice.log` в `%LOCALAPPDATA%\luaw-mistral-voice\`: зафиксированы вызовы `add_voice(name)`, нет утечек ключа и неожиданных ошибок.
