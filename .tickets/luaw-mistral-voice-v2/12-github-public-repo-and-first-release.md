# 12: Публикация публичного репозитория на GitHub и проверка автоматического Release Pipeline при поднятии версии

**What to build:** Подготовить репозиторий к публичному релизу (аудит отсутствия API-ключей, файлов игры и лишних локальных артефактов, проверка `.gitignore` и лицензии), создать публичный репозиторий на GitHub, запушить `main`, поднять версию тегом `v2.0.0` и убедиться, что GitHub Actions автоматически прогоняет MSVC-сборку, `ctest` и публикует готовый GitHub Release с `LUAW-Mistral-Voice-v2.0.0-win64.zip` и `SHA256SUMS.txt`.

**Blocked by:** 10: GitHub Actions CI/Release (MSVC x64, ctest, ZIP + SHA256SUMS.txt), автопоиск Steam в build.ps1 и гайд по SignPath/Nexus; 11.3: [Ручная приёмка пользователем] Визуальная и функциональная приёмка обновлённого Companion UI

**Status:** done (2026-12-23)

- [x] Проведён аудит истории и рабочего дерева: в репозитории нет API-ключей, `mistral_voice.json`, `mistral_voice.log`, кэша, файлов *Line Up and Wait* и лишних локальных бинарников; `.gitignore` закрывает все артефакты сборки и локальные конфиги.
- [x] Создан публичный репозиторий `luaw-mistral-voice` на GitHub (через `gh repo create --public`) и выполнена отправка ветки `main`.
- [x] Создан и отправлен тег поднятия версии `v2.0.0` (`git tag v2.0.0 && git push origin v2.0.0`).
- [x] GitHub Actions workflow успешно завершился зелёным статусом (`MSVC x64` build + `ctest`), а на странице GitHub Releases автоматически опубликован релиз `v2.0.0` с прикреплёнными `LUAW-Mistral-Voice-v2.0.0-win64.zip` и `SHA256SUMS.txt`.
