# 01: Каркас CMake (MSVC/MinGW) и вынос ядра PocketVoice с тестовым швом ITtsTransport

**What to build:** Вынести чистую логику ядра (`PocketVoice`, конфиг, очистка текста, кэш, HTTP-клиент) из монолитного файла в переиспользуемый C++17 модуль с тонкой Godot GDExtension-обёрткой, подключить `nlohmann/json`, добавить `CMakeLists.txt` (сборка под MSVC x64 и MinGW) и Win32-ресурс `VERSIONINFO` для DLL (`ProductName = "LUAW Mistral Voice"`), а также первый рабочий C++ автотест через публичный шов `PocketVoice` с подменным `ITtsTransport`. Поведение v1 сохраняется без регрессий.

**Blocked by:** None (can start immediately)

**Status:** ready-for-agent

- [ ] Репозиторий собирается через CMake (поддержка MSVC и MinGW) и выпускает `libluawvoice.windows.template_release.x86_64.dll` с ресурсом Win32 `VERSIONINFO` (`ProductName = "LUAW Mistral Voice"`, `FileVersion`).
- [ ] Подключён header-only `nlohmann/json` без добавления внешних runtime-зависимостей (статическая линковка сохраняется).
- [ ] Введён интерфейс `ITtsTransport` (продакшн-реализация на WinHTTP, тестовая — in-memory stub), а `PocketVoice` работает через него без запуска Godot.
- [ ] Через `ctest` проходит автоматический сквозной тест: `PocketVoice::start()` -> `say()` -> `status() == MADE` -> `take()` возвращает корректный 24 kHz 16-bit mono PCM и записывает/читает кэш во временной папке.
- [ ] Все 13 методов и 6 констант класса `PocketVoice` в GDExtension C ABI полностью сохранены.
