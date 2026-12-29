# Papyrus и SPF: необходимый минимум

*[English version](PAPYRUS_EN.md)*

**Мод можно целиком написать на Python и не касаться Papyrus.** Эта страница нужна в двух случаях:

- скрипту на Python понадобилась функция, которая есть только в Papyrus или в чужом моде ([Python вызывает Papyrus](#python-вызывает-papyrus));
- у вас есть мод на Papyrus, а сложную часть хочется сделать на Python ([Papyrus вызывает Python](#papyrus-вызывает-python)).

## Python вызывает Papyrus

Компилировать ничего не нужно. Любую функцию, загруженную в игре, можно вызвать по имени её скрипта:

```python
import spf


@spf.on("game_loaded")
async def demo(_ev: spf.EventContext) -> None:
    # глобальная функция: Utility.RandomInt(1, 100)
    number = await spf.papyrus.script("Utility").RandomInt(1, 100)

    # функция объекта: FormID и тип скрипта
    player = spf.papyrus.bind(spf.PLAYER_FORM_ID, "Actor")
    level = await player.GetLevel()

    spf.show_notification(f"Уровень {level}, случайное число: {number}")
```

- Ответ приходит через несколько кадров, поэтому его ждут через `await` внутри `async`-функции.
- Передавайте все аргументы, даже необязательные: значения по умолчанию есть только в исходниках `.psc`, а у игрока их может не быть.
- Функции расширений (Papyrus Extender от powerofthree, PapyrusUtil и других) вызываются так же. Если мода нет, `await` бросит ошибку. Впишите мод в `uses_mods` манифеста.
- Что вообще есть: `spf.papyrus.describe("Utility")` перечислит функции скрипта. В Control Center (`Shift+F5`) на вкладке для разработчиков есть Papyrus Explorer.

Python может и слышать события Papyrus, например `OnActivate`: см. раздел 17 [руководства](SCRIPTING_GUIDE.md).

## Papyrus вызывает Python

### 1. Сторона Python

`Data/PythonScripts/my_mod/main.py`, рядом `spf_module.json` с `"id": "my_mod"`:

```python
import spf


@spf.papyrus_callable()  # в Papyrus это "my_mod.price"
def price(level: int, is_friend: bool) -> int:
    return level * (5 if is_friend else 10)
```

### 2. Сторона Papyrus

`Data/Source/Scripts/MyModLever.psc`:

```papyrus
Scriptname MyModLever extends ObjectReference

Event OnActivate(ObjectReference akActionRef)
    If !SPF_Bridge.IsRuntimeReady()
        Return    ; Python не запущен
    EndIf
    Int level = Game.GetPlayer().GetLevel()
    Int gold = SPF_Bridge.CallPythonInt("my_mod.price", "[" + level + ", true]")
    Debug.Notification("The price: " + gold)
EndEvent
```

- Аргументы передаются одной строкой со списком JSON. `true` и `false` пишутся с маленькой буквы, форма передаётся числом: `akActionRef.GetFormID()`.
- Скрипт ждёт ответа, как в `Utility.Wait`.
- Берите функцию под нужный тип: `CallPythonInt`, `CallPythonFloat`, `CallPythonBool`, `CallPythonString`, `CallPythonForm`. `CallPython` возвращает JSON.
- Если функции нет или в ней ошибка, придёт пустое значение (`0`, `False`, `""`, `None`), а не сбой.
- Если ответ не нужен, отправьте событие: `SPF_Bridge.EmitEvent("my_mod_lever", "{\"pulled\": true}")`. В Python его ловит `@spf.on("my_mod_lever")`.

### 3. Компиляция

Нужен **Creation Kit** (бесплатно в Steam): с ним идут компилятор и исходники игры. Если в `Data\Source\Scripts` нет `Actor.psc`, распакуйте `Data\Scripts.zip` в `Data`. `SPF_Bridge.psc` лежит в моде SPF, в папке `Source\Scripts`.

Выполните в папке игры, указав в `$spf` свой путь к моду SPF:

```powershell
$spf = "C:\MO2\mods\TheElderPythonScrolls\Source\Scripts"
& ".\Papyrus Compiler\PapyrusCompiler.exe" "MyModLever.psc" -f="TESV_Papyrus_Flags.flg" -i="Data\Source\Scripts;$spf" -o="Data\Scripts"
```

Получится `Data\Scripts\MyModLever.pex`. Игрокам нужен `.pex`, а `.psc` пригодится авторам.

### 4. Привязка

Скомпилированный скрипт ничего не делает, пока его не привязали к предмету, квесту или эффекту в Creation Kit: для этого и нужен плагин (`.esp`). Если плагин вам не нужен, сделайте то же на Python: `@spf.on("actor_activate")` слышит активации без всякого плагина.

## Не работает?

| Что видно | Что делать |
|---|---|
| `unable to locate script SPF_Bridge` | после `-i=` нет папки с `SPF_Bridge.psc` |
| `Cannot open store for class "SPF_Bridge"` в логе Papyrus | SPF выключен: его `SPF_Bridge.pex` нет в игре |
| Вызов всегда возвращает `0` или `""` | проверьте имя (`<id модуля>.<функция>`) и включён ли модуль, затем загляните в `SkyrimPythonFramework.log` |
| Работает только у вас | укажите SPF и другие моды в требованиях на странице своего мода |

Как мост устроен внутри: [PAPYRUS_INTEGRATION.md](https://github.com/Alhimik198/SkyrimPythonFramework/blob/master/docs/PAPYRUS_INTEGRATION.md).
