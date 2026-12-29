# Расширения Papyrus: что взять в скрипты SPF

Моды из этого списка стоят почти у всех, и каждую их функцию можно вызвать из Python. Здесь отобрано полезное для сцен с NPC и для проверок в игре. Остальное находит [поиск](#поиск-по-всем-функциям).

**Проверено в игре** только то, что отмечено знаком ✔. Остальные описания составлены по исходникам `.psc` и вики авторов: перед использованием в скрипте попробуйте функцию через Live Link.

## Поиск по всем функциям

```
python -m tools.gen_papyrus_index --mo2 "X:/LastriumApp/SKYRIM AEGIS/MO2"
python -m tools.gen_papyrus_index --find "headtrack"
python -m tools.gen_papyrus_index --find "бросить предмет на землю"
python -m tools.gen_papyrus_index --find "actor range" --script PO3_SKSEFunctions
```

Первая команда читает исходники включённых модов (около секунды) и нужна один раз, а потом после смены модов. Поиск идёт по именам и комментариям авторов, все слова запроса должны встретиться. Если такого имени нет, показываются десять ближайших по смыслу: можно спрашивать своими словами, по-русски и по-английски. Какие слова считаются близкими, записано в `tools/papyrus_words.py`; не нашлось нужное — допишите туда строку. `--script` без `--find` показывает весь скрипт. Индекс лежит в `build/` и в репозиторий не попадает: в нём чужие тексты.

Чего в индексе нет:

- **UIExtensions**: исходники внутри BSA, и функции там не native. Они описаны [ниже](#uiextensions).
- **Описаний PO3**: в его `.psc` комментариев нет, поэтому поиск видит только имена и аргументы. Описания есть в [вики](https://github.com/powerof3/PapyrusExtenderSSE/wiki).
- **Обёрток**: простые функции на Papyrus, например `MfgConsoleFunc.SetPhoneme`, в индекс не входят, хотя вызвать их тоже можно.

## Как вызывать

```python
po3 = spf.papyrus.script("PO3_SKSEFunctions")       # global-функции
who = await po3.GetActorsInScene(scene_id)          # форму можно передать числом FormID
ids = [a["form_id"] for a in who or [] if a]        # форма приходит словарём, None приходит как None

actor = spf.papyrus.bind(npc_id, "Actor")           # методы: форма и имя скрипта
await actor.SetExpressionModifier(0, 1.0)
```

- Вызов занимает несколько кадров. Для разового действия это незаметно, для каждого тика и циклов по толпе не годится.
- Передавайте все аргументы, даже необязательные. Значения по умолчанию SPF берёт из исходника `.psc`, а его у игрока может не быть. В примерах ниже хвост аргументов бывает опущен для краткости, полный список покажет `--find`.
- Без мода `await` бросит `RuntimeError`. Впишите мод в `uses_mods` манифеста.
- Изменения через Papyrus не возвращаются сами, когда модуль выгружают: в отличие от `spf.npc_control`, отменять их должен скрипт.

## powerofthree's Papyrus Extender

377 функций. Самое богатое расширение: восприятие, сцены, пакеты, поиск вокруг. Скрипт `PO3_SKSEFunctions`.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `PreventActorDetecting` ✔ | NPC слеп и глух | `spf.papyrus.script("PO3_SKSEFunctions").PreventActorDetecting(npc)` | `set_can_detect` |
| `PreventActorDetection` ✔ | актёра не замечает никто | `spf.papyrus.script("PO3_SKSEFunctions").PreventActorDetection(npc)` | `set_can_be_detected` |
| `IsDetectedByAnyone` | замечает ли актёра хоть кто-нибудь | `spf.papyrus.script("PO3_SKSEFunctions").IsDetectedByAnyone(npc)` | по одному: `get_detection_level` |
| `ForceActorDetecting` | NPC всегда замечает свои цели. Отмена: `ResetActorDetecting` | `spf.papyrus.script("PO3_SKSEFunctions").ForceActorDetecting(npc)` | нет |
| `LaunchArrow` ✔ | выстрел без лука и жеста | `spf.papyrus.script("PO3_SKSEFunctions").LaunchArrow(npc, ammo, bow)` | `launch_arrow` |
| `IsActorInScene`, `GetActorsInScene` | кто занят в сцене игры | `spf.papyrus.script("PO3_SKSEFunctions").IsActorInScene(scene, npc)` | частично: `get_npc_ai_state(npc).scene_id` |
| `IsVIP` | NPC нужен заданию: не трогать | `spf.papyrus.script("PO3_SKSEFunctions").IsVIP(npc)` | нет |
| `GetRefAliases` | в каких ролях заданий занят NPC | `spf.papyrus.script("PO3_SKSEFunctions").GetRefAliases(npc)` | нет |
| `GetPlayerFollowers` | все, кто сейчас идёт за игроком | `spf.papyrus.script("PO3_SKSEFunctions").GetPlayerFollowers()` | частично: `get_actor(npc).is_player_teammate` |
| `SetLinkedRef` | привязывает NPC к объекту, как в Creation Kit. Пакеты с такой связью поведут его туда; `None` отвязывает | `spf.papyrus.script("PO3_SKSEFunctions").SetLinkedRef(npc, chair, keyword)` | нет, только чтение: `get_ref_details` |
| `GetPackageIdles`, `AddPackageIdle` | какие жесты делает пакет, и добавить свой; убрать обратно: `RemovePackageIdle`. Меняется сам пакет, то есть все, у кого он есть | `spf.papyrus.script("PO3_SKSEFunctions").GetPackageIdles(package)` | нет |
| `FreezeActor` | `0`: замереть на месте, `1`: упасть окоченевшим | `spf.papyrus.script("PO3_SKSEFunctions").FreezeActor(npc, 0, True)` | частично: `enable_ai`, `knock_paralyze` |
| `GetSurfaceMaterialType` | из чего земля в точке: снег, трава, камень | `spf.papyrus.script("PO3_SKSEFunctions").GetSurfaceMaterialType(x, y, z)` | нет |
| `GetWindSpeedAsInt` | сила ветра погоды, 0–255 | `spf.papyrus.script("PO3_SKSEFunctions").GetWindSpeedAsInt(weather)` | нет |
| `GetTimeDead` | сколько NPC мёртв; у живого 0 | `spf.papyrus.script("PO3_SKSEFunctions").GetTimeDead(npc)` | нет |
| `ToggleChildNode` | прячет часть модели по имени узла | `spf.papyrus.script("PO3_SKSEFunctions").ToggleChildNode(npc, "Quiver", True)` | нет |

`EvaluateConditionList` обёрнута в `conditions_met`. В вики сказано про заклинания, зелья, зачарования и эффекты. Для анимации (idle) её пробовали один раз и получили `False`, так что работает ли она на них, пока неизвестно.

События (`PO3_Events_Form`) регистрируют форму со скриптом-приёмником, из Python это неудобно. Почти все они уже есть в SPF: `critical_hit`, `item_crafted`, `furniture_use`, `weather_changed`, `soul_trapped` и другие.

## SKSE

В индексе лежат исходники SKSE вместе с функциями самой игры, поэтому установка нужна только одна, SKSE. Скрипты `Actor`, `ObjectReference`, `Game`, `NetImmerse` и другие.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `Actor.SetExpressionModifier` | брови, веки, взгляд, прищур, а также наклон и поворот головы (14–16). Номер части 0–16, сила 0–1 | `spf.papyrus.bind(npc, "Actor").SetExpressionModifier(12, 0.8)` | нет: `set_expression` меняет настроение целиком |
| `Actor.SetExpressionPhoneme` | форма рта, 16 звуков | `spf.papyrus.bind(npc, "Actor").SetExpressionPhoneme(1, 0.6)` | нет |
| `Actor.ResetExpressionOverrides` | вернуть лицо в покой | `spf.papyrus.bind(npc, "Actor").ResetExpressionOverrides()` | частично: `clear_expression_override` |
| `ObjectReference.GetCurrentScene` | сцена, в которой занят NPC, или `None` | `spf.papyrus.bind(npc, "ObjectReference").GetCurrentScene()` | `get_npc_ai_state(npc).scene_id` |
| `ObjectReference.IsFurnitureInUse` | занято ли место; без аргумента считает и тех, кто к нему ещё идёт | `spf.papyrus.bind(chair, "ObjectReference").IsFurnitureInUse(False)` | частично: `get_actor_extended(npc).occupied_furniture_ref_id` |
| `ObjectReference.PlaySyncedAnimationSS` | одна анимация на двоих: объятия, рукопожатие | `spf.papyrus.bind(npc, "ObjectReference").PlaySyncedAnimationSS(event1, other, event2)` | частично: `play_idle(npc, idle, target)` |
| `ObjectReference.GetOpenState`, `SetOpen` | дверь открыта (1) или закрыта (3); открыть без NPC | `spf.papyrus.bind(door, "ObjectReference").SetOpen(True)` | частично: событие `open_close`, `activate_ref` |
| `ObjectReference.DropObject` | NPC бросает вещь на землю | `spf.papyrus.bind(npc, "ObjectReference").DropObject(item, 1)` | только игрок: `player.drop` |
| `Actor.GetLightLevel` | насколько NPC освещён | `spf.papyrus.bind(npc, "Actor").GetLightLevel()` | нет |
| `Actor.GetWarmthRating` | насколько тепло одет | `spf.papyrus.bind(npc, "Actor").GetWarmthRating()` | нет |
| `Actor.ShowGiftMenu` | окно подарка; возвращает число | `spf.papyrus.bind(npc, "Actor").ShowGiftMenu(True)` | нет |
| `Actor.SetNotShowOnStealthMeter` | NPC не влияет на «глаз» скрытности, если не враждебен | `spf.papyrus.bind(npc, "Actor").SetNotShowOnStealthMeter(True)` | нет |
| `Game.FadeOutGame` | затемнение для перехода в сцене | `spf.papyrus.script("Game").FadeOutGame(True, True, 0.0, 1.0)` | нет |
| `NetImmerse.SetNodeScale` | размер части тела или предмета | `spf.papyrus.script("NetImmerse").SetNodeScale(npc, "NPC Head [Head]", 1.2, False)` | нет |

`Actor.PathToReference` держит вызов до конца пути: берите `travel_to`. Вместо `Input.TapKey` берите `player.press`, вместо чтения и записи меню через `UI` — `player.get_menu_value` и `set_menu_value`.

## PapyrusUtil

Хранилище, общее для всех модов, пакеты поверх распорядка и мелочи. Скрипты `StorageUtil`, `JsonUtil`, `ActorUtil`, `MiscUtil`.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `StorageUtil.GetIntValue`, `SetIntValue` | значение на форме, видное другим модам. Запись нуля удаляет ключ | `spf.papyrus.script("StorageUtil").SetIntValue(npc, "mymod.seen", 1)` | своё хранилище: `get_save_storage` |
| `StorageUtil.FormListAdd`, `FormListToArray` | список форм на форме | `spf.papyrus.script("StorageUtil").FormListToArray(npc, "mymod.friends")` | то же |
| `JsonUtil.GetPathStringValue` | чтение JSON настроек чужого мода | `spf.papyrus.script("JsonUtil").GetPathStringValue("mod.json", ".name", "")` | в Python есть `json` |
| `ActorUtil.AddPackageOverride` | пакет поверх распорядка с приоритетом 0–100. **Остаётся в сохранении** | `spf.papyrus.script("ActorUtil").AddPackageOverride(npc, package, 30, 0)` | `override_package`, возвращает сам |
| `ActorUtil.CountPackageOverride` | не держит ли NPC другой мод | `spf.papyrus.script("ActorUtil").CountPackageOverride(npc)` | нет |
| `MiscUtil.ScanCellNPCsByFaction` | NPC фракции вокруг | `spf.papyrus.script("MiscUtil").ScanCellNPCsByFaction(faction, npc, 1500.0)` | `get_references_in_range` и `get_faction_rank` |
| `MiscUtil.ToggleFreeCamera` | свободная камера, удобна для снимков сцен | `spf.papyrus.script("MiscUtil").ToggleFreeCamera(False)` | нет |

Не работают в Special Edition, так пишет сам автор: `MiscUtil.SetMenus` и весь `ObjectUtil` (замена анимаций).

## JContainers

Словари и списки JSON для Papyrus. В Python всё это есть, поэтому нужны они в одном случае: прочитать данные мода, который хранит их здесь.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `JDB.solveStr`, `solveInt`, `solveFlt`, `solveForm` | значение из общей базы по пути | `spf.papyrus.script("JDB").solveInt(".mod.level", 0)` | своё: `get_save_storage` |
| `JDB.hasPath` | есть ли такой путь | `spf.papyrus.script("JDB").hasPath(".mod.level")` | нет |
| `JFormDB.solveInt`, `solveStr` | значение, которое мод хранит на форме | `spf.papyrus.script("JFormDB").solveInt(npc, ".mod.mood", 0)` | нет |
| `JFormDB.solveIntSetter` | записать туда же. `True` создаёт путь | `spf.papyrus.script("JFormDB").solveIntSetter(npc, ".mod.mood", 3, True)` | нет |
| `JValue.readFromFile` | загрузить JSON в базу; возвращает номер объекта | `spf.papyrus.script("JValue").readFromFile("Data/mod.json")` | в Python есть `json` |

Объекты живут недолго, если их не удержать (`JValue.retain`), и без `release` остаются в памяти. Не держите номера объектов в скрипте.

## ConsoleUtil

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `ExecuteCommand` ✔ | команда консоли | `spf.papyrus.script("ConsoleUtil").ExecuteCommand("qqq")` | `run_console` |
| `ReadMessage` | последняя строка консоли: ответ команды | `spf.papyrus.script("ConsoleUtil").ReadMessage()` | нет |
| `SetSelectedReference` | цель следующей команды | `spf.papyrus.script("ConsoleUtil").SetSelectedReference(npc)` | `run_console(команда, npc)` |
| `GetSelectedReference` | кого игрок выбрал в консоли | `spf.papyrus.script("ConsoleUtil").GetSelectedReference()` | нет |
| `PrintMessage` | строка в консоль | `spf.papyrus.script("ConsoleUtil").PrintMessage("готово")` | `print_console` |

Для `coc` бери только `spf.run_console("coc ...")`: через `ExecuteCommand` игра вылетает при возвращении в ячейку (SkyrimSE+14DF6EB).

`ReadMessage` полезен для проверок: `run_console` не знает, поняла ли игра команду, а здесь виден её ответ.

## UIExtensions

Готовые окна. Окно получают через `GetMenu`, заполняют, открывают и ждут результат: `OpenMenu` отвечает, когда игрок закрыл окно.

```python
form = await spf.papyrus.script("UIExtensions").GetMenu("UIWheelMenu", True)
wheel = spf.papyrus.bind(form["form_id"], "UIWheelMenu")
for i, text in enumerate(("Садись", "Иди за мной")):
    await wheel.SetPropertyIndexString("optionLabelText", i, text)
    await wheel.SetPropertyIndexBool("optionEnabled", i, True)
await wheel.OpenMenu(npc, None)
picked = await wheel.GetResultInt()
```

Имена свойств взяты из исходника, в игре колесо не проверено. Ответ `255` значит, что окно не открылось.

| Окно | Что даёт | В SPF уже есть |
|---|---|---|
| `UIListMenu` ✔ | список с прокруткой, место в нём на 128 строк. `choose` делит длинный список на страницы | `choose` |
| `UITextEntryMenu` ✔ | строка ввода | `ask_text` |
| `UIWheelMenu` | колесо быстрых приказов, до 8 | нет |
| `UISelectionMenu` | выбор актёров из списка | нет |
| `UIStatsMenu` | характеристики NPC | нет |

Для короткого вопроса мод не нужен: есть `spf.ask`.

## MfgFix

Мимика через `MfgConsoleFunc`. Сила здесь целым числом 0–100, а не 0–1.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `SetPhonemeModifier` | режим `0` рот, `1` брови и веки; `-1` сбросить то и другое | `spf.papyrus.script("MfgConsoleFunc").SetPhonemeModifier(npc, 1, 12, 80)` | нет |
| `GetPhonemeModifier` | прочитать; режим `2` сила настроения, `3` какое оно | `spf.papyrus.script("MfgConsoleFunc").GetPhonemeModifier(npc, 3, 0)` | нет |

Полезных здесь всего две, остальное в моде относится к его настройкам. Читать лицо умеет только он: в SKSE есть только запись.

## Immersive Equipment Displays

Вешает любую модель на узел скелета: кружка в руке, корзина, узелок за спиной. Анимация не нужна, вещь в инвентарь не кладётся.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `CreateItemActor` | повесить вещь на узел | `spf.papyrus.script("IED").CreateItemActor(npc, "MyMod.esp", "mug", False, mug, False, "WEAPON")` | нет |
| `SetItemPositionActor` | сдвиг, три числа | `spf.papyrus.script("IED").SetItemPositionActor(npc, "MyMod.esp", "mug", False, [0.0, 2.0, 1.0])` | нет |
| `SetItemRotationActor` | поворот | `spf.papyrus.script("IED").SetItemRotationActor(npc, "MyMod.esp", "mug", False, [0.0, 0.0, 90.0])` | нет |
| `SetItemScaleActor` | размер | `spf.papyrus.script("IED").SetItemScaleActor(npc, "MyMod.esp", "mug", False, 0.8)` | нет |
| `SetItemEnabledActor` | спрятать и показать | `spf.papyrus.script("IED").SetItemEnabledActor(npc, "MyMod.esp", "mug", False, False)` | нет |
| `DeleteItemActor` | убрать одну вещь | `spf.papyrus.script("IED").DeleteItemActor(npc, "MyMod.esp", "mug")` | нет |
| `DeleteAll` | убрать всё своё сразу | `spf.papyrus.script("IED").DeleteAll("MyMod.esp")` | нет |

- Нужен **загруженный плагин**, на имя которого записаны вещи. Имя основной игры и дополнений нельзя. У скрипта без ESP это главное препятствие.
- Вещи **остаются в сохранении**: убирайте их в `on_unload` и при загрузке.
- Четвёртый аргумент задаёт, для женской модели настройка или для мужской.

## CBPC

Физика тела и волос. Для сцен почти не нужна, пригодится, когда физика мешает жесту или снимку.

| Функция | Что даёт | Пример | В SPF уже есть |
|---|---|---|---|
| `StopPhysics`, `StartPhysics` | остановить и вернуть физику узла | `spf.papyrus.script("CBPCPluginScript").StopPhysics(npc, node)` | нет |
| `AttachColliderSphere`, `DetachCollider` | шар столкновений на узле, например на ладони | `spf.papyrus.script("CBPCPluginScript").AttachColliderSphere(npc, node, [0.0, 0.0, 0.0], 3.0, 1.0, 0, False)` | нет |
| `ReloadConfig` | перечитать настройки мода | `spf.papyrus.script("CBPCPluginScript").ReloadConfig()` | нет |

## Что звать напрямую

Редкие действия, для которых несколько кадров ничего не значат и обёртка в SPF не нужна:

- `FadeOutGame`, `ShowGiftMenu`, `PlaySyncedAnimationSS`, `ToggleFreeCamera`
- `ReadMessage` в проверках
- вещи IED: ставятся один раз на сцену
- `SetLinkedRef` перед своим пакетом
- `JDB` и `StorageUtil`, если нужны данные другого мода

## Что перенести в SPF

Это спрашивают часто или сразу про многих, и ждать Papyrus каждый раз дорого. Все пункты движок умеет сам, писать нужно по нему, а не по коду PO3 (GPL-3).

| Что | Зачем | Чем заменить сейчас |
|---|---|---|
| **Нужен ли NPC заданию**: его роли | проверка перед каждым `borrow_npcs`. Сцену он уже проверяет сам (`scene_id`), роль в задании — нет | `IsVIP`, `GetRefAliases` |
| **Мимика по частям**: брови, веки, рот | меняется по нескольку раз в секунду: прищур, моргание, речь | `SetExpressionModifier`, `SetExpressionPhoneme` |
| **Занято ли место** | выбор стула перебирает всю мебель зала | `IsFurnitureInUse` |
| **Освещённость и тепло одежды** | `cold_folk` и сцены в темноте опрашивают всех вокруг | `GetLightLevel`, `GetWarmthRating` |
| **Земля под точкой и ветер** | следы, шаги, реакция на непогоду | `GetSurfaceMaterialType`, `GetWindSpeedAsInt` |

Первыми стоит взять роли в заданиях и мимику: первая бережёт задания игрока, вторая видна в каждой сцене.
