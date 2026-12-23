# 11: [Ручная приёмка пользователем] Проверка Companion App и релизного MSVC-пакета

**What to build:** Обязательный ручной гейт приёмки, выполняемый **пользователем** (не агентом): проверить собранный MSVC-пакет (`luaw-mistral-voice.exe` + `payload/libluawvoice...dll`) на реальной системе — реакцию Windows Defender/SmartScreen, автопоиск реальной папки Steam, полный цикл Install / Restore / Re-apply, работу с реальным Mistral API (загрузка голосов, Preview, сохранение ключа в Windows Credential Manager), а также убедиться в строгом zero-resident поведении (после закрытия вкладки браузера процесс полностью исчезает из Task Manager, во время игры ничего не висит в памяти).

**Blocked by:** 05: [Ручная приёмка пользователем] Проверка DLL v2 на реальной игре Line Up and Wait; 10: GitHub Actions CI/Release (MSVC x64, ctest, ZIP + SHA256SUMS.txt), автопоиск Steam в build.ps1 и гайд по SignPath/Nexus

**Status:** done (2026-12-23; UI/UX доработки по итогам раунда 1 вынесены в 11.1–11.3)

- [x] Пользователь запустил собранный MSVC `luaw-mistral-voice.exe` рядом с `payload/libluawvoice.windows.template_release.x86_64.dll` и проверил отсутствие ложных срабатываний Windows Defender.
- [x] Companion App автоматически нашёл реальную папку *Line Up and Wait* в Steam и корректно отобразил статус DLL.
- [x] Проверен полный цикл: Install (создан `.bak`) -> Restore (возвращён оригинал) -> Re-apply (мод снова активен, `.bak` не перезаписан мод-DLL).
- [x] Проверены реальные вызовы Mistral API: сохранение ключа в Windows Credential Manager, Test Connection, Load Voices (включая кастомные голоса), Preview, настройка `male`/`female` Voice Pools, Clear Cache и просмотр логов.
- [x] После закрытия вкладки браузера процесс `luaw-mistral-voice.exe` автоматически завершается за несколько секунд (0 процессов в трее и Task Manager во время запуска и прохождения игры).
