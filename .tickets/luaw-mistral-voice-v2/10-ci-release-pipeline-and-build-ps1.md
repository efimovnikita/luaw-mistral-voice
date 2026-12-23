# 10: GitHub Actions CI/Release (MSVC x64, ctest, ZIP + SHA256SUMS.txt), автопоиск Steam в build.ps1 и гайд по SignPath/Nexus

**What to build:** Настроить GitHub Actions workflow на `windows-latest` для автоматической сборки DLL и Companion App компилятором MSVC x64 (без UPX), прогона всех тестов `ctest`, упаковки релизного архива `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` (с отдельным `payload/libluawvoice.windows.template_release.x86_64.dll` и `README.txt`), генерации `SHA256SUMS.txt` и автоматической публикации GitHub Release при пуше тега версии `v*`; также убрать захардкоженный путь `X:\Steam\...` из `build.ps1` (добавив автопоиск Steam) и обновить `README.md` + заметки по SignPath.io и Nexus Mods.

**Blocked by:** 08: Companion UI: каталог голосов Mistral, фильтры, Preview, редактор слотов, Voice Pools и выразительности; 09: Companion UI: управление кэшем, контрольный Test и просмотр/копирование логов

**Status:** ready-for-agent

- [ ] Workflow `.github/workflows/release.yml` запускается на `push` / `pull_request` (сборка MSVC x64 + `ctest`) и при пуше тега `v*` автоматически собирает и публикует GitHub Release с `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` и `SHA256SUMS.txt`.
- [ ] Релизный ZIP содержит `luaw-mistral-voice.exe`, `payload/libluawvoice.windows.template_release.x86_64.dll`, `README.txt` и **не содержит** никаких файлов игры (`Line Up and Wait.exe`, оригинальной DLL, `onnxruntime.dll`, `steam_api64.dll`).
- [ ] Версия из git-тега `vX.Y.Z` автоматически пробрасывается в Win32 `VERSIONINFO` обоих бинарников при релизной сборке.
- [ ] `build.ps1` автоматически находит папку *Line Up and Wait* через реестр Steam и `libraryfolders.vdf` (с возможностью переопределения через `-GameDir`).
- [ ] Обновлён `README.md` под v2 (установка для Steam-игроков, описание Companion App, настройка Proxifier, процедура SignPath.io и зеркалирования на Nexus Mods).
