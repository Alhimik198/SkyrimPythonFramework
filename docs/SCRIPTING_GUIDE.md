# Руководство по написанию скриптов SPF

> **Свой ИИ в игре.** Claude, Codex или Cursor могут сами писать и проверять скрипты в запущенном Skyrim: [CONNECT_AI.md](CONNECT_AI.md).

*Также доступно на [английском языке](SCRIPTING_GUIDE_EN.md).*

Руководство описывает, как писать модули для The Elder Python Scrolls: от первого скрипта до механик, интерфейсов, работы с Papyrus и сохранения данных. Полный список функций с точными сигнатурами лежит в [API_REFERENCE.md](API_REFERENCE.md); он генерируется из кода. Как устроен фреймворк, описано в [MOD_DESCRIPTION.md](https://github.com/Alhimik198/SkyrimPythonFramework/blob/master/docs/MOD_DESCRIPTION.md).

Содержание:

1. [Быстрый старт](#1-быстрый-старт)
2. [Модуль: структура и манифест](#2-модуль-структура-и-манифест)
3. [Жизненный цикл модуля и игры](#3-жизненный-цикл-модуля-и-игры)
4. [Главное правило: потоки и время](#4-главное-правило-потоки-и-время)
5. [События](#5-события)
6. [Горячие клавиши](#6-горячие-клавиши)
7. [Таймеры](#7-таймеры)
8. [Асинхронные задачи (async/await)](#8-асинхронные-задачи-asyncawait)
9. [Чтение состояния игры](#9-чтение-состояния-игры)
10. [Изменение мира и персонажей](#10-изменение-мира-и-персонажей)
11. [Формы: поиск, клоны, правки](#11-формы-поиск-клоны-правки)
12. [Хранение данных](#12-хранение-данных)
13. [Механики (Mechanic)](#13-механики-mechanic)
14. [Поведения форм (FormBehavior)](#14-поведения-форм-formbehavior)
15. [Боевые правила урона](#15-боевые-правила-урона)
16. [Интерфейс: HUD, окна, MCM](#16-интерфейс-hud-окна-mcm)
17. [Papyrus: вызовы, события, экспорт](#17-papyrus-вызовы-события-экспорт)
18. [Пакетное чтение (Batch)](#18-пакетное-чтение-batch)
19. [Ошибки, watchdog, карантин](#19-ошибки-watchdog-карантин)
20. [Безопасность: trust_level](#20-безопасность-trust_level)
21. [Горячая перезагрузка](#21-горячая-перезагрузка)
22. [Отладка и Control Center](#22-отладка-и-control-center)
23. [Разработка вне игры: IDE, тесты](#23-разработка-вне-игры-ide-тесты)
24. [Производительность](#24-производительность)
25. [Типичные ошибки](#25-типичные-ошибки)
26. [Справочник событий](#26-справочник-событий)
27. [Настройки INI](#27-настройки-ini)

---

## 1. Быстрый старт

Модули лежат в `Data/PythonScripts/<id модуля>/` (по аналогии с `Data/Scripts` у Papyrus). Мод со скриптом для MO2 выглядит так: `MyMod/PythonScripts/my_module/main.py`. Сколько бы таких модов ни было, MO2 сольёт их в одну папку.

Создайте папку `Data/PythonScripts/my_first/` и положите в неё два файла.

`spf_module.json`:

```json
{
  "id": "my_first",
  "name": "My First Module",
  "version": "0.1.0",
  "entry": "main.py"
}
```

`main.py`:

```python
import spf


@spf.on("game_loaded")
def _greet(ev: spf.EventContext) -> None:
    player = spf.get_player()
    if player is not None:
        spf.show_notification(f"Привет, {player.name}! HP: {player.health:.0f}")


@spf.on_hotkey("F6", shift=True)
def _heal(_ev: spf.EventContext) -> None:
    spf.restore_actor_value(spf.PLAYER_FORM_ID, "Health", 50)
    spf.show_notification("+50 HP")


def on_load() -> None:
    spf.log_info("my_first загружен")
```

Запустите игру и загрузите сейв: появится приветствие, а Shift+F6 будет лечить игрока. Если игра уже запущена, сохраните файл — модуль перезагрузится сам (см. [раздел 21](#21-горячая-перезагрузка)).

Проверить, что модуль загрузился, можно в Control Center (Shift+F5), вкладка «Скрипты». Подробности — в `Documents/My Games/Skyrim Special Edition/SKSE/SkyrimPythonFramework.log`.

---

## 2. Модуль: структура и манифест

```
scripts/
  my_mod/
    spf_module.json     ← манифест (обязателен)
    main.py             ← точка входа (имя задаётся в "entry")
    helpers.py          ← свои вспомогательные файлы
    data/…              ← любые данные модуля
```

Поля манифеста:

| Поле | Обязательно | По умолчанию | Описание |
|---|---|---|---|
| `id` | да | имя папки | Уникальный идентификатор модуля. Используется как владелец ресурсов, пространство имён хранилища, префикс экспортов в Papyrus. Только латиница, цифры, `_`. |
| `name` | нет | | Человекочитаемое имя. |
| `version` | нет | | Версия модуля (строка). |
| `entry` | да | | Файл точки входа относительно папки модуля. |
| `trust_level` | нет | `standard` | `standard`, `restricted` или `trusted` (см. [раздел 20](#20-безопасность-trust_level)). |
| `enabled` | нет | `true` | `false` — модуль не загружается. |
| `reloadable` | нет | `true` | Разрешена ли горячая перезагрузка. |
| `description` | нет | | Описание, видно в Control Center. |
| `dependencies` | нет | `[]` | Список `id` модулей, которые нужно загрузить раньше. |
| `category` | нет | | Группа в Control Center по умолчанию. Если у игрока такой нет, она появится сама; его собственный выбор важнее. |
| `uses_mods` | нет | `[]` | Чужие моды, которыми пользуется скрипт: `name`, `url`, `required`, `note`. Видны в описании модуля в Control Center. |

**Чужие моды.** Взяли анимацию, звук или предмет из мода — сразу впишите его в `uses_mods`. При публикации этот список переносится в требования на странице мода:

```json
"uses_mods": [
  {
    "name": "Immersive Interactions - Animated Actions",
    "url": "https://www.nexusmods.com/skyrimspecialedition/mods/47670",
    "required": false,
    "note": "AO_IdleKnock; without it IdleWave"
  }
]
```

Старайтесь, чтобы `required` оставалось `false`: давайте ванильный запасной вариант ([анимации из других модов](#анимации-из-других-модов-по-шагам)). Установлены ли моды у игрока, фреймворк не проверяет.

**Забытый мод SPF подскажет.** При загрузке скрипта он читает его код и пишет предупреждение в журнал модуля и в `SkyrimPythonFramework.log`, если в `uses_mods` нет мода, который скрипт явно использует:

```text
uses PapyrusUtil (StorageUtil), but uses_mods in spf_module.json does not name it
```

Видны классы известных расширений Papyrus (`PO3_SKSEFunctions`, `StorageUtil`, `UIExtensions`...), функции `spf`, которым нужен чужой мод (`spf.choose`, `spf.launch_arrow`...), и имена плагинов `"Имя.esp"`, если список пуст. Скрипт работает как обычно. Анимации, звуки и имена, собранные на ходу, проверка не видит: их вписывайте сами.

**Вспомогательные файлы.** Папка модуля — это Python-пакет. Свои файлы импортируйте относительно:

```python
from . import helpers                 # scripts/my_mod/helpers.py
from .combat.rules import apply_rules # scripts/my_mod/combat/rules.py (подпапке нужен __init__.py)
```

- Такие модули принадлежат только вашему модулю: `helpers.py` у двух разных модулей не конфликтуют.
- Правка любого файла в папке модуля перезагружает модуль вместе со всеми его вспомогательными файлами.
- На вспомогательные файлы распространяется `trust_level` модуля.
- Абсолютный импорт (`import helpers`) тоже работает (папка модуля на время загрузки добавляется в `sys.path`), но так имя попадает в общее пространство и может совпасть с файлом другого модуля. Используйте относительный импорт.

**Имя модуля внутри Python.** `main.py` загружается как пакет `spf_mods.<id>`, вспомогательные файлы — как `spf_mods.<id>.<имя>`. Не импортируйте чужие модули напрямую: для связи между модулями используйте события ([5](#5-события)) или экспорты в Papyrus ([17](#17-papyrus-вызовы-события-экспорт)).

---

## 3. Жизненный цикл модуля и игры

### Функции модуля

| Функция в `main.py` | Когда вызывается |
|---|---|
| `on_load()` | Сразу после выполнения кода модуля: при старте и при каждой перезагрузке модуля. |
| `on_unload()` | Перед выгрузкой или перезагрузкой модуля. Подписки, таймеры и прочее снимаются автоматически, здесь освобождайте только свои ресурсы: открытые файлы, внешние соединения. |

Обе функции необязательны.

**Важно:** модули загружаются на этапе `data_loaded`, когда игра стоит в главном меню. В `on_load()` ещё нет ни игрока, ни мира: `get_player()` вернёт `None`. Всё, что требует загруженной игры, делайте в обработчике `game_loaded` или `new_game`.

### События жизненного цикла

| Событие | Когда | Полезная нагрузка (`ev.payload`) |
|---|---|---|
| `data_loaded` | Игра загрузила ESP/ESM (главное меню). Модули обычно уже загружены, поэтому в своём коде это событие видно редко. | — |
| `game_pre_load` | Начало загрузки сейва. | — |
| `game_loaded` | Сейв загружен, первый кадр в мире. Журнал форм уже восстановлен. | `success: bool` |
| `new_game` | Начата новая игра. | — |
| `game_saving` | Перед записью сейва. Последний момент, чтобы положить данные в хранилище: игра ждёт обработчики, но не дольше 0,3 с на все скрипты вместе. Автосохранение и быстрое сохранение пишет отдельный поток, поэтому в обработчике можно читать игру, класть данные в хранилище и менять `set_global_value`, `set_game_setting`, `set_activation_blocked`, `set_time_scale`; остальные изменения мира выполнятся сразу после сохранения, а `place_at_me`, вопросы об окнах, лучи и Papyrus вернут `None`. То, что в `async`-обработчике идёт после первого ожидания, в этот сейв уже не попадёт. | — |
| `forms_restored` | Журнал форм применён после загрузки (перед `game_loaded`). | `applied`, `failed`, `clones` (ключ клона → FormID) |

Типичный шаблон:

```python
import spf

_state = spf.get_save_storage()


@spf.on("game_loaded")
def _on_loaded(ev: spf.EventContext) -> None:
    if not ev.payload.get("success", True):
        return
    visits = int(_state.get("visits", 0)) + 1
    _state.set("visits", visits)
    spf.show_notification(f"Загрузка №{visits} этого сейва")


@spf.on("new_game")
def _on_new_game(_ev: spf.EventContext) -> None:
    spf.log_info("Новая игра: хранилище сейва пустое")
```

### Сессии

Каждая загрузка сейва и каждая новая игра — новая **сессия** (`ev.session_gen`, `spf.get_session_info()`). При смене сессии SPF:
- отбрасывает игровые задачи прошлой сессии, которые ещё не выполнились;
- отменяет асинхронные задачи с `session_bound=True` (по умолчанию);
- очищает хранилище сейва (`get_save_storage()`) и подставляет данные загружаемого сейва;
- откатывает правки форм и применяет журнал нового сейва.

Подписки на события, таймеры и горячие клавиши живут, пока загружен модуль, а не одну сессию. Если таймер должен работать только в загруженной игре, учитывайте это сами (см. [раздел 7](#7-таймеры)).

---

## 4. Главное правило: потоки и время

Это самый важный раздел. Его понимание избавит от большинства проблем.

### Ваш код работает не в игровом потоке

Все обработчики, таймеры и корутины выполняются в **отдельном рабочем потоке Python**. Поэтому:

- **Медленный скрипт не снижает FPS.** Вычисления хоть на 50 мс игре не мешают (но мешают другим модулям, см. ниже).
- **Чтение состояния игры — синхронный запрос.** `spf.get_player()` отправляет задачу в игровой поток и ждёт ответ. Обычно это меньше кадра, но не бесплатно: десятки таких вызовов подряд — это десятки кадров ожидания. Для массовых чтений есть [Batch](#18-пакетное-чтение-batch).
- **Чтение может вернуть `None`.** Это происходит при таймауте (`sync_query_timeout_ms`, 750 мс), во время загрузочного экрана или если окно игры свёрнуто (игровой поток стоит). **Всегда проверяйте результат на `None`.**
- **Изменения выполняются асинхронно.** `spf.add_item(...)` ставит действие в очередь и применяет его в ближайшем кадре. Обычно функция возвращает `True`, если действие принято в очередь, а не что оно уже выполнено. Если сразу после изменения прочитать то же значение, можно получить ещё старое.

### Один рабочий поток на всех

Все модули делят один рабочий поток. Пока ваш обработчик работает, другие модули ждут. Отсюда правила:

- обработчик должен быстро завершаться. Длинную работу разбивайте на шаги с `await spf.sleep(...)` ([раздел 8](#8-асинхронные-задачи-asyncawait));
- никогда не используйте `time.sleep()`: он останавливает всех. Используйте таймеры или `await spf.sleep()`;
- потоки (`threading`) запрещены уровнем доверия `standard`, и не зря: движок Skyrim не потокобезопасен, а весь SDK рассчитан на один поток;
- обработчик, работающий дольше 2 секунд, прерывается watchdog'ом ([раздел 19](#19-ошибки-watchdog-карантин)).

### Паузы и меню

Когда игра на паузе (открыто меню, консоль), таймеры и `spf.sleep()` с `pause_in_menus=True` (по умолчанию) замирают. События при этом продолжают приходить: например, `menu_open_close` придёт как раз во время паузы. Проверить состояние можно через `spf.is_game_paused()`.

---

## 5. События

### Подписка

```python
import spf


@spf.on("actor_death")
def _on_death(ev: spf.EventContext) -> None:
    if ev.payload["killer_is_player"]:
        spf.show_notification("Ещё один враг повержен")
```

Параметры `spf.on(event_name, *, priority=0, once=False, owner=None, predicate=None, throttle_sec=0.0)`:

| Параметр | Смысл |
|---|---|
| `priority` | Обработчики с большим приоритетом вызываются раньше. |
| `once` | Вызвать один раз и отписаться. |
| `predicate` | Функция `(ev) -> bool`. Обработчик вызывается, только если она вернула `True`. Удобно для фильтров. |
| `throttle_sec` | Не вызывать чаще, чем раз в N секунд. Лишние события пропускаются, а не копятся. |
| `owner` | Владелец подписки. По умолчанию это текущий модуль, обычно не указывается. |

```python
@spf.on(
    "actor_hit",
    predicate=lambda ev: ev.payload["target_is_player"] and ev.payload["is_power_attack"],
    throttle_sec=1.0,
)
def _ouch(ev: spf.EventContext) -> None:
    spf.show_notification("Мощный удар!")
```

### Объект события `EventContext`

| Поле | Тип | Описание |
|---|---|---|
| `name` | `str` | Имя события. |
| `source` | `str` | Источник: `native` (игра), `skse`, `input`, `papyrus`, `papyrus_vm`, `python`, `lifecycle` и т. п. |
| `timestamp_ms` | `int` | Время возникновения. |
| `session_gen` | `int` | Номер сессии, в которой событие возникло. |
| `payload` | `dict` | Данные события (см. [раздел 26](#26-справочник-событий)). |

### Подписка без декоратора и отписка

```python
from spf.events import bus

sub_id = bus.subscribe("combat_state", handler, priority=5)
spf.off(sub_id)       # по id
spf.off(handler)      # или по функции
```

Подписки модуля снимаются автоматически при выгрузке и перезагрузке, в том числе созданные внутри обработчиков и таймеров.

### Подписка ленивая

Источник события в C++ включается, только когда на него подписан хотя бы один модуль. Поэтому подписывайтесь только на то, что нужно: подписка на `actor_hit` в большом бою — это сотни событий в секунду.

### Свои события

Модули могут общаться через события:

```python
# модуль A
spf.emit_event("quests.bounty_completed", {"target_id": 0x1A2B3, "reward": 500})

# модуль B
@spf.on("quests.bounty_completed")
def _reward(ev: spf.EventContext) -> None:
    spf.add_item(spf.PLAYER_FORM_ID, 0xF, ev.payload["reward"])   # 0xF — золото
```

Используйте префикс своего модуля в имени события, чтобы не пересекаться с другими.

События SKSE ModEvent (их шлют Papyrus-скрипты через `SendModEvent`):

```python
@spf.on_mod_event("MyQuest_Started")
def _on_mod(ev: spf.EventContext) -> None:
    spf.log_info(f"str={ev.payload['str_arg']} num={ev.payload['num_arg']}")
```

Отправить ModEvent в Papyrus: `spf.send_mod_event(...)` (сигнатура в справочнике).

---

## 6. Горячие клавиши

```python
@spf.on_hotkey("F7", shift=True)
def _a(_ev): ...

@spf.on_hotkey("K", ctrl=True, alt=True, throttle_sec=0.5)
def _b(_ev): ...

@spf.on_hotkey(0x2D)          # VK-код Win32 (здесь Insert)
def _c(_ev): ...
```

- Имена клавиш: `F1`…`F12`, `A`…`Z`, `0`…`9`, `ESC`, `SPACE`, `TAB`, `ENTER`, `INSERT`, `DELETE`, `HOME`, `END`. Для остальных клавиш передавайте VK-код числом.
- `throttle_sec` по умолчанию 0,25 с: защита от автоповтора при удержании клавиши.
- Зарегистрированное сочетание перехватывается, и игра его **не получает**. Если занять клавишу без модификаторов (например, просто `K`), её игровое действие перестанет работать. Поэтому берите сочетания с Shift/Ctrl/Alt.
- Shift+F5 занят Control Center (меняется в панели: вкладка модулей → «Registered Hotkeys» → «Change», или `toggle_vk` в INI).
- Список занятых сочетаний: Control Center → «Настройки», или `spf.list_registered_hotkeys()`.
- В обработчик приходит событие `key_down`, в `payload`: `vk`, `scan_code`, `key`, `shift`, `ctrl`, `alt`.
- Игрок может сменить сочетание прямо в Control Center: клик по клавише в колонке «Hotkeys». Переназначение сохраняется в `module_settings.json` и подставляется в `on_hotkey` при загрузке модуля, поэтому код скрипта не меняется. В `payload` тогда приходит уже новая клавиша, так что не сравнивайте `vk` вручную, полагайтесь на декоратор.

---

## 7. Таймеры

```python
timer_id = spf.after(5.0, lambda: spf.show_notification("Прошло 5 секунд"))
tick_id = spf.every(1.0, _update)    # каждую секунду
spf.cancel_timer(tick_id)
```

- Колбэк вызывается **без аргументов**.
- `pause_in_menus=True` (по умолчанию): время в меню и на паузе не считается. Поставьте `False` для реального времени.
- Точность — примерно кадр рабочего цикла. Для игровой логики этого достаточно, для анимации нет.
- Таймеры модуля отменяются при его выгрузке, но **не** при загрузке другого сейва. Если таймер имеет смысл только в загруженной игре, создавайте его в `game_loaded` и отменяйте в `game_pre_load`:

```python
_tick: int | None = None


@spf.on("game_loaded")
def _start(_ev) -> None:
    global _tick
    if _tick is None:
        _tick = spf.every(2.0, _poll)


@spf.on("game_pre_load")
def _stop(_ev) -> None:
    global _tick
    if _tick is not None:
        spf.cancel_timer(_tick)
        _tick = None
```

---

## 8. Асинхронные задачи (async/await)

Корутины позволяют писать длинные сценарии линейно, не блокируя рабочий поток:

```python
@spf.async_task()
async def countdown(seconds: int) -> None:
    for i in range(seconds, 0, -1):
        spf.show_notification(f"{i}…")
        await spf.sleep(1.0)
    spf.show_notification("Старт!")


@spf.on_hotkey("F8", shift=True)
def _go(_ev) -> None:
    countdown(3)          # возвращает AsyncTask сразу; корутина идёт в фоне
```

Что можно ждать через `await`:

| Выражение | Что делает |
|---|---|
| `await spf.sleep(sec, pause_in_menus=True)` | Пауза без блокировки. |
| `await spf.wait_for_event(name, predicate=None, timeout=None)` | Ждать событие; при таймауте возвращает `None`. |
| `await spf.call_papyrus_static(...)` / `call_papyrus_method(...)` | Результат вызова Papyrus (см. [раздел 17](#17-papyrus-вызовы-события-экспорт)). |
| `await spf.papyrus.script("X").Func(...)` | То же через прокси. |
| `await spf.together(a(), b())` | Выполнить корутины одновременно и дождаться всех; возвращает список результатов. |

```python
@spf.async_task()
async def wait_for_kill() -> None:
    spf.show_notification("Убейте кого-нибудь за 30 секунд")
    ev = await spf.wait_for_event(
        "actor_death",
        predicate=lambda e: e.payload["killer_is_player"],
        timeout=30.0,
    )
    spf.show_notification("Успели!" if ev else "Время вышло")
```

- `spf.spawn_task(coro, name="...", session_bound=True)` запускает корутину без декоратора.
- `AsyncTask.cancel()` отменяет задачу; `add_done_callback(fn)` вызывает `fn` по завершении.
- `session_bound=True` (по умолчанию): задача отменяется при загрузке другого сейва или новой игре. Ставьте `False`, только если задача не трогает игровой мир.
- Каждый шаг корутины (участок между `await`) проходит через watchdog, как обычный обработчик. Поэтому между `await` тоже не должно быть долгих вычислений.
- Обычные синхронные функции SPF (`get_player()` и др.) можно вызывать внутри корутины как обычно.
- Это **не** `asyncio`: событийный цикл свой. `asyncio.sleep` и библиотеки на `asyncio` не работают, используйте `spf.sleep` и `spf.wait_for_event`.

---

## 9. Чтение состояния игры

Все функции чтения возвращают **снимки**: неизменяемые dataclass'ы на момент вызова, или `None`.

### Игрок и персонажи

```python
p = spf.get_player()                 # ActorSnapshot | None
if p:
    p.name, p.level, p.health, p.max_health, p.health_pct
    p.magicka, p.stamina, p.pos.x, p.pos.y, p.pos.z
    p.cell_name, p.worldspace_name, p.is_in_combat, p.is_sneaking
    p.is_weapon_drawn, p.gold_count, p.is_dead

npc = spf.get_actor(0x0001A694)          # любой актёр по FormID ссылки
ext = spf.get_actor_extended(0x14)       # раса, цель в бою, текущий пакет AI, эффекты…
av = spf.get_actor_value(0x14, "OneHanded")   # ActorValueSnapshot(current, base, permanent, max)
```

`spf.PLAYER_FORM_ID` (= `0x14`) — ссылка на игрока.

### Окружение

```python
w = spf.get_world()            # время суток, дни, погода, ячейка, мир
crosshair = spf.get_crosshair_ref()
nearby = spf.get_references_in_range(spf.PLAYER_FORM_ID, radius=2048, actors_only=True) or []
for ref in nearby:
    print(ref.name, ref.distance, ref.is_dead)
details = spf.get_ref_details(ref_id)     # позиция, угол, масштаб, владелец, замок…
spf.get_distance(ref_a_id, ref_b_id)         # второй по умолчанию — игрок
spf.has_line_of_sight(observer_id, target_id)
```

**Фильтр по типу базовой формы.** В городах ближайшие 256 ссылок — почти сплошь статика, и нужные предметы в выборку не попадают. Фильтр `base_form_types` работает в движке **до** ограничения в 256, поэтому в людных ячейках используйте его, а не фильтрацию большого списка в Python:

```python
potions = spf.get_references_in_range(
    spf.PLAYER_FORM_ID, radius=1500, base_form_types=[46, 32]   # 46 ALCH, 32 MISC
) or []
for ref in potions:
    print(ref.name, ref.base_form_type, ref.distance)            # base_form_type — тип базовой формы
```

**Отключённые объекты.** По умолчанию поиск пропускает отключённые (невидимые) ссылки: подобранные предметы, квестовых NPC до начала их квеста. Приказы таким NPC не действуют. Если они всё же нужны, передайте `include_disabled=True` и смотрите `ref.is_disabled`.

**Куда ведёт дверь.** `spf.get_ref_details(door_id).leads_to_form_id` — дверь по ту сторону загрузки, 0 у обычных дверей.

**Где объект стоял изначально.** `get_ref_details` возвращает и позицию, заданную в плагине (ESP/ESM):

```python
d = spf.get_ref_details(ref_id)
if d and d.has_start_position:          # False для объектов, созданных во время игры
    d.start_pos, d.start_angle          # Vec3; углы в радианах
```

Удобно, чтобы вернуть сдвинутый предмет на место. У предметов, выброшенных игроком или созданных скриптом (FormID `0xFF…`), исходной позиции нет — такие не трогайте.

### Камера и снаряды

```python
cam = spf.get_camera()                  # CameraSnapshot | None
if cam:
    cam.pos, cam.forward, cam.first_person   # forward — единичный вектор взгляда

for pr in spf.get_projectiles(shooter_id=spf.PLAYER_FORM_ID):   # 0 — снаряды всех стрелков
    pr.kind          # missile, arrow, grenade, beam, flame, cone, barrier
    pr.pos, pr.velocity, pr.living_time, pr.distance_moved
    if pr.has_impact:
        pr.impact_pos, pr.impact_ref_id     # impact_ref_id == 0 — попадание в землю
```

`get_camera` нужен, чтобы бросать лучи туда, куда смотрит игрок: в виде от третьего лица направление персонажа и камеры различаются. Снаряды — это опрос, а не событие: чтобы проследить выстрел, вызывайте `get_projectiles` из таймера или `async`-цикла каждые 0,05–0,1 с, пока у снаряда не появится `has_impact`.

### Наблюдение: анимации, части тела, звуки, пути, снимки экрана

```python
for clip in spf.get_active_clips(npc_id) or []:      # None — актор не загружен
    clip.animation, clip.time, clip.duration, clip.looping, clip.finished

parts = spf.get_node_positions(npc_id)               # {"head": Vec3, "right_hand": Vec3, ...}
spf.get_node_positions(ref_id, ["head", "WEAPON"])   # ключи BODY_NODES или любое имя узла

for s in spf.get_recent_sounds(seconds=5, radius=1500) or []:
    s.name, s.category, s.pos, s.distance, s.is_playing, s.age

path = spf.find_path(npc_id, spf.PLAYER_FORM_ID)     # объекты или точки
if path and not path.reachable:
    path.note, path.points[-1]                       # почему и докуда можно дойти

file = await spf.take_screenshot("before")           # Path | None, в async-функции
film = await spf.take_film("dance", 3, 9, ahead=True)  # 9 моментов следующих 3 секунд на одной картинке
```

- `True` от `play_animation` значит «принято», а не «сыграно»: NPC, который только что остановился, может сразу бросить анимацию. Если это важно, проверьте `get_active_clips` через 0,3–0,5 с и запустите её ещё раз.
- Не заставляйте сидящего NPC брать предмет через `activate_ref(предмет, npc)`: игра проиграет подбор стоя и выбросит его с барного табурета, он зависнет в воздухе. Спрячьте предмет через `set_disabled` и выдайте через `add_item`.
- Одновременно играют несколько анимаций, игра их смешивает. Чтобы узнать, идёт ли танец, ищите имя его файла в `clip.animation`; у зацикленных `finished` не наступает.
- `get_recent_sounds` начинает слушать с первого вызова, поэтому первый ответ почти пустой. Через минуту после последнего вызова слежение выключается. Музыки в списке нет; `name` часто пустое, потому что игра не хранит editor ID, остаётся `descriptor_id`.
- `spf.cast_ray(начало, конец, "sight")`: что прямая встретит первым: `ref_id`, `pos`, `distance`, `normal`; ложно, если путь свободен. Вид луча: `"sight"` (взгляд), `"item"` (ещё и люди и мелкие вещи), `"body"` (идущий человек), `"projectile"`. Много лучей сразу — `cast_rays`, они укладываются в один кадр.
- `spf.survey(место, 160, yaw=0)`: план места сверху без картинки. `print(план.text())` показывает: `.` ровно, число — высота, `##` стена, `::` внутри или за ней, `vv` обрыв, `@` середина; ниже список предметов с высотой и направлением. С `yaw` маркера или NPC верх плана — то, куда они смотрят. Нависающее выше `up` (110) не видно, поэтому под низким потолком уменьшите `up`.
- `spf.take_scene(место, 1500)` запоминает, что вокруг, а `scene.changes()` словами говорит, что изменилось: `new`, `gone` (удалено, выключено или унесено), `moved`, `turned`, `state` (умер, здоровье, бой, оружие, поза, замок). Игра называет не больше 256 предметов каждой группы (люди, вещи, предметы обстановки, стены, свет): если их больше, `scene.reach` этой группы меньше запрошенного. То, что ближе 60 единиц к краю, новым или пропавшим не считается. Содержимое сундуков и сумок не сравнивается.
- `spf.post_sentry(2500)` следит за людьми вокруг игрока и замечает поломки: `falls` (падает), `no floor` (нет пола), `walks on the spot` (идёт на месте), `frozen` (застыл) и `standstill` (игра встала). `read()` отдаёт тревоги с прошлого раза, `stop()` заканчивает. Тревога — повод посмотреть, а не доказательство.
  ```python
  before = spf.take_scene(0x14, 1200)
  sentry = spf.post_sentry()
  ...
  print(before.changes())      # gone: Barrel 0x1A2B at (..), disabled / new: 6 x Plank ...
  print(*sentry.read(), sep="\n")
  sentry.stop()
  ```
- `spf.body_fits(место, yaw, "sit")`: поместится ли человек. Пустой список — да, иначе причины: `str(причина)` даёт «chest: blocked by Стол 0x1A2B (12)». Позы: `"stand"`, `"lean_back"` (стена за спиной), `"lean_on"` (перила спереди) — точка на полу; `"sit"` — середина поверхности сиденья. Если там уже кто-то есть, передайте его в `ignore=[npc]`. `None` — игра не ответила, это не «помещается»: проверяйте `== []`.
- `spf.find_overlaps(вещь)`: во что вещь входит и насколько глубоко. Считается по настоящим формам столкновений, поэтому тонкое не проскочит, как между лучами. `for o in spf.find_overlaps(чашка) or []: print(o)` даёт «0x1A2B: 9 deep in Стол 0x3C4D (45%)». Не видны земля под открытым небом, вода, люди, всё без столкновений (ткань, листва) и вещь целиком внутри пустой другой. Расстояние указано по формам столкновений: видимая модель может быть чуть больше или меньше.
- `spf.overlaps_near(место, 300)`: только подозрительное вокруг: вещь утоплена больше чем на треть или стоит дважды в одном месте. Стены и полы между собой не считаются, они пересекаются везде. По умолчанию считается от 7 единиц: формы скруглены, и бутылка просто на столе бывает «утоплена» на 5–6.
- `spf.body_overlaps(место, yaw, "sit")`: что окажется внутри тела человека и на сколько; позы и точки те же, что у `body_fits`. Опору под ногами проверяет только `body_fits`, поэтому для места берите обе. `None` — нет ответа, `[]` — ничего не мешает.
- `spf.show_overlaps(найденное, 15)`: показать на экране: вещи жёлтым и синим, место пересечения красной рамкой с глубиной. `spf.highlight(вещи, "green", 10)` красит что угодно, `spf.highlight_off()` гасит всё, включая чужое. Само гаснет не позже чем через 10 минут, при загрузке — сразу.
- `find_path` проверяет навмеш загруженной местности. Это приблизительный ответ на вопрос «дойдёт ли NPC»: запертых дверей и сдвинутых предметов он не видит, а сам NPC может пойти иначе. Поиск не бесплатный, каждый кадр его не вызывайте.
- `get_navmesh(center, radius)` возвращает проходимые треугольники, если нужна своя карта.
- **Предметы игры и модов с размерами** (`spf.catalog`):
  ```python
  for thing in spf.find_objects("barrel, cask", kind="static", near=0x14, limit=5):
      print(thing)                                   # 0x10C0E3 Barrel02Static [Skyrim.esm], static, 58x59x83 cm
  spf.find_objects(like=0x319E3, max_size=40)        # похожие вещи не длиннее 40 единиц
  mug = spf.get_object(0x319E3)
  mug.size, mug.low, mug.high, mug.falls             # единицы игры; углы отсчитаны от начала координат модели
  ```
  - Слова ищутся в названиях, editor id и путях моделей. У большинства вещей без названия editor id английский, поэтому давайте и английские слова, через запятую. Около 100 частых русских слов (свеча, ковёр, стол) переводятся сами. Часть слова считается, только если целых слов не нашлось.
  - `front`: куда смотрит перед вещи, в радианах от её собственного севера; `None`, если определить нельзя. Повернуть её лицом куда-то: `yaw = направление - thing.front`. У мебели это берётся из мест в модели, `seats` перечисляет, где сидят; стулья игры смотрят вперёд (0), шкафы и сундуки назад (pi).
  - Editor id большинства видов известны только с модом po3's Tweaks; без него поиск идёт по названиям и моделям.
  - `falls`: у вещи есть вес, её можно толкнуть. Для обстановки берите то, что не падает.
  - Первый вызов читает всю игру (около половины секунды), размер измеряется по модели один раз. Не вызывайте каждый кадр.
  - `low.z` редко равен 0: вещь, поставленная началом координат на пол, утонет или повиснет. Поднимайте её на `-low.z`.
- **То, чего не видно на снимке**, для поиска ошибок модов. Всё это только читает, `print` даёт короткий текст, а для скриптов есть поля:
  ```python
  print(spf.get_origin(0x1A2B))                      # Сундук 0x1A2B [Skyrim.esm] / from Skyrim.esm, Towns.esp wins
  print(spf.get_links(0x1A2B))                       # there only while it is disabled: Marker 0x..
  print(spf.describe_navmesh(0x14, 1000))            # треугольники, двери, укрытия, вода, уступы
  print(spf.describe_way(npc_id, 0x14))              # или где обрывается путь и что там стоит
  print(*spf.find_watchers(0x14) or [], sep="\n")    # кто замечает игрока и что его закрывает
  for lamp in (spf.get_lights(0x14, 1500) or [])[:5]:
      print(lamp, lamp.pos)
  sounds = spf.get_recent_sounds(8) or []
  files = await spf.find_sound_files(sounds)         # ["sound\\fx\\...wav", ""]
  ```
  - `get_origin`: `plugins` в порядке загрузки, первый ставит предмет, последний побеждает; `base`, `base_plugins` и `swapped_from`, если Base Object Swapper подставил другую основу. `is_moved_by_swapper` истинно и тогда, когда предмет сдвинули уже в игре. У многих расставленных объектов игра помнит только первый плагин и победителя, промежуточных может не быть. Плагины, которые меняют только ячейку или список с этим предметом, не названы.
  - `get_links`: не больше 64 связей каждого вида. У объектов из незагруженных мест ячейка может быть неизвестна.
  - `describe_navmesh`: `unlinked_edges` на краю загруженной местности обычны, а в её середине это ошибка. `describe_way` так же приблизителен, как `find_path`.
  - `get_view(npc, цель)`: `notices` — решение самой игры (зрение или слух), `is_in_cone` и `has_line_of_sight` только о зрении. Игра думает об этом время от времени: спрашивайте 1–2 секунды, прежде чем верить ответу «нет».
  - `get_lights` даёт расставленный свет. Заклинания, факелы в руках, солнце и свет Light Placer не имеют объекта, их там нет. `get_sound_sources` говорит, что может звучать, а не что звучит.
  - `find_sound_files` при первом вызове читает имена всех звуков, это несколько секунд.
- Снимки лежат в `SPF_Screenshots` рядом с логами SKSE, сами не удаляются. Повторное имя заменяет снимок. На снимке то, что показывает игра, вместе с её меню. Чтобы попали и окна других модов, добавьте `window=True`: снимается окно, как на рабочем столе (не в монопольном полноэкранном режиме).
- `take_film(name, seconds, frames)`: несколько моментов на одной картинке, на каждом его время в секундах. Без `ahead` это уже случившееся, до 6 секунд назад и только если запись включена через `keep_film(60)`. С `ahead=True` снимаются следующие секунды (до 30), включать ничего не надо. `zoom=2` увеличивает середину экрана; удерживайте на актёре взгляд через `player.focus`, чтобы рассмотреть анимацию. Кадры уменьшает видеокарта; пока записи нет, она ничего не стоит.

### Инвентарь, перки, заклинания, фракции

```python
for item in spf.get_inventory(spf.PLAYER_FORM_ID) or []:
    print(item.name, item.count, item.worn, item.value, item.is_quest, item.is_favorite)
spf.has_perk(0x14, perk_id)
spf.has_spell(0x14, spell_id)
spf.has_keyword(actor_id, "ActorTypeNPC")      # ключевое слово у актёра (EditorID)
spf.get_faction_rank(actor_id, faction_id)
```

### Квесты и глобальные переменные

```python
q = spf.get_quest(quest_id)          # стадия, состояние, цели, алиасы
spf.is_quest_stage_done(quest_id, 20)
spf.get_global_value(global_id)
```

Полный список функций — в [API_REFERENCE.md](API_REFERENCE.md) (разделы `spf.api`, `spf.actor_ai` и `spf.npc_control`).

---

## 10. Изменение мира и персонажей

```python
# предметы
spf.add_item(spf.PLAYER_FORM_ID, 0xF, 100)                  # 100 золота
spf.remove_item(spf.PLAYER_FORM_ID, item_id, 1, silent=True)
spf.equip_item(spf.PLAYER_FORM_ID, item_id)
spf.move_item(npc_id, chest_id, item_id, 1)                 # из рук в руки, в сундук, с тела
ref = spf.drop_item(item_id)                                # игрок бросил на землю; FormID лежащей вещи
spf.activate_ref(ref, npc_id)                               # NPC поднял вещь или собрал растение

# характеристики
spf.restore_actor_value(0x14, "Health", 50)
spf.damage_actor_value(npc_id, "Stamina", 30)
spf.mod_actor_value(0x14, "CarryWeight", 100)

# магия
spf.cast_spell(caster_id, spell_id, target_id)
spf.add_spell(0x14, spell_id)

# перемещение и объекты
spf.move_to(npc_id, spf.PLAYER_FORM_ID, offset_x=100)
spf.place_at_me(base_form_id, anchor_id=spf.PLAYER_FORM_ID)
spf.set_scale(ref_id, 1.5)
spf.set_disabled(ref_id, True)

# AI
spf.start_combat(npc_id, target_id)
spf.stop_combat(npc_id)
spf.set_look_at(npc_id, spf.PLAYER_FORM_ID)
spf.play_idle(npc_id, idle_id)
spf.evaluate_package(npc_id)
spf.travel_to_ref(npc_id, target_ref_id, radius=96, speed=spf.TRAVEL_WALK)   # отправить NPC к объекту
spf.clear_travel_package(npc_id)                                             # вернуть его к распорядку

# мир
spf.set_game_hour(22.0)
spf.force_weather(weather_id)
spf.show_notification("Текст в углу экрана")
spf.print_console("Строка в консоль игры")
```

**Вещь с закалкой, зачарованием или своим именем** передавайте только через `move_item`: `remove_item` и `add_item` дадут взамен обычную. Она возвращает, сколько ушло. Сначала идут особые экземпляры, надетое снимается и идёт последним, квестовое не отдаётся. Прежнюю одежду NPC сам снова не наденет: запомните её и верните через `equip_item`.

Повторим главное: изменения ставятся в очередь и выполняются в ближайшем кадре игрового потока.

**Квесты:** `start_quest`, `stop_quest`, `set_quest_stage`, `set_quest_objective_displayed/completed/failed`, `force_ref_into_alias`.

**Отправить NPC к объекту.** `travel_to_ref` создаёт временный пакет Travel. В отличие от `PathToReference` из Papyrus, он перебивает собственный распорядок NPC (сон, еда, бродить по округе) и поднимает его со стула или из другой мебели. Скорости: `TRAVEL_WALK`, `TRAVEL_JOG`, `TRAVEL_RUN`, `TRAVEL_FAST_WALK`. О прибытии событие не приходит: опрашивайте `spf.get_distance(npc_id, target_ref_id)`. Задавайте таймаут в зависимости от расстояния (около 8 с плюс время на дорогу), а не фиксированный. Если NPC вообще не сдвинулся, его держит свой AI-пакет; после пары неудач откажитесь от него. Когда задание выполнено или отменено, обязательно вызовите `clear_travel_package`.

**Как ведут себя функции изменения.** Они повторяют одноимённые команды Papyrus, со всеми побочными эффектами:

- `mod_actor_value` меняет постоянный модификатор, как `Actor.ModActorValue`. Для временного урона и лечения есть `damage_actor_value` / `restore_actor_value`.
- `add_item` / `remove_item` при `silent=False` показывают игроку уведомление «Добавлено…». Списки предметов (FormList) раскрываются, левелед-списки разыгрываются под уровень игрока. Удаляется не больше, чем есть.
- `delete_reference` для NPC срабатывает не сразу: сначала загрузится модель, затем NPC исчезнет, и через полсекунды его не станет. Больше делать ничего не нужно.
- `place_at_me` с левелед-списком NPC или предметов создаёт разыгранный объект.
- `kill_actor` убивает «по-настоящему»: тело падает, срабатывает событие смерти. `resurrect_actor` не трогает живых и NPC, которые по замыслу лежат мёртвыми.
- `add_perk` / `remove_perk` работают и для NPC, но меняют **базовую** запись: перк получат все копии этого NPC. В сохранение он не попадает: после каждой загрузки добавляйте его заново.
- `set_essential` и `set_protected` взаимоисключающие: включение одного снимает другое. Для объекта NPC (не базовой записи) защита держится до загрузки сохранения или выхода из игры, в том числе у созданных скриптом NPC. От смертельного удара у NPC остаётся десятая часть здоровья.
- `cast_spell`: `effectiveness` меняет длительность, `magnitude_override` — силу. На снаряды (Огненная стрела и подобные) оба не действуют.
- `knock_paralyze` роняет только того, у кого характеристика `Paralysis` больше 0: `override_actor_values(npc, {"Paralysis": 1})`, затем `knock_paralyze(npc)`; встанет после `release_npc(npc, "values")`. Просто сбить с ног — `knock_explosion`.
- **Что возвращается само, когда ваш модуль выгружают:** `set_dont_move`, `enable_ai(False)`, `set_god_mode`, `set_player_ai_driven`, `set_game_speed`, `set_game_setting`, `set_can_detect`, `set_can_be_detected`, зажатые клавиши, удержание взгляда и всё из `spf.npc_control`. Бессмертие, управление ИИ и скорость игры кончаются и при загрузке сохранения. Но `set_dont_move` и `enable_ai` игра записывает в сохранение: если игрок сохранится и удалит скрипт, NPC так и останется. Чтобы удержать NPC на месте, берите `hold_position`: его ядро отменяет и там.
- `set_angle` принимает углы в радианах.
- `set_alpha`, `set_dont_move`, `set_player_teammate`, `set_ref_collision`, `set_lock` делают всё то же, что одноимённые команды Papyrus: прозрачность не сбрасывается движком, учитывается счётчик напарников, коллизия отключается и у загруженной модели, дверь при запирании закрывается.
- Изменения, привязанные к игровой сессии, в главном меню и во время загрузки отклоняются.

**Преступления и отношения:** `set_crime_gold`, `mod_crime_gold`, `set_relationship_rank`, `set_faction_enemy` и др. — в разделе `spf.actor_ai` справочника.

Чтобы пришла стража, преступление должно быть *замечено*. Штраф, заданный через `set_crime_gold`, стражник рядом может не заметить. Тревогу поднимают `steal_alarm` и `trespass_alarm`:

```python
law = spf.get_actor_extended(witness).crime_faction_form_id
spf.steal_alarm(witness, spf.PLAYER_FORM_ID, item, owner_id=owner, allow_warning=False)
for moment in (0.1, 0.6):  # игра добавит свою цену, поэтому нужную сумму ставим после неё
    spf.after(moment, lambda: spf.set_crime_gold(law, 40))
```

Кто увидел игрока, игра решает сама. Владелец — фракция или NPC; с неверным владельцем никто не отзовётся. Если у игрока обнажено оружие, стражник сначала потребует его убрать. Детей отличает `get_actor_extended(npc).is_child`.

**Чужие вещи.** Игра помнит владельца каждой украденной вещи, откуда бы её ни взяли: со стола, из сундука, из кармана.

```python
for item in spf.get_stolen_items() or []:          # что у игрока чужого
    print(item.name, item.worn, hex(item.owner_form_id))
went = spf.give_back_stolen(owner_form_id, npc_id)  # всё этого владельца, надетое тоже
```

Владелец — NPC (базовая форма) или фракция. Такие же вещи, купленные честно, останутся. Квестовые не трогаются.

**Свидетели.** Кто рядом, чьи они и что видят.

```python
people = spf.onlookers(1500.0) or []               # взрослые, не спят, не дерутся, не в сцене
owners = [p for p in people if p.owns(owner_form_id)]      # NPC или участник фракции
seen_me = [p.name for p in people if p.sees_player]
missed = spf.who_sees_place(owners, (x, y, z))     # видят место, даже если там уже пусто
guards = spf.guards_near(owners[0].law) if owners else []  # стража этого владения
```

`onlookers` стоит одной пачки запросов на всех: спрашивайте раз в пару секунд, а не каждый кадр. `sees_player` — это один миг: человек моргнул и отвернулся, поэтому решайте по нескольким взглядам. `who_sees_place` смотрит из глаз лучом и учитывает, куда человек повёрнут.

### Люди, лавки, настройки, сохранения

```python
for r in spf.get_relations(npc_id) or []:        # семья, друзья, враги
    print(hex(r.base_form_id), r.kind, r.is_family, r.rank)
shop = spf.get_vendor(npc_id)                     # сундук с товаром и часы работы, None — не торгует
if shop and not shop.is_open(spf.get_world().game_hour): ...
if shop and spf.vendor_takes(shop.faction_form_id, item_id):  # берёт ли такой товар
    spf.move_item(npc_id, shop.chest_id, item_id)              # теперь вещь продаётся в лавке
shops = spf.list_vendors()                        # все лавки игры; chest_cell_id — где стоит сундук. Читайте один раз
allies = spf.get_combat_allies(npc_id)            # кто дерётся на его стороне
z = spf.get_ground_height(x, y)                   # высота земли, None — в помещении
old = spf.get_game_setting("fJumpHeightMin")      # настройка игры; set_game_setting меняет, пока модуль загружен
lang = spf.get_ini_setting("sLanguage:General")
spf.save_game("before_the_fight"); spf.load_game("before_the_fight")
spf.run_console("tcl")
```

### Лучшее из дополнений Papyrus

Мод из второго столбца становится обязательным: впишите его в `uses_mods` с `"required": true`.

| Функция (`await`) | Мод | Что делает |
|---|---|---|
| `set_can_detect(npc, False)` | powerofthree's Papyrus Extender | NPC никого не замечает, пока не вернёте `True` |
| `set_can_be_detected(actor, False)` | он же | актёра, в том числе игрока, не замечает никто |
| `launch_arrow`, `launch_spell` | он же | стрела или заклинание летит сразу, без лука и жеста |
| `conditions_met(form, кто, с кем)` | он же | выполняются ли условия заклинания, зелья, зачарования или эффекта. Для анимаций (idle) и реплик не подтверждено |
| `choose(список)` | UIExtensions | список с прокруткой; номер или `None`. Больше 128 строк делятся на страницы |
| `ask_text("начало")` | UIExtensions | игрок вводит строку |

Остальное вызывается напрямую: `spf.papyrus.script("PO3_SKSEFunctions")`. Что установлено, скажет `spf.papyrus.available_extensions()`. Лучшие функции каждого мода и поиск по всем собраны в [PAPYRUS_EXTENDERS.md](PAPYRUS_EXTENDERS.md). Вызов идёт через Papyrus и занимает несколько кадров: для разовых действий, не для каждого тика.

### Управление NPC с возвратом

Функции `spf.npc_control` меняют поведение NPC **на время**. Всё, что модуль поменял, принадлежит ему и возвращается само: при `release_npc`, выгрузке, перезагрузке, отключении или удалении модуля. ESP не нужен.

```python
# что NPC делает сейчас
st = spf.get_npc_ai_state(npc_id)      # NpcAiState | None
if st and st.in_combat:
    print(st.combat_target_id, st.combat_target_ids, st.controls)

# движение
spf.hold_position(npc_id)                                    # стоять на месте, ИИ не замирает
spf.follow_with_offset(npc_id, spf.PLAYER_FORM_ID, x=120, y=-150)   # держаться рядом с целью
spf.turn_to(npc_id, spf.PLAYER_FORM_ID)                      # повернуться лицом и стоять
spf.release_npc(npc_id, "movement")

# бой
spf.pin_combat_target(npc_id, enemy_id)                      # драться именно с этим врагом
spf.deny_combat_actions(npc_id, "melee", "shout")            # не бить вблизи и не кричать
spf.block_combat(npc_id, 30)                                 # выйти из боя и 30 с не вступать в новый

# характер
spf.override_actor_values(npc_id, {"Aggression": 0, "Confidence": 4, "SpeedMult": 130})
spf.force_sneak(npc_id)

spf.release_npc(npc_id)                                      # вернуть всё сразу
```

| Функция | Имя для `release_npc` | Что делает |
|---|---|---|
| `override_package(npc, package)` | `"package"` | Этот NPC выполняет указанный пакет раньше своего списка |
| `travel_to`, `use_furniture`, `follow_actor`, `wander`, `use_magic`, `use_weapon` | `"package"` | Приказы: идти, занять мебель, следовать, бродить, колдовать, бить (см. ниже) |
| `set_npc_packages`, `insert_npc_package`, `remove_npc_package` | `"packages"` | Правка списка пакетов базовой записи; индекс 0 — высший приоритет |
| `hold_position`, `turn_to`, `follow_with_offset` | `"movement"` | Стоять на месте, повернуться к цели или держаться на смещении от неё |
| `pin_combat_target(npc, target)` | `"target"` | Закрепить цель в бою; если боя с ней нет, начинает его |
| `block_combat(npc, seconds, stop_current=True)` | `"combat"` | Не давать начать бой указанное время |
| `deny_combat_actions(npc, ...)` | `"actions"` | Запретить `melee`, `ranged`, `spell`, `shout`, `block`, `potion`, `flight` |
| `force_sneak(npc)` | `"sneak"` | Красться, в бою и вне боя (сидящий начнёт, когда встанет) |
| `set_voice_type(npc, voice_type)` | `"voice"` | Сменить тип голоса базовой записи |
| `set_npc_home(npc, ref)` | `"home"` | Перенести «домашнюю» точку пакетов к месту объекта |
| `override_actor_values(npc, {...})` | `"values"` | Временно задать характеристики |

Список пакетов читает `get_npc_packages(npc_id)`.

**Приказы: идти, следовать, бродить.** SPF создаёт для NPC собственный пакет ИИ прямо в памяти, ESP не нужен. Движется NPC обычным ИИ игры.

```python
spf.travel_to(npc_id, chest_id, radius=96, speed=spf.TRAVEL_JOG)   # к объекту
spf.travel_to(npc_id, cell_id)                                     # войти в локацию
spf.travel_to(npc_id, (x, y, z), stay=True)                        # в точку и остаться там

spf.use_furniture(npc_id, chair_id)                                # сесть на этот стул, лечь, встать к станку
spf.follow_actor(npc_id, spf.PLAYER_FORM_ID, 128, 256)             # следовать, как напарник
spf.wander(npc_id, radius=600)                                     # бродить там, где стоит
spf.wander(npc_id, inn_marker_id, 1024)                            # или вокруг объекта, локации, точки
spf.use_magic(npc_id, spell_id, target_id)                         # колдовать руками, пока не снят

spf.release_npc(npc_id, "package")                                 # вернуть к обычным делам
```

Поход всегда заканчивается событием `npc_travel_end`, опрашивать расстояние не нужно:

```python
@spf.async_task()
async def deliver(npc_id: int, chest_id: int) -> None:
    if not spf.travel_to(npc_id, chest_id, timeout=120):
        return
    ev = await spf.wait_for_event(
        "npc_travel_end", predicate=lambda e: e.payload["actor_id"] == npc_id, timeout=130
    )
    if ev and ev.payload["arrived"]:
        spf.show_notification("Дошёл")
    elif ev:
        spf.log_info(f"не дошёл: {ev.payload['result']}")
```

| `result` | Что случилось |
|---|---|
| `arrived` | дошёл |
| `combat` | вступил в бой (отключается `stop_on_combat=False`) |
| `stuck` | 20 секунд не двигается с места |
| `blocked` | сама игра говорит, что NPC не пройти: 3 секунды у закрытых ворот или стены, 8 секунд, если дорогу загородил персонаж. `blocker_id` — кто загородил, 0 = никто |
| `overruled` | 8 секунд работало что-то сильнее приказа: пакет игры или другого мода. Какой — в `package`: `form_id`, `plugin`, `activity`, `busy` |
| `timeout` | вышло время `timeout` |
| `lost` | цель удалена или выгружена |
| `dead` | NPC погиб или отключён |
| `cancelled` | управление снято или NPC получил другой приказ |
| `player` | игрок забрал управление клавишей движения (только для игрока) |
| `refused` | приказ не принят: NPC или цель не подошли, точка вне загруженной местности |

- После прибытия NPC возвращается к своим делам. С `stay=True` он ждёт на месте до `release_npc`.
- `use_furniture(npc, мебель)` ведёт NPC к стулу, кровати или станку и оставляет там до `release_npc`. Тоже заканчивается `npc_travel_end`: `arrived` — NPC уже сел, лёг или работает; `refused` — объект не мебель. Если место занято, NPC не сядет: придёт `stuck` или `timeout`.
- `use_magic(npc, заклинание, цель=0, seconds=0)` — NPC поворачивается к цели и колдует с жестом, снова и снова до `release_npc`. Без цели — на себя. `seconds` — сколько держать непрерывное заклинание. Каждое заклинание даёт событие `spell_cast` (`caster_id`, `spell_id`). Один раз и с ожиданием — `await a.cast(...)` в сцене `borrow_npcs`. `cast_spell` действует иначе: мгновенно и без жеста.
  Вместо заклинания можно дать крик (FormID записи Shout).
- `use_weapon(npc, цель, ranged=False, damage=False, pause=1.0)` — NPC бьёт или стреляет по цели до `release_npc`, не начиная боя. Берёт подходящее оружие из своего инвентаря, для лука нужны стрелы. Цель — любой объект: манекен, мишень, другой NPC. Без `damage=True` никто не пострадает. За движущейся целью с клинком идёт следом, поэтому может долго не ударить; из лука стреляет, только если видит цель. Моменты ударов видны в событии `actor_action` (`weapon_swing`, `bow_release`).
- У NPC один приказ: `travel_to`, `use_furniture`, `follow_actor`, `wander`, `use_magic`, `use_weapon` и `override_package` заменяют друг друга. Все, кроме `override_package`, ещё и снимают прежние `hold_position`, `turn_to` и `follow_with_offset`, даже если их дал другой модуль: «иди» важнее, чем «стой».
- Точка `(x, y, z)` должна лежать в загруженной местности рядом с NPC. В далёкое место отправляйте к объекту или в локацию (FormID ячейки).
- **Приказы действуют и на игрока** (`spf.PLAYER_FORM_ID`): пока приказ в силе, персонажа ведёт ИИ. Он ходит, садится, колдует, как NPC. Управление возвращается при `release_npc`, в конце похода, при выгрузке модуля и загрузке сохранения. Клавиша движения забирает его сразу, результат похода тогда `player`. Игрока можно занять и через `borrow_npcs`. Меню и диалоги ИИ не ведёт, а окно с сообщением ставит игру на паузу.
- `travel_to_ref` остался для старых скриптов. В новых берите `travel_to`: он сообщает о прибытии и снимается вместе с модулем.

**Пример: телохранитель на горячей клавише.**

```python
import spf

guard_id = 0


@spf.on_hotkey("G")
def toggle(_ev):
    global guard_id
    if guard_id:
        spf.release_npc(guard_id)
        guard_id = 0
        return
    ref = spf.get_crosshair_ref()
    if ref is None or spf.get_npc_ai_state(ref.form_id) is None:
        return
    guard_id = ref.form_id
    spf.follow_with_offset(guard_id, spf.PLAYER_FORM_ID, x=100, y=-120)
    spf.override_actor_values(guard_id, {"Confidence": 4, "SpeedMult": 120})


@spf.on("game_loaded")
def forget(_ev):
    global guard_id
    guard_id = 0        # после загрузки управление уже снято
```

**Что важно знать:**

- **Загрузка сейва снимает всё управление.** Значения, которые попали в сейв, SPF возвращает к исходным сразу после загрузки (для NPC из ещё не загруженных мест — когда они появятся). Если управление нужно и дальше, поставьте его заново в `game_loaded`.
- **Перед удалением самого SPF** снимите управление и сохранитесь: без фреймворка изменённые характеристики в сейве вернуть некому.
- `"packages"` и `"voice"` меняют **базовую** запись: изменение получат все копии этого NPC. Для одного персонажа берите `override_package`.
- `override_package` стоит выше обычного распорядка, но бой, диалог и сцены квестов по-прежнему важнее. Условия и расписание самого пакета при этом не проверяются.
- `hold_position` и `follow_with_offset` требуют загруженного NPC. Смещение задаётся в единицах игры, как в `KeepOffsetFromActor` из Papyrus. `follow_with_offset` ведёт NPC по прямой и не обходит препятствия: сначала подведите его поближе (`travel_to`), в помещениях берите `follow_actor`. Они и `turn_to` взаимно заменяют друг друга. Если NPC выгрузился вместе с локацией и вернулся, вызовите функцию ещё раз.
- `turn_to(npc, цель_или_точка)` плавно поворачивает NPC и оставляет стоять. Конец поворота — событие `npc_turn_end`: `actor_id`, `result` (`done`, `timeout`, `lost`, `cancelled`, `refused`), `degrees_left`. Сидящий повернуться не может (`refused`).
- Пока NPC участвует в сцене (песня барда, сцена квеста), приказы и пакеты он не выполняет. Проверьте `spf.get_npc_ai_state(npc_id).scene_id`: 0 — сцены нет.
- `clear_furniture(npc)` поднимает сидящего NPC. Перед приказами она не нужна: `travel_to`, `follow_actor` и `wander` поднимают его сами. Без приказа NPC вскоре сядет снова: так велит его распорядок. Чтобы он остался стоять, дайте `travel_to(npc, его_точка, stay=True)`.
- Цель закрепляется, пока она жива, загружена и известна группе NPC. Если он её потерял, выбирает движок.
- Запрет всех атак не прекращает бой: NPC продолжит двигаться и уклоняться. Чтобы бой закончился, нужен `block_combat`.
- `block_combat` не мешает другим нападать на этого NPC.
- Не держите через `override_actor_values` текущие `Health`, `Magicka`, `Stamina`: при возврате NPC может погибнуть.
- `release_npc` снимает только то, что поставил ваш модуль: приказ другого модуля останется. Снять всё — `release_npc(npc, force=True)`.
- Прежде чем брать NPC, проверьте `spf.get_npc_ai_state(npc_id).controls`: если список не пуст, им уже управляет какой-то модуль.
- **Занят ли NPC делом?** `state.activity` говорит, чем занят его пакет (`"sandbox"`, `"sit"`, `"eat"`, `"sleep"`, `"guard"`, `"follow"`, `"travel"`, `"escort"`, `"dialogue"`...), а `state.busy` равно `True`, когда это больше, чем обычная жизнь: куда-то идёт, ведёт кого-то, начинает разговор, убегает. Занятого NPC не трогай, иначе можно сломать квест. `borrow_npcs(npc_id, idle_only=True)` отказывает с причиной `"busy"`. Пакет, которого SPF не понимает, считается делом.
- Если одним и тем же управляют два модуля, действует последний вызов. Исходное состояние запоминается один раз и не теряется.
- На игрока эти функции не действуют.
- Поддерживаются 1.5.97, 1.6.1170 и 1.6.1179. На других версиях движение, цель, блок боя и запрет действий выключены, и функция вернёт `False`. Что доступно, скажет `spf.npc_control_support()`.
- Как и у всех изменений, `True` значит «принято в очередь». Если NPC или пакет не подошли, причина будет в логе. Неизвестное имя действия или управления — `ValueError`.

### Сцены: занять NPC, сыграть и вернуть

`spf.borrow_npcs` берёт на себя то, что иначе пишет каждый скрипт: договориться с другими модулями, следить, что NPC ещё свободен, и всё вернуть.

```python
async def toast(first: int, second: int) -> None:
    try:
        async with spf.borrow_npcs(first, second) as (a, b):
            await a.go_to(b.form_id, radius=95)
            await spf.together(a.face(b.form_id), b.face(a.form_id))
            a.look_at(b)
            b.look_at(a)
            a.mood("happy")
            seconds = await a.say([0x000D11FF, 0x000142B5])   # 0 = реплики не нашлось
            await b.perform("IdleApplaud2", longest=4.0)
    except spf.NpcUnavailable as exc:                         # и NpcInterrupted
        spf.log_info(str(exc))
```

- Занимаются либо все NPC, либо никто. `NpcUnavailable.reason` говорит почему: `borrowed by <модуль>`, `under orders`, `combat`, `scene`, `dialogue`, `asleep`, `dead`, `gone`.
- Каждый `await` методов `BorrowedNpc` проверяет всех участников. Начался бой, разговор с игроком или сцена квеста — приходит `NpcInterrupted`, и блок закрывается. Ждите через `a.wait(сек)`, а не `spf.sleep`: `sleep` прерываний не замечает.
- При выходе из блока, при ошибке, отмене задачи и выгрузке модуля взгляд, мимика, анимация и приказы возвращаются сами. Свой код уборки не нужен.
- `under orders` значит, что NPC уже идёт или стоит по приказу. Остальное управление (`block_combat`, `override_actor_values`…) занять NPC не мешает.
- `priority` выше, чем у текущего хозяина, отбирает NPC: у прежнего сцена кончается с причиной `taken`. `spf.borrow_npcs.holder(npc)` — кто занял. События: `npc_borrowed`, `npc_returned`.
- `look_at` поворачивает только голову, примерно на 50–80° от направления тела. Стоящего сначала поверните через `face`; сидящего `face` не трогает.
- `perform` возвращает `True`, только если анимация действительно сыграла: сравниваются файлы до и после.
- `cast(заклинание, цель=себя, seconds=0)` колдует один раз с жестом и возвращает `True`, если заклинание сорвалось с рук. После этого NPC остаётся на месте.
- `say` перебирает темы, пока NPC не заговорит, и ждёт конца фразы. Реплику выбирает игра по своим условиям и голосу; у NPC с голосом из мода общих реплик может не быть. Если к реплике темы приложен скрипт квеста, он выполнится, поэтому берите общие темы.
- Вместе играют через `await spf.together(a.say(...), b.perform(...))`: результаты по порядку, ошибка одного отменяет остальных.
- `spf.is_speaking(npc)` — говорит ли NPC сейчас; `spf.get_gaze(npc)` — куда повёрнуто лицо (вектор длины 1).
- `has_line_of_sight(a, b)` учитывает, куда смотрит `a`: для пары рядом проверяйте оба направления.

### Играть за игрока: `spf.player`

Модуль ведёт персонажа игрока как человек: нажимает его клавиши, поворачивает взгляд, говорит, торгует, отвечает на окна. Годится для автопутешествий, постановок и проверки модов без рук. Функции, которым нужно время, вызывайте с `await`.

```python
import spf
from spf import player

HULDA = 0x13BA3

async def evening() -> None:
    came = await player.go(HULDA)            # дойти, через дверь тоже
    if not came:
        spf.log_warn(f"не дошёл: {came.reason}")
        return
    talk = await player.talk_to(HULDA)
    if talk is None:
        return
    async with talk:                         # разговор закроется сам
        spf.log_info(str([t.text for t in talk.topics]))
        await talk.say("комнат", skip=True)  # часть текста реплики или её номер
```

**Ходить и смотреть**

- `await go(цель, reach=120, sprint=True, timeout=90)`: дойти до объекта или точки. Персонажа ведёт ИИ игры, как NPC: ровно и по дорогам. Если тот упёрся, путь продолжают клавиши движения; `keys=True` ведёт клавишами сразу, и только так `sprint` включает настоящий спринт. За движущейся целью идёт следом, препятствия обходит. В другое место идёт через столько дверей, сколько нужно; запертыми не пользуется. Длинный путь снаружи прокладывает по частям, по мере загрузки мира. Возвращает `Walk`: он истинный, если персонаж дошёл, иначе `reason` говорит, что помешало: `timeout`, `stuck`, `no way`, `no door`, `gone`, `seated`, `menu`.
- `await go_through(дверь)`: пройти в дверь и дождаться загрузки. `await use(объект)`: подойти и активировать.
- `await look_at(цель)`: перевести взгляд на лицо, предмет или точку. `look(yaw, pitch)`: то же в радианах, сразу; `glide=0.2` поворачивает плавно, примерно за втрое большее число секунд. `set_first_person(True)`: вид от первого лица.

- `keep_looking(цель)`: держать взгляд на цели, пока она и персонаж движутся; `stop_looking()` отпускает. `with player.focus(цель):` то же на время блока. `look`, `look_at` и `go` поворачивают взгляд и в это время, через полсекунды он возвращается к цели. `attack` и `shoot` держат цель сами.
- `ahead(1000)`: на что смотрит середина экрана: `ref_id`, `distance`, `pos`; ложно, если впереди пусто.
- `marks()`: что видно на экране и где: `number`, `name`, `form_id`, `x` и `y` от 0 до 1 от левого верхнего угла. Скрытое за стеной не входит, `hidden=True` добавляет и его. Вместе с `spf.take_screenshot()` говорит, что на снимке.
- `blocked(цель)`: что не даст пройти к цели прямо: проверяет ширину и рост человека, а не линию. `None` — путь свободен. Ямы не видит, для них есть `spf.find_path`.
- `await appear(цель)`: телепорт на свободное место рядом с целью, с ожиданием загрузки. Простой `move_to` к двери ставит персонажа внутрь двери. `free_spots(цель, 3)`: места, где есть куда встать: нет стен и людей, и туда можно дойти. Годится и для расстановки NPC.
- `await until(условие, 5)`: ждать, пока функция не вернёт истину. Например, `await player.until(lambda: "Crafting Menu" in player.get_ui().menus)`. Надёжнее паузы наугад.
- `look_around(1500)`: что вокруг — люди, двери, сундуки, сиденья, растения, вещи. У каждой записи есть `name`, `form_id`, `kind`, `distance`, `side` (`ahead`, `left`, `behind right`…), `in_sight` и `note` (`locked`, `sitting`, `fighting`, `dead`). `print(...)` выводит читаемый список, `.of("door")` оставляет один вид. `in_sight` проверяется только для того, что впереди.

- `go(…, shake_off=True)`: враги по дороге бросают погоню. В бою ИИ ведёт персонажа шагом, в шесть раз медленнее. Далёкая дорога идёт одним приказом: `await go(дверь_в_другом_городе, timeout=600, shake_off=True)`.
- Вместо FormID можно написать имя: `await go("Хульда")`, `await talk_to("Хульда")`, `await loot("Бочка")`. `find("Хульда")` возвращает FormID ближайшего объекта с таким именем или его частью, `0` — если рядом никого.
- `about_me()`: где персонаж, который час, здоровье, золото, что в руках и состояние (`fighting`, `sneaking`, `overloaded`, `trespassing`…). `print(about_me())` выводит одной строкой.
- `listen()`: что слышно вокруг: `kind` (`"voice"`, `"steps"` или вид звука в игре), `source` и `source_id` (кто там стоит, это догадка), `side`, `distance`, `ago`, `text` для звучащей реплики. Свои звуки игрока не входят. Первый вызов только начинает слушать.
- `touching()`: на чём стоит игрок и во что упирается спереди, сзади и с боков; про низкое препятствие сказано, что его можно перепрыгнуть.
- `watch()`: запоминает, что происходит вокруг, пока скрипт занят другим: кто что сказал, кто подошёл, ударил, умер, завёл разговор, что взято или отдано, какая вещь рядом пропала или появилась, куда пришли. У того, что направлено на игрока (замахнулись, ударили, вступили в бой, заговорили), `urgent` истинно; `alarm(since)` отдаёт последнее такое, не трогая `read()`. `read()` отдаёт новое с прошлого раза, `stop()` или выход из `with` прекращает.

```python
with player.watch() as news:
    await player.go("Хульда")
    for thing in news.read():       # thing.kind, thing.text, thing.form_id
        spf.log_info(str(thing))    # 12s Садия is near
```

**Клавиши и бой**

- `await press("jump")`, `await press("attack", 0.7)`, `with holding("forward"):`. Имена в `player.KEYS`, подходит и имя управления из игры или код клавиши. Берётся клавиша, которую назначил игрок.
- `await fight(цель, timeout=60)`: драться, пока цель не умрёт; подходит к ней сам, `ranged=True` — из лука. Возвращает `True`, если цель мертва.
- `await attack(цель, times=3)`, `power=True` для силового удара; `await shoot(цель)` из лука; `await block(2.0)`; `await shout(1.2)`; `await sneak(True)`; `await jump()`.
- `await strike(предмет, times=1, power=False, weapon=0, teleport=False)` подходит к предмету и бьёт: находит сторону, где его ничто не заслоняет и есть место для тела, идёт туда, целится в поверхность, бьёт и останавливается, когда предмет сломан. Возвращает `Strike`: истина, если удар достал, `.broken`, `.hits`, `.reason` (`no place`, `no way`, `no blow seen`, `no weapon`, `gone`…). Для тестов `teleport=True` экономит дорогу. На время удара включается первое лицо. Это для предметов и тех, кто стоит на месте; для подвижного врага есть `fight`. Куст на пути клинка тоже срубит.
  ```python
  blow = await player.strike(0x60351, weapon=0x12EB7)
  if not blow:
      spf.log_info(blow.reason)
  ```
- `attack`, `shoot`, `block` и `shout` отвечают `True`, только если игра подтвердила замах, выстрел, поднятый блок или крик. `shoot` не стреляет, пока на линии к цели стоит кто-то другой: ждёт до 3 с и возвращает `False`. Меч же задевает всех, кто перед персонажем. Попадание `True` не означает: смотрите событие `actor_hit`.

**Окна**

- `get_ui()`: что открыто (`menus`), стоит ли игра (`is_paused`), текст окна сообщения (`message`) и его кнопки (`buttons`), с кем разговор, реплики (`topics`) и субтитры.
- `answer("Да")` или `answer(0)`: нажать кнопку окна сообщения. `await close_menus()`: закрыть всё, что мешает. Не закрывайте так разговор со стражей об аресте: игра сочтёт это сопротивлением. В окне сообщения при этом нажимается первая кнопка.
- `show_menu("InventoryMenu")`: открыть или закрыть меню. `call_menu`, `invoke_menu`, `get_menu_value`, `set_menu_value`: прямой доступ к меню. Пути внутри меню зависят от мода интерфейса.

**Вещи**

- `use_item(id)`: съесть, выпить, надеть. `drop(id, count)`: бросить на землю.
- `await loot(сундук)`, затем `await take("золото", 50)`: подойти, открыть, забрать. `open_container(ref)` открывает издалека.
- `await put(id, 2)`: положить своё в открытый сундук. Брать из чужого сундука — кража, как у обычного игрока.
- `open_barter(торговец)`, затем `await buy("стрел", 20)` и `await sell(id)`. С EleriumUI (версия с мостом для SPF) всё это работает и в его окне.
- `get_menu_items("BarterMenu")`: строки открытого списка с количеством и владельцем.

`set_game_speed(3)` ускоряет всю игру. Верните `1.0`, когда закончите. Если модуль выгрузят или игрок загрузит сохранение, скорость вернётся сама.

> Пока открыто меню, время игры стоит. В своих задачах ждите через `await spf.sleep(0.5, pause_in_menus=False)`, иначе задача заснёт вместе с игрой.

### Анимации: события, команды, последовательности

Простой запуск — `send_animation_event(actor_id, "IdleWave")` или `play_idle(actor_id, idle_id)`. Функции `spf.animation` добавляют обратную связь: скрипт узнаёт, что происходит в анимации.

**События анимации.** В файлах анимаций и в поведении отмечены моменты: взмах, удар, шаг. На них можно подписаться:

```python
# взмахи только игрока
@spf.on_animation_event(["weaponSwing", "weaponLeftSwing"], actor_id=spf.PLAYER_FORM_ID)
def swing(ev: spf.EventContext) -> None:
    spf.log_info(f"{ev.payload['event']}")
```

- Имя события одно или списком, регистр не важен. Без `actor_id` приходят события всех актёров.
- `"*"` — все события, но только с `actor_id`. Удобно, чтобы узнать, какие имена даёт анимация; в готовом скрипте подписывайтесь на конкретные.
- В `payload`: `actor_id`, `event`, `payload` (текст после точки в аннотации), `actor_is_player`.
- Есть и `throttle_sec`: шаги (`FootLeft`, `FootRight`) в толпе идут часто.
- В `async`-задаче: `ev = await spf.wait_for_animation_event(actor_id, "HitFrame", timeout=3)`; `None` — не дождались.

**Команды внутри анимации.** В аннотацию анимации можно вписать команду для скрипта: `событие.@SPF|имя|параметр|параметр`. Например, `weaponSwing.@SPF|cast|12FCD`:

```python
# args — всегда строки
@spf.on_animation_command("cast")
def cast(ev: spf.EventContext) -> None:
    spell_id = int(ev.payload["args"][0], 16)
    spf.cast_spell(ev.payload["actor_id"], spell_id)
```

Команда сработает, если событие перед точкой есть в поведении персонажа. Пустое событие `PIE`, которое можно ставить в любой момент анимации, добавляет патч Nemesis из мода Payload Interpreter. Сам он наши команды не трогает, как и мы его.

**Последовательности.** `play_sequence` играет шаги по очереди и убирает за собой:

```python
@spf.async_task()
async def greet(npc_id: int) -> None:
    result = await spf.play_sequence(npc_id, [
        spf.AnimStep("IdleWave", seconds=2.5),                    # просто длится 2,5 с
        spf.AnimStep("attackStart", until="HitFrame", seconds=3),  # до события, но не дольше 3 с
    ])
    if not result.ok:
        spf.log_warn(f"{result.reason}, {result.completed}")
```

| Поле `AnimStep` | Смысл |
|---|---|
| `play` | имя события анимации (`str`) или FormID формы IDLE |
| `until` | событие, которое завершает шаг; без него шаг длится `seconds` |
| `seconds` | сколько длится шаг или сколько ждать `until` (5 с по умолчанию) |
| `target_id` | цель для формы IDLE |

- Итог — `SequenceResult`: `ok`, `reason`, `completed` (сколько шагов пройдено), `timed_out` (номера шагов, где `until` не пришёл; последовательность при этом идёт дальше).
- Актёр, занятый прошлой анимацией (ест, играет на лютне, стоит на коленях), сначала выводится из неё: обычно меньше секунды, с земли — до 8 секунд. Сидящий на мебели остаётся сидеть: ему шаг предлагается несколько раз, потому что он сам крутит мелкие анимации и во время них ничего не принимает.
- `reason`: `done`; `refused` — актёр не принял шаг, мёртв или не загружен; `replaced` — на нём началась другая последовательность.
- В конце отправляется `finish="IdleStop"`; `finish=""` оставит последнюю позу. Если всё прервалось (отказ, ошибка, отмена задачи, перезагрузка модуля), отправляется `recover="IdleForceDefaultState"`. При загрузке сейва ничего не отправляется.
- `play_animation(actor_id, "IdleWave")` — один запуск с ответом: `True` — принято, `False` — отказ, `None` — игра не ответила. Сидящий NPC обычно отказывает: проверьте `spf.get_actor(actor_id).sit_sleep_state` (0 — стоит). Вызов ждёт игровой поток, поэтому в частых обработчиках берите `send_animation_event`.

**Что важно знать:**

- Скрипт узнаёт о событии примерно на следующем кадре. Для эффектов, звука и заклинаний этого достаточно; отменить или изменить сам удар уже поздно.
- Приходят события, которые выдаёт граф анимации. Имя, отправленное через `send_animation_event`, само по себе событием не станет.
- Проверены в игре на обычных NPC. Разовые: `IdleWave`, `IdleApplaud2`, `IdleSalute`, `IdleSilentBow`, `IdleComeThisWay`, `IdleWipeBrow`, `IdleLaugh`, `IdleCivilWarCheer`, `IdlePointClose`, `IdleGive`, `IdleTake`, `IdlePickup_Ground`, `IdleExamine`, `IdleDrinkPotion`, `IdleCiceroDance1`, `IdleCiceroDance2`, `IdleCiceroDance3`. Длятся до `stop_animation`: `IdleEatingStandingStart`, `IdleDrinkingStandingStart`, `IdleLuteStart`, `IdleFluteStart`, `IdleDrumStart`, `IdleHammerWallEnter`, `IdlePrayCrouchedEnter`, `IdleWarmHandsCrouched`, `IdleHandsBehindBack`, `IdleSitCrossLeggedEnter`, `IdleLayDownEnter`, `IdleCowerEnter`, `IdleStudy`, `IdleNoteRead`.
- Для сидящих. На стульях и скамьях: `ChairEatingStart`, `ChairDrinkingStart`, `ChairReadingStart`; на барных табуретах: `IdleTableDrinkEnter`, `IdleTablePassOutEnter`. Все длятся до `stop_animation`, NPC остаётся на месте. Жесты вроде `IdleWave` или `IdleApplaud2` поднимут его со стула.
- Свободно ли место: `await spf.is_seat_free(стул)`. Считаются и те, кто только идёт к нему; скамья свободна, пока на ней есть место. `None` — игра не ответила. Проверяйте прямо перед приказом: в таверне стул занимают за секунды. `await npc.sit_on(стул)` в сцене проверяет сам и сразу отвечает `"occupied"`, а `spf.use_furniture` не проверяет и закончится `stuck`. Кто сидит сейчас: `spf.users_of(стул)`.
- **Обещать место заранее**, пока NPC ещё не там: `spf.reserve_place(стул, npc_id, 60)`. `False` — место уже обещано другим. Обещания видят все скрипты: `is_seat_free(стул, npc_id)`, `find_seats` и `sit_on` считают место занятым для всех, кроме этого NPC. Обещание кончается через указанные секунды (`None` — само не кончается), по `spf.unreserve_place(стул, npc_id)`, при выгрузке модуля и загрузке сохранения; повторный вызов продлевает его. На скамью обещают столько мест, сколько на ней есть (`spf.places_of(скамья)`); для других вещей число задаёт `places=2`. Кому обещано: `spf.reserved_for(стул)`. Обычные NPC, которыми управляет игра, об обещаниях не знают и могут сесть первыми: `sit_on` тогда вернёт `"occupied"`.
- Найти, куда сесть: `await spf.find_seats(npc_id, 1500, limit=4, at_table=True)` — FormID свободных стульев, скамей и табуретов, ближние первыми, а с `at_table` сначала те, что у стола. Кровати, стойки, котлы и невидимые метки не считаются. Пройдёт ли туда NPC, функция не знает: если `sit_on` вернул `stuck`, берите следующий.
  ```python
  for seat in await spf.find_seats(npc.form_id, at_table=True):
      if await npc.sit_on(seat) == "arrived":
          break
  ```
- Пока NPC держит длящаяся анимация, другую он не примет. `spf.stop_animation(npc_id)` закончит любую: одного `IdleStop` мало, если NPC стоит на коленях, лежит или съёжился. Дальше нужна пауза: около секунды, с земли до 4 секунд. `False` значит, что NPC ещё принимает позу (до 3 секунд) или сидит на мебели: повторите чуть позже. `play_sequence` делает это сама.
- У NPC анимацию может перебить его ИИ. Поставьте на время `spf.hold_position(npc_id)`.
- Имена событий у людей и существ разные. Те, что есть только в модах, без этих модов не сработают.
- Анимации из модов и свои файлы: [по шагам](#анимации-из-других-модов-по-шагам).

### Протянуть руку к предмету

> **Опытная функция.** Поворачивает кости прямо во время анимации. Первая версия привела к вылету; нынешняя в игре руку двигает, но долго её не проверяли. В модах для других людей не используйте; пусть NPC лучше встанет и сыграет `IdleTake`.

У игры нет анимации, где сидящий тянется к столу, а жесты для стоящих (`IdleTake`, `AO_IdleTake`) поднимают его со стула. Поэтому фреймворк вытягивает руку сам, поверх любой позы и точно к предмету:

```python
def taken() -> None:                       # в этот миг кисть у предмета
    spf.set_disabled(dish_id, True)

await spf.reach_for(npc_id, dish_pos, taken)            # ближней рукой
await spf.reach_for(npc_id, dish_pos, taken, hand="right")
```

- Занимает около 1,6 секунды. Если рука коротка, NPC наклоняется вперёд; до слишком далёкого предмета просто тянется в его сторону.
- `False` — NPC не загружен, мёртв или не человек. `taken` выполнится всё равно, чтобы сцена не застряла.

### Тащить тело

> **Опытная функция.** Тело двигает физика игры.

```python
result = await spf.drag_body(guard_id, body_id, (x, y, z))   # местом может быть и объект
if result != "arrived":
    spf.log_info(f"тело осталось по дороге: {result}")
```

NPC подходит к телу, берёт его за ближнюю ногу (`limb="hand"` — за руку) и тащит на место. NPC функция занимает сама; внутри `borrow_npcs` передайте ей уже занятого.

- Результаты: `"arrived"`, `"no way"` (не пройти), `"refused"` (NPC занят или тело нельзя взять), `"lost"` (тело потеряно), `"interrupted"` (бой, разговор), `"timeout"`. Тело лежит там, где его отпустили: повторите позже или оставьте.
- Застрявшее тело ненадолго проходит сквозь препятствие, `get_body_drag(npc).freed` считает такие случаи.
- `arm=False`: NPC не держится рукой, она качается как обычно.
- Для собственных маршрутов: `start_body_drag`, `get_body_drag`, `stop_body_drag`.
- Только люди, одно тело на одного NPC и рядом с игроком: вдали физики нет. Не через двери с экраном загрузки. В сохранение ничего не попадает: после загрузки NPC тело уже не держит.
- Квестовые тела не трогайте.

### Анимации из других модов: по шагам

**1. Узнайте, как мод добавляет анимации.** Посмотрите в папку мода, `meshes/actors/character/animations/`:

| Что лежит | Что это | Что делать в скрипте |
|---|---|---|
| `OpenAnimationReplacer/` или `DynamicAnimationReplacer/` | **замена** ванильных анимаций при условиях | ничего: запускайте ванильное имя, мод подставит свой файл |
| `<Мод>/FNIS_<Мод>_List.txt` | **новые имена** (Nemesis, Pandora, FNIS) | запускать по имени, шаги 2–7 |
| только `.hkx` | файлы никто не подключил | сначала подключить, см. «Свои файлы» ниже |

**2. Запустите Nemesis или Pandora** после установки мода. Без этого игра не знает новых имён.

**3. Посмотрите имена.** Искать можно по части имени или папки мода:

```python
for a in spf.list_mod_animations("ashe"):
    spf.log_info(f"{a.name} тип={a.kind} зациклена={a.looping} предметы={a.objects} готова={a.ready}")
```

`ready=False` — мод установлен, но Nemesis с ним не запускали. Функция читает файлы с диска, поэтому вызывайте её один раз, а не в каждом обработчике. Для существ: `actors="canine"` и другие папки из `meshes/actors`. Замен из шага 1 в списке нет.

**4. Проверьте в игре.** Наведитесь на стоящего NPC и нажмите клавишу:

```python
@spf.on_hotkey("F7", shift=True)
def _try(_ev) -> None:
    ref = spf.get_crosshair_ref()
    if ref is not None:
        _show(ref.form_id, "MM_Ashe_Wave")


@spf.async_task()
async def _show(npc_id: int, name: str) -> None:
    took = spf.play_animation(npc_id, name)          # False: имени нет или NPC занят
    await spf.sleep(0.7)
    for clip in spf.get_active_clips(npc_id) or []:  # что играет на самом деле
        spf.log_info(f"{took} {clip.animation} {clip.duration:.1f} с")
```

**5. Используйте с запасным вариантом.** Модовые имена первыми, ванильное последним. Неизвестное имя игра отклоняет, и пробуется следующее:

```python
spf.play_any_animation(npc_id, "MM_Ashe_Wave", "IdleWave")           # что сыграло или None
await npc.perform(("MM_Ashe_Nod", "IdleExamine"), longest=3.0)       # у занятого NPC (borrow_npcs)
spf.AnimStep(("AO_KneelEnter", "IdlePrayCrouchedEnter"), seconds=4)  # шаг play_sequence
```

Занятый или сидящий NPC отклоняет и знакомые имена, поэтому `None` не означает, что мода нет.

**6. Остановите.** `spf.stop_animation(npc_id)` сама выбирает способ, если анимацию запустил скрипт. Он зависит от типа:

| Тип (`kind`) | Что это | Чем заканчивается |
|---|---|---|
| `b`, `o` | обычная; с предметом в руке | сама или `IdleForceDefaultState` |
| `ofa` | поверх движения | сама, `OffsetStop` или `IdleForceDefaultState` |
| `s`, `+` | последовательность: запускают `s`, части `+` по отдельности не играют | `IdleForceDefaultState` |

Пока играет анимация типа `b` или `o`, другую NPC не примет.

**7. Впишите мод в `uses_mods`** [манифеста](#2-модуль-структура-и-манифест): при публикации он попадёт в требования.

**Проверено в игре на NPC** (имя, секунды):

- Ashe - Crystal Heart: `MM_Ashe_Wave` 3, `MM_Ashe_Nod` 3, `MM_Ashe_ShakingHead` 4, `MM_Ashe_ClenchingFist` 4,5, `MM_Ashe_Gesturing` 6, `MM_Ashe_Swaying` 7, `MM_Ashe_PlayfulTalking` 7, `MM_Ashe_CrossingArms` 8, `MM_Ashe_Twirling` 9. Мод делался для женского персонажа, на мужчинах часть жестов смотрится странно.
- Immersive Interactions: `AO_IdleTake` 1,7, `AO_OpenDoor` 2,7, `AO_PickUp` 2,7, `AO_PickupLow` 2,7, `AO_IdleLockPick` 4,1, `AO_Cut` 7,3, `AO_IdleKnock` 8, `AO_KneelEnter` 1, `AO_Tan` (зациклена), `AO_NoteStart` (читает до остановки).

**Свои файлы `.hkx`.** Фреймворк их не загружает, но подключить можно двумя путями:

- **Как замену**, через Open Animation Replacer. Положите файл с именем ванильной анимации в `meshes/actors/character/animations/OpenAnimationReplacer/<Мой мод>/<Вариант>/` и задайте условия в редакторе мода прямо в игре. Условие `IsInFaction` удобно для скрипта: добавьте NPC в свою фракцию через `spf.set_faction_rank(npc_id, faction_id, 0)`, запустите ванильное имя, потом `spf.remove_from_faction(npc_id, faction_id)`.
- **Как новое имя.** Положите файлы в `meshes/actors/character/animations/MyMod/` вместе со списком `FNIS_MyMod_List.txt`, где строка `b -a MyMod_Wave wave.hkx` задаёт тип, имя и файл (`-a` — не зациклена). Нужен и файл поведения `FNIS_MyMod_Behavior.hkx`: его создаёт FNIS for Modders. Затем пользователь запускает Nemesis или Pandora.

Проверяйте авторские права: чужие файлы анимаций нельзя класть в свой мод без разрешения, укажите мод в требованиях.

**Что ещё учесть**

- В списке бывают и анимации модов для взрослых: берите конкретные имена, а не случайные.
- Некоторые моды запускают анимацию сами, по эффекту: тогда накладывайте заклинание мода, а не зовите событие.

**Пример: NPC ест с едой в руке.** Eating Animations And Sounds SE помечает еду ключевым словом `EASkey_Bread`, а показывает её заклинанием `aaz_Bread_Animation_SP`. Ключевые слова игра помнит всегда, а заклинание ищем по имени плагина и номеру: язык игры и папка, куда установлен мод, не важны.

```python
SPELLS = {"EASkey_Bread": 0x2AD43B, "EASkey_Ale": 0x2AD41E}  # aaz_…_Animation_SP


def eat(npc_id: int, food_id: int) -> bool:
    info = spf.get_form_details(food_id)
    local = next((SPELLS[k] for k in (info.keywords if info else ()) if k in SPELLS), 0)
    spell = spf.lookup_form_by_mod_and_id("TaberuAnimation.esp", local) if local else None
    return spell is not None and spf.cast_spell(npc_id, spell.form_id, npc_id)
```

- Проверено на NPC: стоя и на обычном стуле. Кто пьёт своё сидя, сначала пусть закончит: `stop_animation`. На барном табурете анимация не начинается: пусть встанет. Мод смотрит на позу один раз, поэтому через 2 секунды проверьте `get_active_clips` (файл `EAS_…`); если его нет, снимите эффект (`dispel_spell`), попробуйте ещё раз, потом запустите ванильную.
- Стоящий NPC ест на ходу и уходит по своим делам: на время еды вызовите `hold_position`.
- Событие `EasStart` напрямую не запускайте: еды в руке не будет, а сидящий встанет.
- **Моды для игрока спрашивают игрока, кто бы ни ел.** О 25 блюдах (похлёбки, стейки) этот мод показывает окно `Use a table?`, и игра встаёт на паузу. Его настройки `aaGlvMenuChair` и `aaGlvMenuTable`: 1 — спрашивать, 2 — всегда с приборами. На время запуска поставьте 2 (`set_global_value`), потом верните прежнее, в том числе перед `game_saving`. Готовый пример: `tavern_meals/food_in_hand.py`.

---

## 11. Формы: поиск, клоны, правки

### Поиск

```python
f = spf.lookup_form_by_editor_id("IronSword")              # FormSnapshot | None
f = spf.lookup_form(0x00012EB7)                            # по полному FormID
f = spf.lookup_form_by_mod_and_id("Skyrim.esm", 0x012EB7)  # по плагину и локальному ID
```

**FormID и устойчивый ключ.** Полный FormID (`0x0A012345`) зависит от порядка загрузки. Если вы где-то храните ссылку на форму из мода, храните `form.stable_key` (`"MyMod.esp|0x012345"`), а при загрузке получайте форму через `spf.resolve_stable_key(key)`. Формы `Skyrim.esm` (индекс 00) от порядка загрузки не зависят.

Поиск по EditorID работает для форм, у которых EditorID сохраняется в игре: оружие, броня, предметы, заклинания, квесты и т. п. Для многих ссылок (REFR) и NPC EditorID в игре недоступен. Используйте FormID или устойчивый ключ.

### Скрипт для любого языка игры

У игроков разные переводы, поэтому названия годятся только для показа на экране. Всё, что скрипт ищет или проверяет, задавайте внутренними признаками:

| Нужно | Не годится | Работает на любом языке |
|---|---|---|
| узнать предмет или NPC | `item.name == "Эль"` | FormID или `stable_key` |
| найти заклинание, предмет, NPC | `lookup_form_by_editor_id` (без мода powerofthree's Tweaks игра помнит EditorID лишь у части форм, например у ключевых слов) | `lookup_form_by_mod_and_id("Мод.esp", 0x800)` |
| открыть свой файл | путь к папке мода: у MO2, Vortex и ручной установки они разные | `Path(__file__).parent` |
| найти персонал таверны или лавки | имена, а также `JobInnkeeperFaction`: в чистой игре она не у всех трактирщиков | заведение принадлежит фракции или NPC: `world.cell_owner_form_id`; персонал состоит в ней, торговцы есть там, где `faction.is_vendor` |
| отличить стул от кровати | ключи `ChairType…`: их раздаёт мод Sonders Keyword Distribution | `spf.get_form_details(furniture).furniture_use`: `"sit"`, `"sleep"`, `"lean"`; у стоек, котлов и стен есть ключ `FurnitureSpecial` |
| узнать стол, полку, бочку | название или EditorID | файл модели: `"table" in spf.get_form_details(base).model.lower()`, он один на всех языках |
| говорить на языке игрока | одни фразы на всех | `spf.get_game_language()` (`"russian"`, `"english"`…), запасной английский и выбор в настройках |
| узнать, идёт ли снег | EditorID погоды | `spf.get_world().weather_kind`: `"snow"`, `"rain"`, `"cloudy"`, `"clear"` |
| отличить напиток от еды | «эль», «вино» в названии | `spf.get_form_details(item).consume_as == "drink"` (ещё `"food"`, `"potion"`, `"poison"`) |
| понять, что это таверна | слово «таверна» в названии | `"LocTypeInn" in spf.get_form_details(world.location_form_id).keywords` |
| понять, что это еда | слова в названии | ключевое слово `VendorItemFood` |
| найти кого-то рядом | `player.find("Хульда")` | `player.go(0x1A66E)` |

Свои фразы держите в словаре по языкам, английский — запасной:

```python
TEXTS = {"english": {"hi": "Hello!"}, "russian": {"hi": "Привет!"}}

@spf.async_task()
async def greet() -> None:
    language = await spf.call_papyrus_static("Utility", "GetINIString", "sLanguage:General")
    texts = TEXTS.get(str(language).lower(), TEXTS["english"])
    spf.show_notification(texts["hi"])
```

### Клонирование и правки

```python
base = spf.lookup_form_by_editor_id("IronSword")
clone = spf.clone_form(base.form_id)                 # новая форма 0xFF…
spf.set_form_name(clone.form_id, "Клинок Python")
spf.set_form_weight(clone.form_id, 2.5)
spf.set_form_value(clone.form_id, 500)
spf.edit_weapon(clone.form_id, damage=30, speed=1.2, reach=1.0, stagger=0.8, crit=10)
spf.add_keyword_to_form(clone.form_id, "MagicDisallowEnchanting")
spf.add_item(spf.PLAYER_FORM_ID, clone.form_id, 1)
```

Броня: `spf.edit_armor(id, armor_rating)`. Заклинания: `spf.edit_spell(id, cost_override=..., charge_time=..., cast_duration=..., range_val=...)`.

### Как правки переживают сохранение

SPF ведёт **журнал форм** на каждый сейв:
- **Правка базовой формы** (например, урон `IronSword`) действует только в текущем сейве. При загрузке другого сейва исходные значения возвращаются, а при загрузке этого сейва правки применяются снова.
- **Клон** пересоздаётся при загрузке сейва. В событии `forms_restored` есть отображение «ключ клона → FormID».
- **С `[Forms] persistent_clones = false`** (по умолчанию включено) клоны живут до перезапуска игры. После перезапуска игра выбрасывает их из инвентарей, потому что читает сейв раньше, чем SPF успевает их создать. С включённой опцией (экспериментальная) клоны создаются заранее с сохранёнными FormID и остаются в инвентаре.
- Клон нельзя удалить во время игры. Не создавайте клоны в цикле или на каждое событие: создайте один раз и сохраните его ключ.

Правка шаблона, сделанная до `clone_form`, достаётся и клону, в том числе после загрузки.

Состояние журнала: `spf.get_form_journal()` (число правок и клонов).

**Правки ссылок (REFR)** — позиция, отключение, масштаб, замки, владельцы — игра сохраняет сама; журнал их не касается.

---

## 12. Хранение данных

```python
save = spf.get_save_storage()       # привязано к сейву, хранится в его .skse
glob = spf.get_global_storage()     # общее для всех сейвов (storage/global.json)

save.set("kills", 10)
kills = save.get("kills", 0)
save.delete("kills")
save.keys()
glob.set("ui_scale", 1.25)
glob.save_global()                  # записать global.json прямо сейчас (иначе при выходе)
```

- Пространство имён — `id` модуля. Модули не видят данных друг друга.
- Значения должны сериализоваться в JSON: `int`, `float`, `str`, `bool`, `None`, списки, словари со строковыми ключами. FormID храните числом, ссылки на формы модов — устойчивым ключом.
- Хранилище сейва пишется в сейв при сохранении игры и подменяется при загрузке. Размер на все модули — до 16 МиБ, но держите его небольшим.
- `NaN` и бесконечность не сериализуются в JSON. Не храните их.

### Версии и миграции

```python
def _v1_to_v2(data: dict) -> dict:
    data["kills"] = {"total": data.pop("kills", 0)}
    return data


save = spf.get_save_storage()
save.migrate(2, {1: _v1_to_v2})      # применит шаги от текущей версии до 2
```

Вызывайте `migrate` в `game_loaded`: у старых сейвов версия будет ниже.

---

## 13. Механики (Mechanic)

`Mechanic` — класс для игровой механики со своими подписками, таймерами, кулдаунами и хранилищем. Всё это снимается при отключении механики. Механику можно включать и выключать из Control Center.

```python
import spf


@spf.mechanic("adrenaline")
class Adrenaline(spf.Mechanic):
    tick_interval = 1.0            # если задан, вызывается on_tick

    def on_enable(self) -> None:
        self.on("actor_hit", self._on_hit)

    def on_disable(self) -> None:
        spf.log_info("adrenaline off")

    def _on_hit(self, ev: spf.EventContext) -> None:
        if not ev.payload["target_is_player"]:
            return
        p = spf.get_player()
        if p is None or p.health_pct > 0.25:
            return
        if not self.cooldown("burst", 30.0):     # False, если ещё на кулдауне
            return
        n = int(self.save_storage.get("count", 0)) + 1
        self.save_storage.set("count", n)
        spf.restore_actor_value(spf.PLAYER_FORM_ID, "Stamina", 100)
        self.after(10.0, lambda: spf.show_notification("Адреналин закончился"))

    def on_tick(self) -> None:
        ...
```

Что даёт базовый класс:

| Член | Описание |
|---|---|
| `self.on(event, handler, priority=0)` | Подписка, снимается при отключении. |
| `self.after(sec, cb)` / `self.every(sec, cb)` | Таймеры, снимаются при отключении. |
| `self.cooldown(key, sec)` | `True`, если кулдаун прошёл; заодно запускает его заново. `clear_cooldown(key)` сбрасывает. |
| `self.save_storage` / `self.global_storage` | Хранилища с пространством имён механики. |
| `tick_interval` | Период `on_tick()` в секундах. |
| `activate()` / `deactivate()` | Включить или выключить программно. |

Вспомогательные классы:

- `spf.StateMachine` — конечный автомат для многофазных механик (`add_transition(event, source, target, guard=, action=)`, `trigger(event)`).
- `spf.StackCounter` — счётчик стаков с ограничением и затуханием (`add`, `consume`, `count`).

Без декоратора: `spf.register_mechanic(MyMechanic("id"), auto_activate=False)`.

---

## 14. Поведения форм (FormBehavior)

`FormBehavior` — «виртуальный скрипт» на формах, аналог Papyrus-скрипта на объекте, но без ESP. SPF сам сопоставляет события с формами и создаёт экземпляр поведения для каждого объекта.

```python
@spf.bind_behavior(editor_ids=("IronSword",))
class CursedSword(spf.FormBehavior):

    def on_equip(self, actor_id: int, equipped: bool, ev: spf.EventContext) -> None:
        if actor_id == spf.PLAYER_FORM_ID and equipped:
            n = int(self.state.get("equips", 0)) + 1
            self.state.set("equips", n)
            spf.show_notification(f"Меч проклят (надет {n} раз)")

    def on_hit(self, cause_id: int, source_id: int, ev: spf.EventContext) -> None:
        ...
```

Чем выбирать формы (параметры `bind_behavior`, можно сочетать):

| Параметр | Пример |
|---|---|
| `form_ids` | `(0x00012EB7,)` |
| `stable_keys` | `("MyMod.esp|0x000801",)` |
| `editor_ids` | `("IronSword", "SteelSword")` |
| `keywords` | `("ActorTypeDragon",)` — все формы с ключевым словом |
| `form_types` | Типы форм (числа `FormType`) |
| `predicate` | `lambda form_id, ev: ...` — своя проверка |
| `tick_interval` | Период `on_tick()` для активных экземпляров |

Хуки (переопределяйте только нужные):

| Хук | Событие-источник |
|---|---|
| `on_attach()` | Экземпляр создан (первое событие для этой формы). Если он упал, экземпляр удаляется. |
| `on_hit(cause_id, source_id, ev)` | `actor_hit` по объекту |
| `on_death(killer_id, ev)` | `actor_death` |
| `on_equip(actor_id, equipped, ev)` | `actor_equip` (предмет надет или снят) |
| `on_activate(activator_id, ev)` | `actor_activate` |
| `on_combat_state(target_id, state, ev)` | `combat_state` |
| `on_magic_effect(caster_id, effect_id, ev)` | `magic_effect_apply` |
| `on_cell_attach(attached, ev)` | `cell_attach_detach` |
| `on_object_loaded(loaded, ev)` | `object_loaded` |
| `on_lock_changed(ev)` | `lock_changed` |
| `on_crosshair_focus(focused, ev)` | `crosshair_ref` |
| `on_tick()` | Таймер `tick_interval` |

Поля экземпляра: `self.form_id`, `self.stable_key`, `self.behavior_id`, `self.state`. `self.state` — данные, привязанные к сейву и к конкретному объекту: `get`, `set`, `delete`, `update`, `clear`.

Если вы изменили ключевые слова формы, а поведение выбирает формы по ключевым словам, кэш обновляется сам (`add_keyword_to_form` / `remove_keyword_from_form`).

---

## 15. Боевые правила урона

Правила применяются в C++ **до** того, как урон нанесён, без задержки на Python:

```python
spf.add_damage_rule(
    "glass_cannon",
    attacker_player_only=True,
    multiplier=2.0,            # игрок наносит вдвое больше
)
spf.add_damage_rule(
    "bubble",
    target_player_only=True,
    cancel=True,               # полная неуязвимость
    duration_ms=5000,          # на 5 секунд
)
spf.remove_damage_rule("glass_cannon")
spf.list_damage_rules()
spf.clear_damage_rules()
```

Поля правила: `target_form_id`, `attacker_form_id`, `target_player_only`, `attacker_player_only`, `multiplier`, `flat_delta` (прибавка, может быть отрицательной), `cancel`, `duration_ms` (0 — бессрочно), `session_bound` (снять при загрузке, по умолчанию `True`).

Чтобы наблюдать урон, есть событие `pre_health_damage` (`original_damage`, `final_damage`, `cancelled`, `matched_rules`). Оно только информирует: решение уже принято правилами, менять урон в обработчике поздно.

Перехват урона можно выключить: `[Runtime] combat_hook_enabled = false`.

---

## 16. Интерфейс: HUD, окна, MCM

Интерфейс рисуется через ImGui поверх игры. Виджеты описываются декларативно: вы перечисляете элементы и вызываете `update()`.

### HUD — надпись поверх игры

```python
_hud = spf.HudPanel("my_hud", x=0.02, y=0.30, bg_alpha=0.4)


def _redraw() -> None:
    p = spf.get_player()
    if p is None:
        return
    _hud.clear_widgets()
    _hud.colored_text("Статус", (1.0, 0.8, 0.3, 1.0))
    _hud.progress_bar(p.health_pct, overlay_text=f"HP {p.health:.0f}", width=180)
    _hud.text(f"Золото: {p.gold_count}")
    _hud.update()
    _hud.show()


def on_load() -> None:
    spf.every(0.5, _redraw)
```

Параметры `HudPanel`:
- `x`, `y` — по умолчанию доли экрана (`normalized_pos=True`);
- `pivot_x`, `pivot_y` — точка привязки;
- `width`, `height`, `bg_alpha`;
- `font_size` — размер букв в пикселях до масштаба меню, от 8 до 200; 0 — как в меню (18);
- `show_in_menus` — показывать в меню;
- `hide_when_paused`.

HUD не перехватывает мышь.

### Окно

```python
win = spf.UiWindow("my_window", title="Мой мод", width=360, height=240)
win.text("Привет").button("go", "Сделать", on_click=lambda _v: do_it())
win.update()
win.show()          # hide(), destroy()
```

### Реплика NPC субтитром

```python
spf.show_subtitle(npc_id, "Постой. Это же моё!")      # время само считается по длине
```

Строка встаёт туда же, где игра показывает речь, под именем говорящего. Имя добавлять не нужно. Видна, даже если субтитры выключены: голоса у неё нет. Новая реплика того же NPC сменяет старую. Для событий («штраф 40») остаётся `show_notification`.

Вместо NPC можно дать любое имя: `spf.show_subtitle("Голос", "Кто здесь?")`, а `""` — строка без имени. Такая строка живёт только в HUD игры: следующая реплика NPC её сменит, а моды со своими субтитрами её не покажут.

### Реплика вслух

```python
await spf.narrate("Добро пожаловать в Вайтран.", who="Рассказчик")
await spf.narrate("Follow me.", who="Claude", voice="Mark", volume=0.8, quiet=True)
spf.quiet_npcs(120)      # две минуты без голосов и субтитров NPC; 0 вернёт раньше
```

Субтитр с любым именем и голос Windows: без сети и установки. Голос подбирается по языку текста; `voice` — часть имени из `spf.voices()` или `False` (только текст). Если имя читает другой язык, берётся подходящий голос. `sound="файл.wav"` играет вашу запись вместо голоса Windows, `volume` на неё не действует. Поверх меню строка сама становится плашкой. `wait=False` не ждёт конца, `spf.stop_narration()` обрывает.

- Новая реплика обрывает прежнюю, чья бы она ни была: для нескольких подряд нужен `await`.
- Ответ `False` значит «вслух не сказано»: нет голоса для этого языка или `voice=False`. Текст при этом показан.
- Громкость игры на голос не действует: он идёт мимо её звука.
- `quiet_npcs` держит тишину не дольше десяти минут. Настройки игрока возвращаются сами: по времени, при выгрузке скрипта, с другим сохранением и пока открыт журнал с настройками.

**Голоса своей программы.** Любой генератор речи можно добавить: папка `%LOCALAPPDATA%\TheElderPythonScrolls\voices\<имя>` с файлом `voices.json`. Его голоса появятся в `spf.voices()` и в списке на вкладке «ИИ-помощник».

```json
{"name": "My voices", "command": ["python", "speak.py"],
 "voices": [{"id": "anna", "name": "Anna", "language": "en"}]}
```

Программа читает со стандартного ввода по строке JSON на реплику: `{"text", "voice", "file"}`, и пишет 16-битный wav в `file` (не вышло: причину в файл `file` + `.txt`). Пустой `text` значит «приготовься к этому голосу», ответ на него: пустой `.txt`. Когда ввод закрылся, программа должна завершиться.
- SPF запускает `command` с правами игры: ставьте только то, чему доверяете. Самих программ и голосов в SPF нет; на копию чужого голоса нужно согласие его хозяина.
- Пока программа готовится, занята, отвечает дольше 8 с или сломалась, реплику говорит голос Windows. Поэтому первая реплика новым голосом обычно звучит от Windows.
- Работает одна программа за раз; другой голос на вкладке её закрывает.

### Вопрос игроку

`spf.ask` показывает обычное окно игры с кнопками и ждёт ответа:

```python
async def order() -> None:
    choice = await spf.ask("Что тебе принести?", ["Хлеб (2)", "Эль (5)", "Ничего"], cancel=2)
    if choice == 0:
        ...
```

Возвращает номер кнопки с нуля. Кнопок — от 1 до 10; больше трёх или длинные встают столбцом. `cancel` — какую кнопку означает Esc; без него окно закрывается только ответом. `None` — ответа нет: загрузили сохранение или окно не показалось. Пока окно открыто, игра стоит. Вызывать можно только в асинхронной задаче.

### Страница настроек (MCM)

Страница появляется в Control Center на карточке скрипта. Кнопка «Вернуть по умолчанию» под ней возвращает значения из кода:

```python
_cfg = spf.get_global_storage()

page = (
    spf.McmPage("my_mcm", title="Мой мод")
    .bind_storage(_cfg)                       # значения виджетов сохраняются сами
    .collapsing_header("Основное")
    .checkbox("enabled", "Включить", True)
    .slider_float("mult", "Множитель", 1.0, 0.1, 5.0)
    .slider_int("count", "Количество", 3, 1, 10)
    .combo("mode", "Режим", ["Лёгкий", "Сложный"], 0)
    .input_text("name", "Имя", "")
    .button("reset", "Сбросить", on_click=lambda _v: reset())
)
page.update()

enabled = page.get_widget_value("enabled", True)
```

### Виджеты (общие для HUD, окон и MCM)

`text`, `colored_text`, `separator`, `spacing`, `same_line`, `collapsing_header`, `button`, `checkbox`, `slider_float`, `slider_int`, `combo`, `input_text`, `progress_bar`.

У интерактивных виджетов есть `on_change` / `on_click`: колбэк получает новое значение. Подписаться можно и событием:

```python
@spf.on_ui_action(surface_id="my_mcm", widget_id="mult")
def _mult_changed(ev: spf.EventContext) -> None:
    ...
```

Отрицательная ширина (`width=-1`) растягивает виджет на всю доступную ширину; `0` — ширина по умолчанию.

`set_widget_value(id, value)` меняет значение программно. `clear_widgets()` очищает разметку перед перестройкой; после изменений вызывайте `update()`.

Поверхности удаляются при выгрузке модуля.

---

## 17. Papyrus: вызовы, события, экспорт

Впервые с Papyrus? Самый короткий путь, с примером для компиляции: [PAPYRUS.md](PAPYRUS.md).

### Вызов Papyrus из Python

Вызов асинхронный: результат приходит как `PapyrusFuture`, который ждут через `await` внутри задачи.

```python
@spf.async_task()
async def demo() -> None:
    # статическая (global) функция
    n = await spf.call_papyrus_static("Utility", "RandomInt", 1, 100)

    # метод объекта: FormID + имя скрипта
    await spf.call_papyrus_method(spf.PLAYER_FORM_ID, "Actor", "SetActorValue", "Health", 200.0)

    # удобные прокси (spf.papyrus)
    po3 = spf.papyrus.script("PO3_SKSEFunctions")
    mod = await po3.GetActorValueModifier(spf.PLAYER_FORM_ID, 2, "Health")

    actor = spf.papyrus.bind(spf.PLAYER_FORM_ID, "Actor")
    lvl = await actor.GetLevel()
```

- Аргументы приводятся к настоящей сигнатуре функции в VM: `int`↔`float`, числа → `bool`, целые → формы по FormID, списки → массивы Papyrus.
- Значения по умолчанию у параметров Papyrus есть только в исходниках. Прокси подставляют их, если рядом лежит `.psc` (`Data/Scripts/Source` или `Data/Source/Scripts`). Иначе передавайте все аргументы.
- Ошибка вызова (нет функции, неверное число аргументов) превращается в исключение при `await`. Через 30 с без ответа future завершается ошибкой.
- Вызов без ожидания результата: `spf.dispatch_papyrus_static(script, func)`.
- Что есть в VM: `spf.papyrus.describe("StorageUtil")`, `spf.papyrus.list_scripts()`, `spf.papyrus.available_extensions()`.
- Типизированный Python-модуль из `.psc` для IDE: `spf.papyrus.generate_bindings([...], out_dir)`.
- Свойства скриптов: `spf.get_papyrus_property(script, prop, form_id=...)` / `spf.set_papyrus_property(script, prop, value, form_id=...)`. При записи значение приводится к объявленному типу свойства.

### События Papyrus VM в Python

Любое событие, которое VM рассылает скриптам (`OnHit`, `OnActivate`, `OnUpdate` …), можно перехватить:

```python
from spf import papyrus
from spf.events import bus


@spf.on(papyrus.event_key("OnActivate"))      # имя события: "papyrus:onactivate"
def _on_activate(ev: spf.EventContext) -> None:
    form_id = ev.payload["form_id"]           # объект, которому шло событие (0, если не форма)
    args = ev.payload["args"]                 # аргументы события
    if not ev.payload["args_available"]:
        return                                # событие пришло не из игрового потока: аргументов нет
```

- `papyrus.event_key("*")` — все события. Это дорого, включайте только для отладки (см. пример `papyrus_event_spy`).
- `ev.payload["args_available"] == False` значит, что событие отправил другой плагин из своего потока и аргументы прочитать нельзя.
- События перехватываются только наблюдением: Papyrus-скрипты получают их как обычно.

### Вызов Python из Papyrus

```python
@spf.papyrus_callable()                    # имя в Papyrus: "<id модуля>.bonus"
def bonus(level: int, is_boss: bool) -> float:
    return level * (2.5 if is_boss else 1.0)


@spf.papyrus_callable("Loot.Pick")         # явное глобальное имя
async def pick(actor_id: int) -> int:      # корутины тоже можно, Papyrus подождёт
    await spf.sleep(0.1)
    return 0x0001A66B
```

```papyrus
Float f = SPF_Bridge.CallPythonFloat("my_mod.bonus", "[12, true]")
Form  o = SPF_Bridge.CallPythonForm("Loot.Pick", "[20]")
String raw = SPF_Bridge.CallPython("my_mod.bonus", "[1, false]")     ; JSON результата
```

- Аргументы передаются JSON-массивом в строке.
- Варианты: `CallPython` (JSON), `CallPythonString`, `CallPythonInt`, `CallPythonFloat`, `CallPythonBool`, `CallPythonForm` (результат — FormID).
- Имена нечувствительны к регистру. Экспорт снимается при выгрузке модуля.
- `NaN` и бесконечность возвращаются в Papyrus как `None`.

Прочее в `SPF_Bridge.psc`:
- `EmitEvent(name, json)` — событие в шину Python, `source="papyrus"`;
- `GetStorageString` / `SetStorageString` — доступ к хранилищу SPF;
- `PushChunk` / `GetChunk` — передача больших данных кусками;
- `IsRuntimeReady()`, `GetVersion()`.

Исходник: `data/Source/Scripts/SPF_Bridge.psc`. Скомпилированный `SPF_Bridge.pex` входит в мод.

---

## 18. Пакетное чтение (Batch)

Каждое чтение — отдельный запрос в игровой поток. Если нужно прочитать много, соберите запросы в пакет: он выполнится одной задачей за один кадр.

```python
with spf.Batch() as b:
    player = b.get_player()
    enemy = b.get_actor(npc_id)
    dist = b.get_distance(npc_id)
    los = b.has_line_of_sight(npc_id)
# при выходе из with пакет выполнен
print(player.value.health, enemy.value.name, dist.value, los.value)

# или функционально
player, world = spf.read_many([("get_player",), ("get_world",)])
```

Результаты преобразуются так же, как у одноимённых функций `spf.*` (`ActorSnapshot` и т. д.). Поддерживаются только чтения: `get_player`, `get_actor`, `get_actor_extended`, `get_actor_value`, `lookup_form`, `lookup_form_by_editor_id`, `lookup_form_by_mod_and_id`, `get_world`, `get_crosshair_ref`, `get_references_in_range`, `get_inventory`, `get_quest`, `get_form_details`, `get_ref_details`, `get_npc_ai_state`, `has_perk`, `has_spell`, `has_keyword`, `get_detection_level`, `get_graph_var_*`, `get_global_value`, `get_faction_rank`, `is_quest_stage_done`, `has_line_of_sight`, `is_hostile_to_actor`, `get_relationship_rank`, `get_faction_reaction`, `get_distance`, `get_heading_angle`, `has_magic_effect_with_keyword`, `form_list_has_form`.

---

## 19. Ошибки, watchdog, карантин

- **Исключение в обработчике** перехватывается: оно пишется в лог и в Control Center (Diagnostics) с трассировкой. Игра и другие модули продолжают работу.
- **Watchdog.** Если обработчик (или шаг корутины) работает дольше `handler_timeout_ms` (2000 мс), в него впрыскивается `spf.guard.ScriptTimeout`. Это наследник `BaseException`, поэтому `except Exception` его **не** поймает, и так и задумано. Не перехватывайте `BaseException` целиком.
- Watchdog не может прервать код, который долго работает внутри C (например, огромный `re` на гигантской строке): прерывание сработает, когда управление вернётся в Python.
- **Карантин.** Модуль отключается после `quarantine_timeouts` (3) таймаутов или `quarantine_error_streak` (10) ошибок подряд. Успешный вызов сбрасывает серию ошибок. Чтобы вернуть модуль, исправьте код и сохраните файл (горячая перезагрузка) или нажмите Reload в Control Center.
- Время ожидания игрового потока внутри функций SPF (чтения, AI-запросы, команды других плагинов) в лимит watchdog **не** засчитывается.

Своя защита там, где ошибка ожидаема:

```python
try:
    data = json.loads(text)
except ValueError:
    spf.log_warn("битые данные, пропускаю")
    return
```

---

## 20. Безопасность: trust_level

Поле `trust_level` в манифесте:

| Уровень | Запрещено импортировать |
|---|---|
| `standard` (по умолчанию) | `ctypes`, `_ctypes`, `cffi`, `subprocess`, `multiprocessing`, `_winapi`, `winreg`, `msvcrt`, `mmap`, `_thread`, `threading`, `signal`, `faulthandler`, `importlib`, `pip` |
| `restricted` | всё из `standard` и ещё `socket`, `ssl`, `urllib`, `http`, `ftplib`, `smtplib`, `shutil`, `tempfile`, `zipfile`, `tarfile` |
| `trusted` | без ограничений, но только для модулей из списка `[Security] trusted_modules` в INI |

Модуль может понизить себе уровень, но не повысить. `trusted` работает, только если пользователь сам вписал модуль в INI.

Это защита от случайностей, а не песочница: CPython нельзя изолировать внутри процесса. Пользователям: ставьте скрипты только от авторов, которым доверяете.

Стандартная библиотека Python доступна: `json`, `math`, `random`, `re`, `collections`, `dataclasses`, `itertools`, `functools`, `datetime`, `pathlib`, `csv` и т. д. Сторонние пакеты (`pip`) не поддерживаются. Чистый Python-код можно положить в папку модуля и импортировать относительно.

---

## 21. Горячая перезагрузка

- Сохранение любого `.py` или `spf_module.json` в папке модуля перезагружает **этот модуль**. Перезагрузка ждёт, пока файл перестанет меняться: 3 секунды после последней записи (`[Runtime] debounce_ms`, от 500 мс до 10 с). Редактор, который пишет файл в несколько приёмов, не отдаст загрузчику половину скрипта.
- **Под Mod Organizer 2** скрипты лежат в папке мода (например, `mods\PyScr\PythonScripts\...`), а игра видит их через виртуальную `Data`. Фреймворк находит настоящую папку каждого модуля и следит за ней напрямую, поэтому правки в папке мода тоже подхватываются. Новая папка модуля замечается в течение 5 секунд.
- При перезагрузке:
  1. снимаются подписки, таймеры, задачи, механики, поведения, UI, горячие клавиши и экспорты модуля;
  2. вызывается `on_unload()`;
  3. код выполняется заново;
  4. вызывается `on_load()`.
- **Откат.** Если новая версия не запускается (синтаксическая ошибка или исключение при выполнении модуля и в `on_load()`), продолжает работать прежняя. Модуль не попадает в карантин, статус в Control Center: «Активен (старая версия)», текст ошибки во всплывающей подсказке и в логе модуля. Следующее удачное сохранение применяется как обычно. Кнопка Reload откатом не пользуется: она загружает то, что лежит на диске.
- **Переменные модуля обнуляются.** Всё, что должно пережить перезагрузку, держите в хранилище.
- Перезагружаются и вспомогательные файлы модуля (см. [раздел 2](#2-модуль-структура-и-манифест)).
- Новая папка со скриптом загружается сама через несколько секунд, перезапуск не нужен. Удалённая папка выгружает модуль. Имя папки может не совпадать с `id` в манифесте.
- Правки самой библиотеки (`lib/spf`) тоже подхватываются: она запускается заново вместе со всеми модулями. Если новая версия с ошибкой, продолжает работать прежняя. Правки ядра (`SkyrimPythonFrameworkCore.dll`) требуют перезапуска игры.
- Отключить: `[Runtime] hot_reload = false`, или `"reloadable": false` в манифесте конкретного модуля.

Поскольку модуль перезагружается в уже загруженной игре, `game_loaded` после перезагрузки не придёт. Если модулю нужна инициализация в загруженной игре, сделайте её и в `on_load()`, проверив, что игрок есть:

```python
def _init_world() -> None:
    ...


@spf.on("game_loaded")
def _on_loaded(_ev) -> None:
    _init_world()


def on_load() -> None:
    if spf.get_player() is not None:    # перезагрузка посреди игры
        _init_world()
```

### Перевод скрипта

Пишите имя, описание и подписи настроек по-английски: их поймёт любой игрок. Перевод кладите рядом со скриптом, в файл `lang/<код>.json`, например `lang/ru.json`:

```json
{
  "Hands Off": "Руки прочь",
  "Fine, at least (gold)": "Наименьший штраф, золотых"
}
```

- Ключ — английский текст слово в слово, как в `spf_module.json` или в `McmPage`. Control Center сам покажет перевод на языке меню.
- Свои сообщения переводите через `spf.tr`: `spf.show_notification(spf.tr("The guard is coming"))`.
- Чего в файле нет, останется английским. Правки в файле видны через секунду, перезапуск не нужен.

---

## 22. Отладка и Control Center

**Shift+F5** открывает Control Center. Вкладки:

| Вкладка | Что там |
|---|---|
| Скрипты | Слева список по группам с поиском. Справа карточка выбранного скрипта: включатель, описание, его страницы `McmPage`, клавиши, «Журнал», «Изменить код». «+ Новая группа» под поиском создаёт группу; скрипт переносится в неё мышью или выбором в строке «Группа» на карточке. Под кнопкой «…» перезапуск и удаление. Кнопка «…» у группы включает и выключает её целиком, переименовывает и двигает. |
| ИИ-помощник | Подключение Claude и других ИИ, их действия: [CONNECT_AI.md](CONNECT_AI.md). |
| Настройки | Язык, размер меню, все горячие клавиши, перезапуск всех скриптов. |
| Разработчику | Состояние рантайма, нагрузка от скриптов, события, консоль Python, инспектор, обозреватель Papyrus. |

Справа от вкладок видно, всё ли работает. Если в скрипте ошибка, там его имя, щелчок открывает карточку.

**Журнал скрипта** (кнопка «Журнал» на карточке) — отдельное окно с жизнью одного модуля. Модуль выбирается в списке сверху. В окно попадает:

- всё, что модуль пишет через `spf.log_*` и `print`;
- каждое событие, которое получили его обработчики, в одну строку с полями (`ref_id=0x000A2C94 pos=(...)`);
- ошибки и таймауты его обработчиков, переход в карантин;
- заметки фреймворка: загружен, не перезагружен (ошибка), откат на прежнюю версию.

Строки окрашены по виду; виды можно скрыть галочками. Есть фильтр по тексту, пауза, «Следить» (прокрутка за новыми строками), «Очистить» и «Copy» (в буфер обмена). Хранится последняя 1000 строк на модуль, до перезапуска игры. В SKSE Menu Framework это страница «Module Log».

**Сохранить отдельным модом** (кнопка на карточке скрипта). Введите название и выберите группу, в которой скрипт увидят другие игроки (сначала стоит группа из манифеста; ваш список и сам скрипт не меняются). Рядом с журналами SKSE, в папке `Documents\My Games\Skyrim Special Edition\SKSE\SPF_Mods`, появится `<название>.zip`. Архив ставится в Mod Organizer 2 или Vortex как обычный мод и годится, чтобы поделиться скриптом. Внутри `PythonScripts/<скрипт>` со всеми файлами (без кэшей) и `SKSE/Plugins/SkyrimPythonFramework/about/<скрипт>.txt` с описанием и списком того, что нужно. Сам скрипт остаётся на месте; его текущие настройки в архив не входят, как и файлы вне его папки (`.esp`, `.pex`).

**Удаление скрипта** («…» → «Удалить скрипт», с подтверждением). Модуль выгружается, а его папка перемещается в Корзину Windows, откуда её можно восстановить. Под MO2 удаляется настоящая папка в моде, где лежит скрипт. Настройки модуля из Control Center (включён, категория, переназначенные клавиши) тоже забываются. Удалить можно только папку модуля прямо внутри `PythonScripts`.

**SKSE Menu Framework.** Если в игре установлен SKSE Menu Framework, все эти вкладки появляются и в его меню, в разделе **Python Scrolls**. Ваши страницы `McmPage` попадают туда автоматически (страница «Scripts»), ничего регистрировать не нужно. Отличия:

- кнопка **Edit** открывает нашу панель с редактором (меню SMF после этого закройте сами);
- SMF собран на более старом Dear ImGui (1.90.8): все виджеты из списка выше работают, но собственные цвета элементов могут выглядеть иначе;
- названия разделов в SMF всегда английские.

Без SMF всё работает как раньше, через Shift+F5.

Логирование: `spf.log_debug` / `log_info` / `log_warn` / `log_error`. Записи идут в `SkyrimPythonFramework.log` и в Diagnostics. Уровень задаёт `[Security] log_level`.

**Включение модулей и категории.** Выбор пользователя хранится в `SKSE/Plugins/SkyrimPythonFramework/module_settings.json` и важнее поля `enabled` в манифесте, поэтому обновление модуля его не сбрасывает. Модуль включается и выключается сразу, без перезапуска игры. Категории создаёт пользователь. Поле `category` в манифесте — только подсказка по умолчанию: недостающая группа создаётся сама. Если игрок переименовал группу, скрипты с её старым именем попадают в переименованную; удалённая не возвращается, пока игрок не создаст её снова.

Полезные функции:
- `spf.get_perf_snapshot()` — счётчики очередей и время разбора;
- `spf.get_recent_diagnostics()` — последние записи диагностики;
- `spf.get_session_info()`;
- `spf.get_config()`;
- `spf.get_paths()`.

**Событие `mod_event`** (SKSE ModCallbackEvent от других плагинов): `payload` — `event_name`, `str_arg`, `num_arg`, `sender_form_id`. Некоторые плагины (например, dMenu) шлют это событие с мусором вместо отправителя; фреймворк такие значения отбрасывает, поэтому `sender_form_id == 0` и `num_arg == 0.0` — обычная ситуация, проверяйте `event_name`.

Консоль удобна для экспериментов: `spf.get_player()`, `spf.get_inventory()`, `spf.lookup_form_by_editor_id("IronSword")`.

---

## 23. Разработка вне игры: IDE, тесты

SDK можно импортировать без игры: при отсутствии игрового бэкенда подключается офлайн-заглушка. Значит, скрипты можно проверять линтерами и тестировать в pytest.

- **Подсказки в IDE.** Добавьте путь к `lib` (или к `python/` в репозитории SPF) в `extraPaths` Pyright/Pylance.
- **Тесты.** Логику механики выносите в чистые функции (без вызовов `spf`) и тестируйте отдельно. Обработчики можно вызывать напрямую, подавая собственный `EventContext`:

```python
from spf.types import EventContext

ev = EventContext(name="actor_hit", source="test", timestamp_ms=0, session_gen=1,
                  payload={"target_is_player": True, "is_power_attack": True})
my_module._ouch(ev)
```

- Ruff и Pyright отлично работают с модулями SPF. Аннотации типов в SDK полные.

---

## 24. Производительность

- Подписывайтесь только на нужные события. `actor_hit`, `magic_effect_apply`, `papyrus:*` в бою — это много событий.
- Фильтруйте **до** чтений: сначала проверьте `ev.payload`, а потом вызывайте `get_actor()`.
- Используйте `throttle_sec` для событий, на которые не нужно реагировать каждый раз.
- Массовые чтения — через `Batch` / `read_many`.
- Не опрашивайте мир каждые 0,1 с, если можно подписаться на событие.
- Длинные вычисления разбивайте `await spf.sleep(0)` (уступить ход другим модулям).
- Смотрите Avg/Max ms в Control Center. Красный цвет значит, что пора оптимизировать.
- Изменения из Python выполняются в бюджете `game_thread_budget_us` (1,5 мс на кадр). Тысяча изменений разом растянется на несколько кадров, но FPS не уронит.

---

## 25. Типичные ошибки

| Симптом | Причина и решение |
|---|---|
| `get_player()` вернул `None` в `on_load()` | Игра ещё в главном меню. Используйте `game_loaded`. |
| `AttributeError: 'NoneType' …` во время загрузки или в меню | Чтение вернуло `None` (таймаут, загрузочный экран). Проверяйте результат. |
| Игра «залипает», все модули тормозят | `time.sleep()` или долгий цикл в обработчике. Используйте `await spf.sleep()` и таймеры. |
| `ScriptTimeout` в логе, модуль в карантине | Обработчик дольше 2 с. Разбейте работу на шаги. |
| `ImportError: … blocked by trust_level` | Модуль запрещён уровнем доверия (см. [раздел 20](#20-безопасность-trust_level)). |
| Сразу после `set_*` прочитано старое значение | Изменения применяются в следующем кадре. Подождите (`await spf.sleep(0.05)`) или не перечитывайте. |
| Клон пропал после перезапуска игры | Включите `[Forms] persistent_clones`: без неё клоны живут один сеанс (см. [раздел 11](#11-формы-поиск-клоны-правки)). |
| Правка формы «протекла» в другой сейв | Так быть не должно: журнал форм откатывает правки. Если правка сделана в обход `spf` (через Papyrus), журнал о ней не знает. |
| Таймер продолжает работать в главном меню | Таймеры живут с модулем, а не с сейвом. Останавливайте их в `game_pre_load`. |
| Данные не сохраняются между сейвами | `get_save_storage()` привязано к сейву. Для общих данных есть `get_global_storage()`. |
| Горячая клавиша не срабатывает | Сочетание занято другим модулем (видно в Control Center), или клавиша не из списка имён (передайте VK-код). |
| `SPF_Bridge.CallPython*` возвращает пустое значение | Имя экспорта не совпадает (`<id модуля>.<функция>`), модуль в карантине, или аргументы не JSON-массив. |

---

## 26. Справочник событий

Поля, общие для многих событий: `*_id` — FormID (0, если нет); `*_is_player` — признак игрока.

| Событие | Поля `payload` |
|---|---|
| `actor_hit` | `target_id`, `cause_id`, `source_id` (оружие или заклинание), `projectile_id`, `is_power_attack`, `is_sneak_attack`, `is_bash`, `is_blocked`, `target_is_player`, `cause_is_player` |
| `combat_state` | `actor_id`, `target_id`, `state` (`none`, `combat`, `searching`), `state_code`, `actor_is_player`, `target_is_player` |
| `actor_equip` | `actor_id`, `base_id`, `original_ref_id`, `unique_id`, `equipped`, `actor_is_player` |
| `actor_death` | `actor_id`, `killer_id`, `dead` (`False` — начало умирания, `True` — смерть), `actor_is_player`, `killer_is_player` |
| `container_changed` | `old_container_id`, `new_container_id`, `item_id`, `count`, `unique_id`, `involves_player` |
| `magic_effect_apply` | `target_id`, `caster_id`, `effect_id`, `target_is_player`, `caster_is_player` |
| `spell_cast` | заклинание сотворено: `caster_id`, `spell_id`, `caster_is_player` |
| `cell_attach_detach` | `ref_id`, `attached` |
| `menu_open_close` | `menu_name`, `opening`, `game_paused` |
| `mod_event` | `event_name`, `str_arg`, `num_arg`, `sender_form_id` |
| `actor_activate` | `target_id`, `activator_id`, `target_is_player`, `activator_is_player` |
| `quest_stage` | `quest_id`, `stage`, `item_index` |
| `lock_changed` | `ref_id` |
| `object_loaded` | `ref_id`, `loaded` |
| `fast_travel_end` | `hours_elapsed` |
| `actor_action` | `actor_id`, `source_id`, `action_type`, `action_name` (`weapon_swing`, `spell_cast`, `spell_fire`, `voice_cast`, `voice_fire`, `bow_draw`, `bow_release`, `begin_draw`, `end_draw`, `begin_sheathe`, `end_sheathe`), `slot`, `actor_is_player` |
| `crosshair_ref` | `ref_id`, `has_ref`, `name`, `is_actor` |
| `camera_state` | `old_state`, `new_state` |
| `projectile_impact` | кадр первого попадания заряда: `ref_id`, `base_id`, `shooter_id`, `shooter_is_player`, `kind` (`arrow`, `missile`, `grenade`, `beam`, `flame`, `cone`, `barrier`), `origin`, `prev_pos`, `pos`, `velocity` (`{x,y,z}`), `living_time`, `impact_pos`, `impact_ref_id` (0 = земля/статика). У травы и крон нет коллизии: проверяйте отрезок `prev_pos -> impact_pos` сами |
| `anim:…`, `animcmd:…` | события и команды анимаций: `actor_id`, `event`, `payload`, `actor_is_player`; у команд ещё `command`, `args`. Подписка — через `on_animation_event` и `on_animation_command` |
| `npc_travel_end` | поход `travel_to` или `use_furniture` закончен: `actor_id`, `result`, `arrived`, `destination_id` (0 для точки), `seconds`, `pos` (`{x,y,z}`), `owner` (id модуля) |
| `npc_turn_end` | поворот `turn_to` закончен: `actor_id`, `result`, `degrees_left`, `owner` |
| `npc_borrowed`, `npc_returned` | модуль занял NPC через `borrow_npcs` или вернул: `actor_id`, `owner` |
| `furniture_use` | сел, лёг, встал, начал работать: `actor_id`, `furniture_id`, `entered`, `actor_is_player` |
| `location_changed` | NPC или игрок перешёл в другое место: `actor_id`, `old_location_id`, `new_location_id`, `name`, `actor_is_player` |
| `player_cell` | игрок вошёл в ячейку или вышел: `cell_id`, `entered` |
| `weather_changed` | `weather_id`, `old_weather_id`, `kind` (`snow`, `rain`, `cloudy`, `clear`) |
| `open_close` | дверь или сундук: `ref_id`, `actor_id`, `opened`, `actor_is_player` |
| `object_grabbed` | игрок схватил предмет или отпустил: `ref_id`, `grabbed`. Предмет, застрявший в самом персонаже, даёт пары «схватил-отпустил» много раз в секунду |
| `npc_line` | NPC рядом начал или закончил реплику игры: `actor_id`, `info_id`, `started` |
| `player_wrote` | игрок написал ИИ-помощнику в окне внутри игры: `number`, `text`, `time`. Только для чтения: скрипт, пославший такое событие, ничего ИИ не напишет. Приходит, когда строка отправлена, а не когда ИИ её прочитал |
| `sleep_end`, `wait_end` | `interrupted` |
| `bleedout` | упал на колено: `actor_id`, `actor_is_player` |
| `tracked_stat` | статистика игры изменилась, например «Items Stolen», «Locks Picked»: `stat`, `value` |
| `level_up`, `skill_up` | `level` (приходит, когда открылось меню нового уровня, а не от консольной `advlevel`); `skill` (`OneHanded`, одинаково на всех языках), `name` (на языке игры), `skill_code`; за раз может прийти много |
| `location_discovered` | место открыто на карте: `name`, `world` |
| `item_crafted`, `item_harvested` | `item_id`; `item_id`, `actor_id`, `actor_is_player` |
| `book_read`, `player_shout` | `book_id`, `teaches`; `shout_id` |
| `critical_hit`, `disarmed`, `soul_trapped` | `actor_id`, `weapon_id`, `sneak`; `actor_id`, `target_id` |
| `question_answered` | игрок нажал кнопку в окне `spf.ask`: `question_id`, `button` |
| `screenshot_saved` | снимок готов или не удался: `name`, `ok`, `path`, `width`, `height`, `error`, у плёнки ещё `times` (проще: `await spf.take_screenshot()`) |
| `projectile_expired` | заряд исчез без попадания; те же поля без `impact_*` |
| `pre_health_damage` | `target_id`, `attacker_id`, `target_is_player`, `attacker_is_player`, `original_damage`, `final_damage`, `cancelled`, `matched_rules` |
| `key_down` | `vk`, `scan_code`, `key`, `shift`, `ctrl`, `alt` |
| `papyrus:<событие>` | `event`, `broadcast`, `vm_handle`, `form_id`, `args_available`, `args` |
| `ui_action` | события виджетов (удобнее через `on_ui_action`) |
| `game_pre_load`, `game_loaded` (`success`), `new_game`, `game_saving`, `data_loaded` | см. [раздел 3](#3-жизненный-цикл-модуля-и-игры) |
| `forms_restored` | `applied`, `failed`, `clones` |
| свои события | что передали в `emit_event` или `SPF_Bridge.EmitEvent` |

---

## 27. Настройки INI

Файл: `Data/SKSE/Plugins/SkyrimPythonFramework.ini`.

| Секция / ключ | По умолчанию | Описание |
|---|---|---|
| `[Runtime] enabled` | `true` | Включить SPF. |
| `python_home` | пусто | Путь к интерпретатору. Пусто — встроенный. Относительный путь ищется от папки игры, затем от `Data`. |
| `scripts_dir` | пусто | Папка модулей. Пусто — `Data/PythonScripts`. Относительный путь считается от `Data`. |
| `hot_reload` | `true` | Горячая перезагрузка. |
| `debounce_ms` | `3000` | Сколько файл должен не меняться, прежде чем модуль перезагрузится (500–10000). |
| `write_bytecode` | `false` | Писать `__pycache__`. |
| `combat_hook_enabled` | `true` | Перехват урона (правила урона, `pre_health_damage`). |
| `[Forms] persistent_clones` | `true` | Экспериментально: клоны переживают перезапуск игры. |
| `[Performance] game_thread_budget_us` | `1500` | Бюджет кадра на задачи Python. |
| `sync_query_timeout_ms` | `750` | Таймаут синхронного чтения. |
| `max_event_queue` / `max_task_queue` | `2048` / `1024` | Размеры очередей. |
| `event_batch_size` | `64` | Событий за один проход. |
| `[Security] default_trust_level` | `standard` | Уровень для манифестов без явного значения. |
| `trusted_modules` | пусто | Модули, которым разрешён `trusted` (через запятую). |
| `handler_timeout_ms` | `2000` | Лимит watchdog; `0` — выключен. |
| `quarantine_error_streak` | `10` | Ошибок подряд до карантина; `0` — никогда. |
| `quarantine_timeouts` | `3` | Таймаутов до карантина; `0` — никогда. |
| `log_level` | `info` | `trace`, `debug`, `info`, `warn`, `error`. |
| `[UI] enabled` | `true` | Control Center и оверлей. |
| `toggle_vk`, `toggle_shift`, `toggle_ctrl`, `toggle_alt` | `116` (F5), Shift | Клавиша Control Center. |
| `scale` | `1.0` | Масштаб интерфейса. |

---

## Примеры

В архиве мода скриптов нет. Примеры лежат в [репозитории](https://github.com/Alhimik198/SkyrimPythonFramework), папку примера скопируйте в `Data/PythonScripts`. Начните с `examples/auto_heal` (события, таймеры, настройки) и `examples/starter_spells` (вещи один раз на сохранение). Остальные для разработчиков:
- `python/examples/`: `hello_player`, `come_here`, `half_health_test`, `scared_of_shootings`, `last_stand_mechanic`, `combat_ward_mechanic`, `hud_mcm_behavior_demo`;
- `examples/`: `arena_trial`, `python_blacksmith`, `papyrus_event_spy`, `watchdog_test`, `clone_lab`.
