# Spec: `luaw-mistral-voice` v2 — DLL Core, Companion App & Steam Distribution

## Problem Statement

Текущая версия `luaw-mistral-voice` представляет собой developer-прототип: для установки и настройки требуются локальный компилятор MinGW-w64, запуск PowerShell-скрипта с захардкоженным путём `X:\Steam\...` и ручное редактирование JSON. Кроме того:
- Используется устаревающая модель `voxtral-mini-tts-2603` без поддержки выразительности, пауз и темпа `voxtral-mini-tts-3-1`.
- Игровые пилоты ограничены 6 статическими **Game Slot** (`george`, `michael`, `bill_boerst`, `eve`, `mary`, `jane`), из-за чего голоса в эфире быстро приедаются и не привязаны к конкретным бортам.
- Конфигурация, API-ключ, кэш и логи хранятся прямо в корневой папке Steam-игры, без автоочистки кэша, без hot-reload и с риском утечки ключа при шаринге папки игры.
- При выходе обновлений Steam оригинальный `libluawvoice.windows.template_release.x86_64.dll` перезаписывает мод, а безопасного способа для обычного игрока восстановить мод или вернуть оригинал в один клик нет.

## Solution

Превратить `luaw-mistral-voice` в готовый к распространению среди Steam-игроков продукт на едином легковесном стеке C++17 (без сторонних runtime-зависимостей и без фоновых процессов во время игры), состоящий из:
1. **Обновлённого ядра DLL v2 (`libluawvoice.windows.template_release.x86_64.dll`)** с поддержкой `voxtral-mini-tts-3-1`, `nlohmann/json`, hot-reload конфигурации, сессионного **Callsign Binding** через гендерные **Voice Pool** (shuffle bag), опциональных **Speech Pacing & Expressiveness**, хранения API-ключа в Windows Credential Manager, разделённого хранения данных (`%APPDATA%` / `%LOCALAPPDATA%` + **Portable Mode**) и дискового LRU-кэша с квотой `100 МБ`.
2. **Zero-resident Companion App (`luaw-mistral-voice.exe`)** — локального HTTP-сервера на C++17 (`cpp-httplib`) со встроенным веб-интерфейсом, который открывается в системном браузере и автоматически завершается при закрытии вкладки (ничего не висит в трее и памяти во время игры). Приложение поставляется в ZIP-архиве рядом с отдельным `payload/libluawvoice.windows.template_release.x86_64.dll` (без дроппер-вшивания), автоматически находит игру в Steam, устанавливает/переустанавливает/восстанавливает DLL, позволяет загружать, искать и прослушивать **Mistral Voice**, настраивать слоты и пулы, управлять кэшем и смотреть логи.
3. **CI и дистрибуции (GitHub Actions + GitHub Releases)** — автоматическая сборка релизов на MSVC (`cl.exe`) с Win32 `VERSIONINFO` и манифестом `asInvoker` (минимизация ложных срабатываний Windows Defender/AV), публикация `SHA256SUMS.txt` и подготовка к бесплатной OSS-подписи кода через SignPath.io и зеркалу на Nexus Mods.

Терминология спецификации опирается на [GLOSSARY.md](file:///C:/Users/--/source/repos/luaw-mistral-voice/GLOSSARY.md) и архитектурные решения [ADR-0001](file:///C:/Users/--/source/repos/luaw-mistral-voice/docs/adr/0001-storage-layout-and-portable-override.md)–[ADR-0004](file:///C:/Users/--/source/repos/luaw-mistral-voice/docs/adr/0004-separate-payload-dll-and-msvc-release-builds.md).

---

## User Stories

### Ядро DLL v2 и синтез речи
1. Как игрок, я хочу, чтобы мод по умолчанию использовал `voxtral-mini-tts-3-1` (с возможностью переопределить модель в конфиге), чтобы получать актуальное качество синтеза Mistral.
2. Как игрок, я хочу, чтобы каждому новому позывному в эфире (`United 412`, `Lufthansa 804`, `November 4 2 8 Bravo` и т.д.) случайно назначался свободный **Mistral Voice** из соответствующего полу **Voice Pool** и оставался закреплённым за этим бортом до конца игровой сессии (**Callsign Binding**), чтобы в эфире звучали десятки разных пилотов без перескакивания голоса у одного борта.
3. Как игрок, я хочу, чтобы при исчерпании свободных голосов в пуле shuffle bag аккуратно начинал новый цикл без падений, а при реплике без распознанного позывного (`"Roger"`, `"Wilco"`, ATIS) использовался fallback на базовый **Game Slot** (`voices[slot]`).
4. Как игрок, я хочу при желании переключиться в классический режим `slots` (1-в-1 маппинг 6 игровых слотов), чтобы сохранить полную обратную совместимость с v1.
5. Как игрок, я хочу опционально настраивать **Speech Pacing & Expressiveness** (`expressiveness`, `pace`, вставку `[pause]` и выключенные по умолчанию эвристики срочности для `"going around"`, `"mayday"`, `"pan-pan"`, `"unable"`), чтобы по желанию сделать радиообмен более живым, не нарушая разборчивость по умолчанию.
6. Как игрок, я хочу, чтобы изменения в `mistral_voice.json` подхватывались игрой на лету (hot-reload по `last_write_time`, не чаще раза в 1–2 секунды) без перезапуска *Line Up and Wait*, а при изменении `voice_pools` сессионная таблица **Callsign Binding** сбрасывалась.
7. Как игрок, я хочу, чтобы мой конфиг жил в `%APPDATA%\luaw-mistral-voice\mistral_voice.json`, а кэш и логи — в `%LOCALAPPDATA%\luaw-mistral-voice\`, чтобы папка игры в Steam оставалась чистой и настройки переживали переустановку игры.
8. Как продвинутый пользователь, я хочу положить `mistral_voice.json` прямо рядом с DLL в папку игры и получить предсказуемый **Portable Mode** (локальный конфиг переопределяет `%APPDATA%`).
9. Как игрок, я хочу, чтобы мой Mistral API-ключ по умолчанию хранился в Windows Credential Manager (а не открытым текстом в JSON), но при этом сохранялась поддержка ключа в `mistral_voice.json` и переменной `MISTRAL_API_KEY` (process env / `HKCU\Environment`).
10. Как игрок, я хочу, чтобы дисковый кэш был ограничен по умолчанию квотой `100 МБ` с автоматическим удалением старых `.pcm` файлов при старте (LRU/oldest-first), чтобы кэш не раздувался бесконечно при случайных позывных.
11. Как разработчик/тестировщик, я хочу, чтобы DLL логировала все вызовы `add_voice(name)` при старте, чтобы точно видеть, какие **Game Slot** регистрирует игра (включая возможные слоты для ATIS/диспетчера).

### Companion App (Zero-Resident UI & Установка)
12. Как Steam-игрок, я хочу скачать ZIP-архив, распаковать его и запустить `luaw-mistral-voice.exe` без установки MinGW, Git, PowerShell, Node или Rust.
13. Как игрок, я хочу, чтобы `luaw-mistral-voice.exe` автоматически открывал интерфейс настройки в моём системном браузере и **полностью завершался через несколько секунд после закрытия вкладки** (без иконки в трее и без висящих процессов во время игры).
14. Как игрок, я хочу, чтобы при повторном запуске `luaw-mistral-voice.exe`, если экземпляр уже активен, просто открывалась вкладка с текущим URL, а не плодились дубликаты процессов.
15. Как игрок, я хочу, чтобы Companion App автоматически находил папку *Line Up and Wait* через реестр Steam и `libraryfolders.vdf` / `appmanifest_*.acf`, а также позволял указать папку вручную.
16. Как игрок, я хочу видеть точный статус DLL в папке игры (определяемый по Win32 `VERSIONINFO` без загрузки DLL): *Оригинальный Pocket TTS*, *Mistral Voice активен (vX.Y.Z)*, *Устаревшая версия мода*, *Затёрт обновлением Steam (требуется Re-apply)* или *Восстановлен из `.bak`*.
17. Как игрок, я хочу в один клик выполнять **Install / Enable**, **Re-apply** (после патча Steam, с автоматическим обновлением **Original DLL Backup** свежим оригиналом и гарантией, что `.bak` никогда не перезапишется нашей же DLL) и **Restore Original (.bak)**.
18. Как игрок, я хочу ввести свой Mistral API-ключ (маскированное поле с переключением видимости), сохранить его по умолчанию в Windows Credential Manager (с опцией записи в JSON для Portable Mode), выбрать модель и нажать **Test Connection** с диагностикой системного прокси / Proxifier.
19. Как игрок, я хочу нажать **Load Voices** (`GET /v1/audio/voices`), увидеть публичные и мои кастомные/клонированные голоса Mistral, фильтровать их по тексту, типу (*Preset / Custom*), языку/акценту и полу, а также прослушивать **Preview** каждого голоса прямо в браузере с редактируемой тестовой ATC-фразой.
20. Как игрок, я хочу переключать режим `slots` / `callsign_pool`, удобно назначать 6 базовых слотов (`voices`) и отмечать чекбоксами голоса в `male` и `female` **Voice Pool**, а также настраивать `clean_pocket_text` и параметры **Speech Pacing & Expressiveness**.
21. Как игрок, я хочу видеть путь, количество файлов, текущий объём и лимит кэша, менять квоту `cache_max_mb` / переключатель `cache_enabled` и очищать кэш кнопкой **Clear Cache**.
22. Как игрок, я хочу запускать контрольную проверку синтеза (**Test**), а также просматривать последние строки `mistral_voice.log` и копировать их в буфер обмена для баг-репорта.

### Сборка, безопасность (AV/SmartScreen) и дистрибуция
23. Как игрок, я хочу, чтобы Windows Defender и другие антивирусы не принимали установщик за троян-дроппер: DLL лежит рядом в `payload/`, а оба бинарника собраны MSVC с корректными ресурсами `VERSIONINFO` и манифестом `asInvoker` без UPX.
24. Как мейнтейнер, я хочу, чтобы GitHub Actions по тегу `v*` автоматически прогонял автотесты, собирал DLL и Companion App на `windows-latest` через MSVC, упаковывал `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` + `SHA256SUMS.txt` и публиковал GitHub Release.
25. Как мейнтейнер, я хочу обновить `build.ps1`, убрав захардкоженный путь `X:\Steam\...` и добавив автопоиск Steam, для удобной локальной разработки.

---

## Implementation Decisions

### 1. Модульная структура репозитория (монорепо, чистый C++17)

```text
luaw-mistral-voice/
├── src/
│   ├── core/                    # Общая переиспользуемая логика (без Godot ABI и без HTTP-сервера)
│   │   ├── config.hpp/.cpp      # Схема конфига (nlohmann/json), пути (%APPDATA%/%LOCALAPPDATA%/Portable), hot-reload
│   │   ├── credentials.hpp/.cpp # Windows Credential Manager (CredReadW/CredWriteW/CredDeleteW) + env fallback
│   │   ├── voice_router.hpp/.cpp# Извлечение позывного, гендерные Voice Pools, сессионный shuffle bag
│   │   ├── text_pipeline.hpp/.cpp# clean_pocket_rewrites + Speech Pacing & Expressiveness
│   │   ├── disk_cache.hpp/.cpp  # 128-bit dual FNV-1a ключ, атомарная запись .tmp->.pcm, LRU pruning по квоте
│   │   ├── tts_transport.hpp/.cpp# Интерфейс ITtsTransport + WinHTTP-реализация (POST /v1/audio/speech, GET /v1/audio/voices)
│   │   ├── dll_inspector.hpp/.cpp# Определение статуса DLL через GetFileVersionInfoW + SHA-256 + операции Install/Restore
│   │   └── steam_locator.hpp/.cpp# Поиск Steam (реестр + libraryfolders.vdf + appmanifest_*.acf)
│   ├── dll/
│   │   ├── pocket_voice.hpp/.cpp# Класс PocketVoice (пул 3 воркеров, очередь, оркестрация core)
│   │   ├── gdextension_entry.cpp# Минимальный Godot 4 GDExtension C ABI (luaw_voice_init, ClassDB)
│   │   └── luaw_voice.rc        # Win32 VERSIONINFO (ProductName="LUAW Mistral Voice", FileVersion)
│   └── companion/
│       ├── main.cpp             # Запуск локального HTTP-сервера, single-instance check, открытие браузера, auto-exit
│       ├── api_routes.hpp/.cpp  # REST API поверх cpp-httplib (/api/status, /api/install, /api/config, /api/voices, ...)
│       ├── web_assets/          # Ванильный HTML/CSS/JS интерфейс (конвертируется в C++ header на этапе сборки)
│       ├── companion.rc         # Win32 VERSIONINFO + иконка
│       └── companion.manifest   # Win32 asInvoker manifest
├── third_party/
│   ├── nlohmann/json.hpp        # Header-only JSON
│   └── httplib.h                # Header-only cpp-httplib
├── tests/                       # Автотесты на C++17 (DLL core + Companion HTTP API)
├── CMakeLists.txt               # Единая сборка MSVC (CI и локально) + поддержка MinGW dev-сборки
├── build.ps1                    # Локальный dev-скрипт с автопоиском Steam
└── .github/workflows/release.yml# CI: сборка MSVC, автотесты, упаковка ZIP + SHA256SUMS.txt, GitHub Release
```

### 2. Схема конфигурации (`mistral_voice.json`)

```json
{
  "schema_version": 2,
  "api_key": "",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "callsign_pool",
  "cache_enabled": true,
  "cache_max_mb": 100,
  "cache_dir": "",
  "clean_pocket_text": true,
  "speech": {
    "expressiveness": null,
    "pace": "normal",
    "insert_pauses": false,
    "emergency_heuristics": false
  },
  "voices": {
    "george": "gb_oliver_neutral",
    "michael": "en_paul_neutral",
    "bill_boerst": "en_paul_cheerful",
    "eve": "gb_jane_confident",
    "mary": "gb_oliver_confident",
    "jane": "gb_jane_neutral"
  },
  "voice_pools": {
    "male": ["gb_oliver_neutral", "en_paul_neutral", "en_paul_cheerful", "gb_oliver_confident"],
    "female": ["gb_jane_neutral", "gb_jane_confident"]
  }
}
```

**Инварианты конфигурации и хранения ([ADR-0001](file:///C:/Users/--/source/repos/luaw-mistral-voice/docs/adr/0001-storage-layout-and-portable-override.md)):**
- **Выбор активного конфига:** если рядом с DLL существует `mistral_voice.json` — активен **Portable Mode** (используется этот файл). Иначе используется `%APPDATA%\luaw-mistral-voice\mistral_voice.json` (создаётся автоматически при первом запуске).
- **Кэш и логи:** по умолчанию в `%LOCALAPPDATA%\luaw-mistral-voice\cache\` и `%LOCALAPPDATA%\luaw-mistral-voice\mistral_voice.log` (если в конфиге явно задан `cache_dir` — используется он, относительный путь трактуется от каталога конфига).
- **Приоритет API-ключа:** `mistral_voice.json` (если `"api_key"` непустой) → Windows Credential Manager (target `LUAW-Mistral-Voice:api_key`) → `MISTRAL_API_KEY` (process env) → `HKCU\Environment\MISTRAL_API_KEY`.
- **Hot-reload:** в `PocketVoice::say()` проверяется `last_write_time` активного `mistral_voice.json` не чаще раза в 1.5 секунды; при изменении конфиг перечитывается в `std::shared_ptr<const MistralConfig>` и атомарно подменяется под `mu_`. Если JSON битый — старый валидный конфиг сохраняется, ошибка пишется в лог.

### 3. Voice Router, Callsign Extraction и Shuffle Bag ([ADR-0003](file:///C:/Users/--/source/repos/luaw-mistral-voice/docs/adr/0003-session-shuffle-bag-gendered-voice-pools.md))
- **Соответствие слотов полу:** `george`, `michael`, `bill_boerst` → `male`; `eve`, `mary`, `jane` → `female`. Неизвестные слоты (если игра добавит новые) по умолчанию маппятся в `male` с fallback на любой непустой пул.
- **Извлечение позывного (`extract_callsign`):** детерминированный парсер типовых ATC-позывных в начале или конце реплики (авиакомпания + 1–4 цифры/буквы, например `United 412`, `Lufthansa 804 Heavy`, `Speedbird 12A`; GA-позывные вида `November 4 2 8 Bravo` / `Skyhawk 72A` / `Cessna 182`). Нормализация регистра и пробелов перед поиском в карте.
- **Shuffle bag на сессию:** для каждого пола поддерживается перемешанная колода (`std::mt19937` с `std::random_device`) из соответствующего пула. При появлении нового позывного берётся следующий голос из колоды и записывается в `callsign_bindings_[normalized_callsign]`. Когда колода пустеет — она перетасовывается заново.
- **Жизненный цикл привязок:** живёт в памяти на один запуск игры (`PocketVoice`), сбрасывается при перезапуске игры или при изменении `voice_pools` через hot-reload.
- **Fallback:** если `voice_mode == "slots"`, либо позывной не извлечён, либо оба пула пусты — используется `voices[slot]` (и крайний fallback `"en_paul_neutral"`).

### 4. Speech Pacing & Expressiveness и Дисковый LRU-кэш
- **Пайплайн текста:**
  1. `clean_pocket_rewrites(text)` (если `clean_pocket_text == true`).
  2. Если `speech.insert_pauses == true`: вставка `[pause]` после позывного / перед ключевыми разделителями.
  3. Если `speech.pace != "normal"`: префикс `[pace=fast]` или `[pace=slow]`.
  4. Если `speech.emergency_heuristics == true`: при совпадении ключевых слов (`going around`, `mayday`, `pan-pan`, `unable`) добавляется тег срочности/быстрого темпа.
- **Запрос к Mistral API (`POST /v1/audio/speech`):** формируется через `nlohmann::json` (`model`, `input`, `voice_id`, `response_format: "wav"`, и опционально `expressiveness` float `1.0–4.0` если задан).
- **Ключ кэша:** `fnv1a_hex(model + "|" + voice_id + "|" + expressiveness_str + "|" + final_text)`.
- **LRU-квота (`cache_max_mb`, по умолчанию `100`, `0` = без лимита):** при старте `PocketVoice::start()` запускается фоновый проход по `cache_dir`; если суммарный размер `.pcm` файлов превышает квоту, удаляются самые старые по `last_write_time` файлы до достижения ~85% квоты (чтобы не чистить на каждом файле). При попадании в кэш `last_write_time` файла обновляется (touch).

### 5. Companion App: Zero-Resident архитектура и API ([ADR-0002](file:///C:/Users/--/source/repos/luaw-mistral-voice/docs/adr/0002-cpp-local-http-companion-app.md), [ADR-0004](file:///C:/Users/--/source/repos/luaw-mistral-voice/docs/adr/0004-separate-payload-dll-and-msvc-release-builds.md))
- **Упаковка релиза:**
  ```text
  LUAW-Mistral-Voice-vX.Y.Z-win64.zip
  ├── luaw-mistral-voice.exe
  ├── payload/
  │   └── libluawvoice.windows.template_release.x86_64.dll
  ├── README.txt
  └── SHA256SUMS.txt
  ```
- **Жизненный цикл процесса:**
  - Именованный mutex (`Local\LUAW_Mistral_Voice_Companion`) + файл с активным портом в `%LOCALAPPDATA%\luaw-mistral-voice\ui.port`: повторный запуск открывает существующий `http://127.0.0.1:<port>` и завершается.
  - Сервер биндится строго на `127.0.0.1` (случайный свободный порт), генерирует per-session токен CSRF/API для мутирующих `POST`-запросов, открывает `http://127.0.0.1:<port>/` через `ShellExecuteW`.
  - Фронтенд держит лёгкий SSE-поток `/api/events` (или heartbeat каждые 2 сек). Когда число активных клиентов падает до 0 и в течение 5–10 секунд не поступает новых запросов — сервер штатно останавливается и процесс завершается. Также в UI есть явная кнопка **Exit**.
  - Никакого трея, никаких фоновых служб, никакого `--launch %command%`.
- **Идентификация DLL и защита `.bak`:**
  - `GetFileVersionInfoW` читает `ProductName` и `FileVersion` целевого `libluawvoice...dll` без `LoadLibrary`.
  - `ProductName == "LUAW Mistral Voice"` → наш мод (сравниваем `FileVersion` и SHA-256 с `payload/libluawvoice...dll`, показываем *Active* или *Update Available*). Никогда не пишем этот файл в `.bak`.
  - Нет нашего `ProductName` → оригинальный DLL игры. Если `.bak` отсутствует или его SHA-256 отличается от текущего файла (вышел патч Steam) → обновляем `.bak` перед копированием `payload/` через `CopyFileW`.
- **Локальные HTTP-эндпоинты Companion App:**
  - `GET /` — встроенный SPA (HTML/CSS/JS).
  - `GET /api/status` — путь к игре (автодетект/выбранный), статус DLL, версия, режим конфига (AppData / Portable), наличие API-ключа, статистика кэша.
  - `POST /api/game-dir` — ручной выбор папки игры.
  - `POST /api/install` — Install / Re-apply (обновление `.bak` при необходимости + `CopyFileW`).
  - `POST /api/restore` — Restore Original из `.bak`.
  - `GET /api/config` / `POST /api/config` — чтение и атомарное сохранение `mistral_voice.json` + сохранение/удаление ключа в Windows Credential Manager.
  - `POST /api/test-connection` — проверка ключа и доступности `api.mistral.ai` (с диагностикой WinHTTP proxy / ошибки подключения для подсказки по Proxifier).
  - `GET /api/voices` — прокси-запрос к `GET https://api.mistral.ai/v1/audio/voices` (ключ не светится в браузере).
  - `POST /api/preview` — синтез короткой тестовой ATC-фразы через `POST /v1/audio/speech` и возврат `audio/wav` в `<audio>`.
  - `POST /api/cache/clear` — очистка кэша.
  - `GET /api/logs` — последние N строк `mistral_voice.log`.
  - `GET /api/events` / `POST /api/shutdown` — heartbeat автовыхода и явное завершение.

### 6. CI и релизы (GitHub Actions)
- Workflow `.github/workflows/release.yml` на `windows-latest`:
  - Конфигурация и сборка через CMake + MSVC (`cl.exe`, Release x64), без UPX.
  - Прогон всех автоматических C++ тестов (`ctest`).
  - Сборка архива `LUAW-Mistral-Voice-vX.Y.Z-win64.zip` и генерация `SHA256SUMS.txt`.
  - Публикация GitHub Release по тегу `v*`.
  - Документированная процедура интеграции SignPath.io (бесплатная OSS-подпись кода) и зеркалирования ZIP на Nexus Mods.

---

## Testing Decisions

### Определение хорошего теста
Тесты проверяют **внешнее наблюдаемое поведение** системы через публичные границы (состояние файлов на диске, возвращаемые PCM-буферы, статусы задач, HTTP-ответы API), а не внутреннюю структуру классов или приватные методы.

### Согласованные швы тестирования (Test Seams)

1. **Автоматический шов 1 — Ядро DLL (`PocketVoice` + `src/core/`):**
   - **Точка входа:** публичный интерфейс `PocketVoice` (`add_voice`, `start`, `say`, `status`, `about`, `take`, `forget`, `stop`) + модули `src/core/` с подменным `ITtsTransport` (in-memory stub вместо реального WinHTTP) и изолированной временной директорией.
   - **Что проверяется:**
     - Приоритет конфига (Portable Mode vs `%APPDATA%`), hot-reload при изменении `mistral_voice.json` и устойчивость к битому JSON.
     - Извлечение позывных разных форматов, гендерный shuffle bag, sticky Callsign Binding, сброс при смене `voice_pools`, fallback на `voices[slot]` при отсутствии позывного.
     - `clean_pocket_rewrites` + теги пауз/темпа/эмоций + передача `expressiveness`.
     - Попадание/промах кэша, смена ключа кэша при изменении модели/голоса/выразительности, LRU-очистка при превышении `cache_max_mb`.
     - Приоритет чтения API-ключа (JSON → Credential Manager → env).

2. **Автоматический шов 2 — Companion App (локальный HTTP API):**
   - **Точка входа:** реальные HTTP-запросы к роутеру `cpp-httplib` на `127.0.0.1:0` с временными директориями (имитация папки Steam с фейковой «оригинальной» DLL и временными `%APPDATA%`/`%LOCALAPPDATA%`) и mock-сервером Mistral API.
   - **Что проверяется:**
     - Детекция статусов DLL (vanilla / mod active / outdated / Steam-overwritten / restored) и защита `.bak` от перезаписи мод-DLL.
     - Полный цикл `Install -> Restore -> Steam Patch Simulation -> Re-apply`.
     - Чтение/запись конфига, маскирование и сохранение ключа, `/api/voices`, `/api/preview`, `/api/cache/clear`, `/api/logs`.
     - Логика авто-завершения сервера после закрытия последнего клиента.

3. **Обязательные ручные гейты приёмки пользователем (User Verification Gates):**
   > [!IMPORTANT]
   > Следующие проверки **НЕ автоматизируются агентом** и должны быть выделены как явные обязательные шаги/тикеты приёмки пользователем после реализации:
   - **Ручная проверка DLL на реальной игре (выполняет пользователь):** прогон `Line Up and Wait.exe -- --voice-check=...` и живая игровая сессия в *Line Up and Wait* (проверка качества `voxtral-mini-tts-3-1`, sticky Callsign Binding в реальном эфире, hot-reload конфига во время игры, пауз/эмоций и отсутствия зависаний).
   - **Ручная проверка Companion App (выполняет пользователь):** запуск собранного `luaw-mistral-voice.exe`, проверка реакции Windows Defender/SmartScreen, автопоиска реальной папки Steam, Install / Restore / Re-apply, загрузки реальных голосов Mistral + Preview, сохранения ключа в Windows Credential Manager и подтверждение чистого автовыхода процесса после закрытия вкладки браузера (0 фоновых процессов во время игры).

---

## Out of Scope

- **Steam `--launch %command%` wrapper:** сознательно исключён ради строгого принципа zero-resident (ничего не висит в памяти во время игры) и снижения риска ложных срабатываний AV. Восстановление после патчей Steam выполняется в 1 клик через **Re-apply** в Companion App.
- **Иконка в системном трее и фоновые службы Windows:** Companion App запускается только по клику пользователя и автоматически завершается при закрытии вкладки.
- **Интеграция со Steam Workshop:** технически невозможно для замены нативной GDExtension DLL без официальной поддержки разработчика игры.
- **Инъекция UI внутрь процесса Godot:** хрупко между минорными версиями Godot и не решает установку DLL.
- **Клонирование голосов (загрузка собственных аудиосемплов через `POST /v1/audio/voices`):** Companion App отображает и использует уже существующие кастомные голоса аккаунта, но не реализует мастер создания новых клонов.
- **Поддержка Linux / macOS:** целевая платформа — Windows x64 (под текущую Steam-сборку *Line Up and Wait*).

---

## Further Notes

- **Миграция пользователей v1:** если у пользователя уже лежит `mistral_voice.json` v1 в папке игры, DLL v2 подхватит его в режиме **Portable Mode** (все поля v2 имеют безопасные дефолты, поэтому старый конфиг продолжит работать без поломок). В Companion App можно показать индикатор *«Portable Mode (active config in game folder)»* с подсказкой, если пользователь захочет перенести конфиг в `%APPDATA%`.
- **Эволюция аудио-формата:** при желании в будущем можно переключиться на `response_format: "pcm"` или стриминг (`stream: true`), если Godot-интеграция будет поддерживать потоковую выдачу; текущий контракт `PocketVoice::take()` требует полный PCM-буфер, поэтому `wav` с извлечением `data`-чанка остаётся оптимальным и проверенным решением.
- **Снижение SmartScreen-предупреждений до SignPath:** публикация `SHA256SUMS.txt`, открытых логов сборки GitHub Actions и, при необходимости, ручной сабмит релизных бинарников в Microsoft Security Intelligence (false-positive submission).
