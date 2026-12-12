# Отчёт аудита совместимости `SkyrimPythonFramework` с Skyrim AE 1.6.1170 и `dMenu`

> **Статус документа:** только отчёт об исследовании. Исходный код, система сборки и конфигурации проекта не изменялись.  
> **Проверенная версия проекта:** `SkyrimPythonFramework v0.1.3` ([SkyrimPythonFramework.dll](file:///D:/SKSE_dev/SkyrimPythonFramework/build/Release/SkyrimPythonFramework.dll) `614 912` байт; [SkyrimPythonFrameworkCore.dll](file:///D:/SKSE_dev/SkyrimPythonFramework/build/Release/SkyrimPythonFramework/SkyrimPythonFrameworkCore.dll) `3 018 752` байт)  
> **Эталоны бинарной сверки:** `SkyrimSE.exe 1.5.97.0` (`version-1-5-97-0.bin`) и `SkyrimSE.exe 1.6.1170.0` (`versionlib-1-6-1170-0.bin`), `dmenu.dll v1.0.0.0`.

---

## 1. Итоговый вердикт

| Критерий | Статус | Причина |
|---|---|---|
| **Совместимость с Skyrim AE `1.6.1170`** | **ГОТОВ ПО ДВИЖКУ (бинарно подтверждён)** | Проект уже собирается на `CommonLibSSE-NG-alandtse` (`v16.12.0`). `SKSEPlugin_Version` корректно выставлен (`viEx=0x3`, `vi=0x1`). Все хуки, VTABLE-слоты и смещения структур бинарно сверены и совпадают в `1.6.1170`. |
| **Совместимость с `dMenu` (SE `1.5.97` И AE `1.6.1170`)** | **КРИТИЧЕСКИЙ ЛАТЕНТНЫЙ CTD** | В [EventBridge.cpp:500](file:///D:/SKSE_dev/SkyrimPythonFramework/src/Engine/EventBridge.cpp#L500) имеется **точно такой же баг невалидного указателя `a_event->sender`**, как и в `AmbientAwareness`. Как только любой Python-модуль подпишется на событие `"mod_event"`, изменение настроек в `dMenu` вызовет мгновенный CTD. |
| **Конфликт хуков ввода / `WndProc` с `dMenu`** | **Совместимо при текущем порядке инициализации (есть UI-особенности)** | `WndProcHook` ставится лениво после `D3DInitHook`, а `ProcessInputQueueHook` чейнится через `Core::IsRelCallSite`. При одновременном открытии панелей `dMenu` и SPF возможен конфликт курсора/ввода. |

---

## 2. Критический латентный краш с `dMenu` (`src/Engine/EventBridge.cpp:485-504`)

### 2.1. Механика бага в `dmenu.dll` (`v1.0.0.0`)

В `dmenu.dll` при отправке SKSE-события `"dmenu_updateSettings"` (оба сайта: `dmenu.dll+0x34426` и `dmenu.dll+0x44013`) структура `SKSE::ModCallbackEvent` размером 32 байта на стеке обнуляется инструкцией `movdqu xmmword ptr [rsp+0x20], xmm0` — то есть **только первые 16 байт** (`eventName` и `strArg`). Поля `numArg` (`+0x10`) и **`RE::TESForm* sender` (`+0x18`) не инициализируются** и содержат произвольный мусор со стека (например, `0x1AE`).

### 2.2. Уязвимый код в `SkyrimPythonFramework`

В [EventBridge.cpp:485-504](file:///D:/SKSE_dev/SkyrimPythonFramework/src/Engine/EventBridge.cpp#L485-L504):
```cpp
485: RE::BSEventNotifyControl EventBridge::ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*)
486: {
487:     if (!a_event || !IsNativeEventSubscribed(kModEvent)) {
488:         return RE::BSEventNotifyControl::kContinue;
489:     }
490:
491:     PushEvent(EventSnapshot{
492:         "mod_event",
493:         "skse",
494:         0,
495:         0,
496:         nlohmann::json{
497:             { "event_name", std::string(a_event->eventName.c_str()) },
498:             { "str_arg", std::string(a_event->strArg.c_str()) },
499:             { "num_arg", a_event->numArg },
500:             { "sender_form_id", a_event->sender ? a_event->sender->GetFormID() : 0 }
501:         }
502:     });
503:     return RE::BSEventNotifyControl::kContinue;
504: }
```
- Пока ни один Python-скрипт не подписан на `"mod_event"`, `IsNativeEventSubscribed(kModEvent)` возвращает `false`, и краш спит.
- Стоит любому скрипту подписаться на `"mod_event"` (`spf.on("mod_event", ...)`), и при срабатывании `"dmenu_updateSettings"` строка **500** вызовет `a_event->sender->GetFormID()` — чтение `[garbage_sender + 0x14]` (при `sender = 0x1AE` — чтение по `0x1C2`) → мгновенный CTD. Кроме того, при `sender == nullptr` или мусорном `numArg` в `json` попадёт невалидный `float` (если там стековый NaN/Inf, `nlohmann::json` может сериализовать его как `null`).

### 2.3. Варианты решения (рекомендуется унифицированный SEH-хелпер)

- **Вариант A:** Игнорировать `a_event->sender` (и при необходимости санитизировать `numArg` через `std::isfinite`) только для имён событий, начинающихся с `"dmenu_"`. Недостаток: не защищает от других плагинов с аналогичным багом на стеке.
- **Вариант B (унифицированный — рекомендуется):**
  1. Добавить SEH-защищённый валидатор указателя `SafeFormId(const RE::TESForm* a_form)` (по аналогии с уже используемым `SafeRefFormId` строками ниже на L512!):
     - проверка адреса (`reinterpret_cast<std::uintptr_t>(a_form) >= 0x10000` и выравнивание `(addr & 0x7u) == 0`);
     - чтение `formID` внутри `__try / __except (EXCEPTION_EXECUTE_HANDLER)`;
     - контрольная сверка `fid != 0 && RE::TESForm::LookupByID(fid) == a_form`.
  2. Санитизировать `numArg`: `std::isfinite(a_event->numArg) ? a_event->numArg : 0.0f`.
  3. Дополнительно однократно логировать предупреждение в `SkyrimPythonFramework.log`, если событие пришло с невалидным `sender`.

---

## 3. Взаимодействие `ControlCenter` с `dMenu` (`WndProc` и ввод)

1. **`WndProcHook` ([ControlCenter.cpp:808-825, 2247-2309](file:///D:/SKSE_dev/SkyrimPythonFramework/src/UI/ControlCenter.cpp#L808-L825)):**
   - `dmenu.dll` хукает `D3DInit` и ставит свой перехватчик окна через **`SetWindowLongPtrA`** (`dmenu.dll+0x1B035`), а в своём `WndProc` (`+0x1C730`) завершается прямым **`jmp [origWndProc]`** (`+0x1C79E`), не импортируя `CallWindowProcA/W`.
   - `ControlCenter::AttachWindowHook()` вызывает `SetWindowLongPtrW` и `CallWindowProcW` **лениво** внутри `InitImGui()` на первом кадре `Renderer::End` — уже **после** `dmenu`'s `D3DInitHook`. Поэтому цепочка вызовов `SPF(W) -> CallWindowProcW -> Windows thunk -> dmenu(A) -> jmp SkyrimWndProc` безопасна. Переносить `AttachWindowHook()` в `D3DInit` или `kDataLoaded` нельзя.
2. **`ProcessInputQueueHook` ([ControlCenter.cpp:339-364, 2180-2245](file:///D:/SKSE_dev/SkyrimPythonFramework/src/UI/ControlCenter.cpp#L339-L364)):**
   - Защищён проверкой `Core::IsRelCallSite(site)` и логирующей диагностикой `VerifyHooksAtDataLoaded()` (`ControlCenter.cpp:366-409`), поэтому корректно чейнится с хуком `dmenu.dll+0x8F80` на `PollInputDevices+0x7B`.
3. **Потенциальный UI-конфликт:** `dMenu` рисует ImGui напрямую без `RE::IMenu`, поэтому `ControlCenter::HasInteractiveUiOpen()` и `RE::UI` не знают об открытии `dMenu` — при одновременном открытии обоих окон возможен захват курсора/мыши обеими панелями.

---

## 4. Полная таблица бинарной верификации AE `1.6.1170`

| Узел / файл | Релокация / структура | Верификация `1.5.97` vs `1.6.1170` | Статус |
|---|---|---|---|
| Сборка и хедеры | `../donors/CommonLibSSE-NG-alandtse` ([CMakeLists.txt:19](file:///D:/SKSE_dev/SkyrimPythonFramework/CMakeLists.txt#L19), [build.bat:19](file:///D:/SKSE_dev/SkyrimPythonFramework/build.bat#L19)) | `SKSE_SUPPORT_PATCH_SAFETY=OFF`, `COMMONLIB_ENABLE_IPO=OFF`, `SkyrimPythonFramework.dll`: `viEx=0x3`, `vi=0x1`. | **OK** |
| Bootstrap + Core логгер | [BootstrapMain.cpp:56](file:///D:/SKSE_dev/SkyrimPythonFramework/src/Bootstrap/BootstrapMain.cpp#L56), [main.cpp:267](file:///D:/SKSE_dev/SkyrimPythonFramework/src/main.cpp#L267) | Оба используют `SKSE::InitInfo{ .log = false }`, дефолтный `spdlog` не перезатирается. | **OK** |
| `CombatHook.cpp:44-48` | `RE::Character::VTABLE[0]` & `PlayerCharacter::VTABLE[0]`, слот `0x104` (`HandleHealthDamage`) | SE `0x627d50` vs AE `0x6b9950` — идентичные прологи, вызов `[rax+0x4c8]` и регистры `xmm2`. | **OK** |
| `PapyrusEventHook.cpp:49-51` | `VTABLE_BSScript__Internal__VirtualMachine[0]` (`302434` / `252631`), слоты `0x24` (`SendEvent`) и `0x25` (`SendEventAll`) | `0x24`: `0x125a700` SE vs `0x14477f0` AE; `0x25`: `0x125aab0` SE vs `0x1447b40` AE (оба берут замок `[rcx+0x93a0]`). | **OK** |
| `ControlCenter.cpp:319` | `RELOCATION_ID(75461, 77246), 0x9` (`BSGraphics::Renderer::End+0x9`) | SE `0xd6a2b9` (`E8 F2 04 5D 00`) vs AE `0xe44779` (`E8 92 39 6E 00`) — оба `CALL rel32`, проверены `Core::IsRelCallSite`. | **OK** |
| `ControlCenter.cpp:345-346` | `RELOCATION_ID(67315, 68617) + 0x7B` (`PollInputDevices+0x7B`) | SE `0xc1512b` (`E8 D0 0C 00 00`) vs AE `0xcd8fbb` (`E8 40 0E 00 00`) — оба `CALL rel32`. | **OK** |
| `ControlCenter.cpp:796-803` | `cm->GetRuntimeData().enabledControls` & 3-аргументный `ToggleControls` | Использует версионный accessor `SKSE::RUNTIME_SSE_1_6_1130` (`0xE8` / `0x108`). | **OK** |
| `ControlCenter.cpp:811, 831` | `RE::BSGraphics::Renderer::GetRendererDataSingleton()` | Корректный синглтон для `1.6.1130+`. | **OK** |
| `GameApi.cpp:318` | `RELOCATION_ID(56227, 56626)` (`TESObjectREFR::MoveTo`) | SE `0x9ae5c0` vs AE `0xa447f0` — идентичная 6-аргументная сигнатура и пролог. | **OK** |
| `GameApi.cpp:735, 778-783, 985` | `tes->ForEachReferenceInRange`, `CrosshairPickData` (`EXCLUSIVE_SKYRIM_FLAT`), `ActorValueOwner::RestoreActorValue` | Все вызовы компилируются и транслируются корректно через `alandtse`. | **OK** |
| `FormJournal.cpp:177-178` | `GetRuntimeData()` на формах | Версионный доступ. | **OK** |
| `main.cpp:207` | `kPostLoadGame` обработка `a_msg->data` | Безопасное приведение `uintptr_t`, без разыменования `0x1`. | **OK** |

---

## 5. Дополнительные найденные ошибки логики и улучшения (Правило 7)

1. **Двойная прокрутка колеса мыши в ImGui (`src/UI/ControlCenter.cpp:2212-2218` и `2269-2273`):**
   - В `ProcessInputQueueHook::thunk` (строки 2212–2218) события колеса DirectInput (`kWheelUp`/`kWheelDown`) вызывают `self->AddMouseWheel(±1.0f)`.
   - Одновременно в `WndProcHook` (строки 2269–2273) Win32-сообщение `WM_MOUSEWHEEL` **также** вызывает `self->AddMouseWheel(delta)`!
   - В результате при активном DirectInput и Win32 каждое деление колеса прокручивает UI **дважды** (в `X-ray` и `Krypton` `WndProcHook` на `WM_MOUSEWHEEL` просто возвращает `TRUE` без повторного `AddMouseWheel`).
2. **Нет проверки `::IsWindow(hwnd_)` и лимита попыток в `ControlCenter::InitImGui()` (`src/UI/ControlCenter.cpp:827-880`):**
   - Если `ImGui_ImplWin32_Init` или `ImGui_ImplDX11_Init` вернёт `false` (строки 876–879), контекст `imguiContext_` не уничтожается (`ImGui::DestroyContext`), и на каждом следующем кадре `EndFrameHook` будет создавать новый контекст (утечка + риск бесконечных ретраев без флага `imguiFailed_`).
3. **Рассинхрон готовых дистрибутивов в `dist/`:**
   - В `build/Release/SkyrimPythonFramework/SkyrimPythonFrameworkCore.dll` размер составляет `3 018 752` байт, а в `dist/TheElderPythonScrolls-0.1.3/SKSE/Plugins/SkyrimPythonFramework/SkyrimPythonFrameworkCore.dll` — `2 997 248` байт (`SkyrimPythonFramework-0.1.3` — `2 868 736` байт). При тестировании или упаковке важно не взять устаревшую копию из `dist/`.
4. **Двойной вызов `SKSE::Init` при двух DLL:**
   - И `BootstrapMain.cpp:56`, и `main.cpp:267` линкуют CommonLibSSE-NG статически и вызывают `SKSE::Init(...)`. Это не вызывает краш (логирование уже отключено), но заставляет дважды парсить Address Library `.bin` (~50–100 мс на старте).
5. **Отсутствие удобного двойного деплоя SE/AE в `build.bat`:** сейчас задана одна переменная `SPF_DEPLOY_DIR`, можно поддержать `SPF_DEPLOY_DIR_AE` (как в `DeathX`) для синхронного тестирования на `1.5.97` и `1.6.1170`.

---

## 6. Рекомендуемый порядок правок (не применялось)

1. Защитить `EventBridge::ProcessEvent(const SKSE::ModCallbackEvent*)` (`src/Engine/EventBridge.cpp:500`) через SEH-хелпер `SafeFormId(a_event->sender)` + санитизацию `numArg` (устранит `dMenu` CTD).
2. Убрать двойную прокрутку колеса мыши в `ControlCenter::WndProcHook` (`src/UI/ControlCenter.cpp:2269-2273`, возвращать `TRUE` без `AddMouseWheel`, когда DirectInput активен) и добавить `::IsWindow(hwnd_)` + корректную очистку контекста / флаг `imguiFailed_` при ошибке `InitImGui()`.
3. Пересобрать и синхронизировать актуальную `SkyrimPythonFrameworkCore.dll` в `dist/`.
