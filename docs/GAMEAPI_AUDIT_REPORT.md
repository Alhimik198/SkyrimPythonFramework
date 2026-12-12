# Отчёт аудита `GameApi` / `GameApiAi` / `FormJournal` / `GameThreadDispatcher`

Аудит проведён для проекта **The Elder Python Scrolls** (`SkyrimPythonFramework`) на базе бинарного разбора `SkyrimSE.exe` (1.5.97) и исходников `CommonLibSSE-NG` (SE 1.5.97 + AE 1.6.x) / `po3_PapyrusExtenderSSE`.  
Дата: 2026-12-09. Все исправления зафиксированы в ветке `master` (`a5f2732`..`68db72d`), без `git push` и без деплоя в `X:\LastriumApp`.

---

## Полная таблица аудита мутирующих функций

| Функция | Что делала до правки | Как должно (Papyrus / SKSE / PO3) | Риск | Фикс и статус |
| :--- | :--- | :--- | :--- | :--- |
| `ModActorValue` | Вызывала `owner->ModActorValue(kTemporary, av, amount)` на игровом потоке ([src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp)) | Papyrus `Actor.ModActorValue` (`0x94B7C0`) меняет `kPermanent` (`edx = 0`) | **крит** | Заменён `kTemporary` на `kPermanent` *(исправлено)* |
| `AddItem` / `RemoveItem` | Игнорировала `a_silent`, не проверяла `IsInventoryObject()`, сыро добавляла `LVLI` и не раскрывала `BGSListForm` | Papyrus (`0x9A40F8`, `0x9AF7E1`): HUD-уведомление игроку при `!silent` (`sAddItemtoInventory`/`sRemoveItemfromInventory`), проверка `IsInventoryObject()`, ролл `TESLevItem` (`CalculateCurrentFormList`), обход `BGSListForm`, обрезка удаления по факту наличия | **крит** | Хелперы `NotifyPlayerInventoryChange`, `AddBoundOrLeveledItem`, `RemoveBoundOrListItem` *(исправлено)* |
| `SetPosition` / `SetAngle` / `MoveTo` | `SetAngle` звал сырой `refr->SetAngle` (без обновления 3D/Havok/камеры); `MoveTo` делал раздельно `MoveTo` + `SetPosition`; не было `CanBeMoved()` | Papyrus (`0x991630`, `0x9918E0`, `0x990430`): единый атомарный `TESObjectREFR::MoveTo_Impl` + `CanBeMoved()` + отказ на мёртвом игроке | **крит** | Хелперы `CanMoveReference` + `MoveRefToImpl` (`RELOCATION_ID(56227, 56626)`); радианы в `SetAngle` сохранены *(исправлено)* |
| `SetEssential` / `SetProtected` | Не было взаимоисключения флагов; мутировала общий `TESNPC` даже для неуникальных рефов; правила биты мимо `SetFlagBit` | Papyrus (`0x98C1A0`, `0x98C210`): взаимоисключение битов, `TESActorBaseData::SetFlagBit(..., true)`, обновление общего `TESNPC` только для `IsUnique()` или прямого `TESNPC` | **крит** | Единый хелпер `ApplyActorProtectionFlag` *(исправлено)* |
| `AddPerk` / `RemovePerk` | Вызывала `actor->AddPerk/RemovePerk`, которые у `Character` (`0x5F9DF0`/`0x5F9E00`) являются пустыми `ret 0` заглушками | Для игрока — `PlayerCharacter::AddPerk/RemovePerk`; для NPC (как в `po3_PapyrusExtender`) — `TESNPC::AddPerk/RemovePerk` + `ApplyPerkEntry/RemovePerkEntry` + `OnArmorActorValueChanged` + сброс кэша веса | **крит** | Ветка для `!actor->IsPlayerRef()` через `TESNPC` и обход `perkEntries` *(исправлено)* |
| `UnlockWord` | Вызывала только `actor->UnlockWord(word)` (no-op для NPC; слово не помечалось изученным, крики не добавлялись) | Papyrus `Game.UnlockWord` (`0x973B10`): только игрок + `UnlockWord` + `word->SetPlayerKnows(true)` + `AddShout` для связанных криков | **крит** | Проверка `IsPlayerRef()`, `SetPlayerKnows(true)` и добавление подходящих `TESShout` *(исправлено)* |
| `PlaySound` | При `actor_id == 0` передавала `a_soundFormId` в `BSAudioManager::Play`, работающий только с `BGSSoundDescriptorForm` (`SNDR`) и игнорирующий `TESSound` (`SOUN`) | Принимать и `TESSound` (через `snd->descriptor`), и `BGSSoundDescriptorForm` | **крит** | Разрешение `TESSound::descriptor` при `actor_id == 0` *(исправлено)* |
| `SetDontMove` | Ставила только `boolFlags::kMovementBlocked` + `StopMoving(0.0f)` без смены `lifeState` | Papyrus `Actor.SetDontMove` (`0x94CF50 -> 0x5E3330`): `SetLifeState(kRestrained)` + `StopMoving(1.0f)` и возврат `kAlive` | **крит** | Сохранить `kMovementBlocked` + переключать `kRestrained`/`kAlive` и `StopMoving(1.0f)` для живых NPC *(исправлено)* |
| `SetPlayerTeammate` | Меняла только `boolBits::kPlayerTeammate` без счётчика напарников игрока | Ваниль (`0x5FA750`): обновление `PlayerCharacter::teammateCount` при смене состояния | **крит** | Инкремент/декремент `player->GetInfoRuntimeData().teammateCount` при реальном изменении бита *(исправлено)* |
| `SetAlpha` | Вызывала сырой `actor->SetAlpha(clamped)` без `HighProcessData::unk2C8` (`scriptAlpha`) — движок сразу сбрасывал альфу | Papyrus `Actor.SetAlpha` (`0x94C660`): `high->unk2C8 = clamped + 2.0f` + `actor->UpdateAlpha()` | **крит** | Запись `unk2C8 = clamped + 2.0f` и вызов `UpdateAlpha()` при наличии `proc->high` *(исправлено)* |
| `SetRefCollision` | Меняла только `formFlags::kCollisionsDisabled` через `refr->SetCollision` — загруженный 3D/Havok не реагировал | Для живых 3D-объектов дополнительно отключать/включать коллизию контроллера (`Actor`) или слоя `COL_LAYER` 3D-сцены (`TESObjectREFR`) | **крит** | `kNoCharacterCollisions` для актёров; `SetCollisionLayer(kNonCollidable)` с кэшем исходных слоёв на сессию для прочих рефов *(исправлено)* |
| `CloneForm` | `TESForm::Copy` (`0x195370`) — пустой `ret` для `WEAP`/`AMMO`/`BOOK`/`MISC`/`LIGH`; `FixupWeaponClone` чинил не все поля `WEAP` и не трогал остальные 4 типа | Полное копирование `boundData`, всех `BaseFormComponent` через `CopyComponent` и типоспецифичных полей при создании и предзагрузке из косейва | **крит** | Обобщение до `FixupClonedForm` в `Apply` и `PreloadClonesFromCosave` *(исправлено)* |
| `EquipItem` / `UnequipItem` | Без проверок `!IsDead()`/`IsInventoryObject()`; `EquipItem` не добавлял отсутствующий предмет и не брал весь стек `Ammo`; `UnequipItem` не снимал `kCannotWear` | Papyrus (`0x94A6CE`, `0x94D92E`): проверки, авто-добавление, стек `Ammo` при `count==1`, удаление `ExtraCannotWear` перед `UnequipObject` | **средн** | Добавлены проверки, авто-добавление/стек `Ammo` и очистка `kCannotWear` *(исправлено)* |
| `CastSpell` / `DispelSpell` | Неразрешённый `target_id`/`caster_id` давал `nullptr`/пустой handle (wildcard в `DispelEffect`); `CastSpell` не проверял `IsPermanent()`, `cell->IsAttached()` и не звал `InterruptCast(false)` | Papyrus (`0x9817E2`–`0x981896`, `0x55295E`): отказ при неразрешённом явном ID, отсечение permanent-заклинаний и неприкреплённых ячеек, `InterruptCast(false)` | **средн** | Проверки ID/`IsPermanent()`/`IsAttached()` и `InterruptCast(false)` *(исправлено)* |
| `PlaceAtMe` | Не проверяла наличие ячейки/мира у якоря; не раскрывала `TESLevCharacter`/`TESLevItem`; отключала даже `Hazard` | Papyrus (`0x995298`, `0x9954DE`): проверка `GetParentCell() \|\| GetWorldspace()`, ролл leveled-списков, пропуск `Disable()` на `Hazard` | **средн** | Проверка ячейки/мира, ролл `TESLevCharacter`/`TESLevItem` и охрана `Hazard` *(исправлено)* |
| `SetActivationBlocked` | Вызывала `SetActivationBlocked` без `AddChange(kGameOnlyExtra)` — не сохранялось в сейв | Papyrus (`0x9935AD`): `AddChange(kGameOnlyExtra)` + `SetActivationBlocked` | **средн** | Добавлен `refr->AddChange(kGameOnlyExtra)` *(исправлено)* |
| `StartCombat` / `StopCombat` / `EvaluatePackage` / `StopQuest` | В `StartCombat` не было проверок игрока/смерти/disabled/process; `StopCombat` не ставил `stoppedCombat`; `EvaluatePackage` не проверял `!IsDisabled()`; `StopQuest` не проверял `IsEnabled()` | Ванильные проверки (`0x94D480`, `0x94D7B0`, `0x94A970`) + `cc->stoppedCombat = true` + проверка `quest->IsEnabled()` | **средн** | Добавлены проверки и `cc->stoppedCombat = true` *(исправлено)* |
| `ResurrectActor` | Не проверяла `IsDead()` и флаг `StartsDead` (`1 << 9`); передавала `attach3d=true` при отсутствии 3D | Papyrus (`0x949AF5`, `SE:19150`): воскрешать только мёртвых без `kStartsDead` и передавать `a_attach3d && Get3D() != nullptr` | **средн** | Добавлены `IsDead()`, `kStartsDead` и проверка `Get3D()` *(исправлено)* |
| `SetLock` | Не закрывала открытую дверь/контейнер при запирании, не добавляла lock при передаче `lock_level`, не обновляла прицел | Papyrus (`0x994790`, `0x99726B`): `SetOpenState(false, true)`, `AddLock()`, `AddLockChange()`, `UpdateCrosshairs()` | **средн** | Добавлены закрытие, создание lock и `UpdateCrosshairs()` *(исправлено)* |
| `AddSkillExperience` | Возвращала `true` при передаче не-навыка (например, `"Health"`) или `amount <= 0` | Принимать только `kOneHanded..kEnchanting` и `amount > 0` | **средн** | Валидация диапазона навыков и `amount > 0` до постановки в очередь *(исправлено)* |
| Защитные проверки 3D/dead/player/target (`GameApiAi.cpp`) | `SetRunOncePackage`, `PutCreatedPackage`, `SetHeadtrackPosition`, `DrawWeapon`, `SetExpression`, `PlayIdle`, `KnockExplosion`, `KnockParalyze`, `CreateDetectionEvent`, `SetDefaultOutfit`, `ResetInventory`, `ApplyEffectShader`, `ApplyArtObject` не проверяли `Is3DLoaded()`/`IsDead()`/`high`/`IsPlayerRef()`/неразрешённые ID | Безопасные проверки на вылет без 3D / `proc->high`, запрет сброса инвентаря/наряда игрока (`0x14`), отказ при неразрешённом `source`/`target != 0` | **средн** | Добавлены точечные проверки во все 13 методов *(исправлено)* |
| `GameThreadDispatcher::PostMutation` / `DrainOnGameThread` | `sessionBound`-мутации принимались и исполнялись при `!SessionManager::IsInGame()` (меню/загрузка) | Блокировать `sessionBound`-задачи вне активной игры; `EmitGameLoaded` пометить не привязанным к сессии | **средн** | Проверка `IsInGame()` в `PostMutation` и `DrainOnGameThread`; `false` для `EmitGameLoaded` *(исправлено)* |
| `SetActorBehaviorFlags` | Прямая запись бита `kNoBleedoutRecovery` без вызова функции выхода из bleedout (`SE:37583`) | Снимать `kNoBleedoutRecovery` через внутреннюю функцию движка | низк | Оставлено без правки: нет подтверждённого AE ID для `SE:37583` в CommonLibSSE-NG |
| `SetRefDisplayName` | Меняет `ExtraTextDisplayData` без `AddChange(...)` | Как в SKSE `ObjectReference.SetDisplayName` | низк | Оставлено: для персистентных переименований есть `set_form_name` через `FormJournal` |
| `SetGameHour` | Меняет `GameHour->value` без автоинкремента `GameDaysPassed` при переходе через полночь | Совпадает с прямым Papyrus `GameHour.SetValue` | низк | Оставлено без правки |
| `EquipSpell` | Принимает опциональный `BGSEquipSlot*` вместо `aiSource` (`int`) | Осознанный контракт SPF API | низк | Оставлено без изменения сигнатуры |
| Остальные проверенные мутации (`RestoreActorValue`, `DamageActorValue`, `SetActorValue`, `AddSpell`, `RemoveSpell`, `SetScale`, `SetGlobalValue`, `SetTimeScale`, `SetFactionRank`, `RemoveFromFaction`, `SetRefOwner`, `SetFactionAlly`, `SetFactionEnemy`, `ModCrimeGold`, `SetCrimeGold`, `ClearAllCrimeGold`, `PlayerPayCrimeGold`, `SendPlayerToJail`, `EnableAI`, `ResetQuest`, `StartQuest`, `KillActor`, `EquipShout`, `AddShout`, `AddFormToList`, `InterruptCast`, `SetDisabled`, `DeleteReference`, `ShowNotification`, `PrintConsole`, `SetGodMode`, `SetPlayerAiDriven`, `SetGraphVariable*`, `SendAnimationEvent`, `InitiateFlee`, `EndInterruptPackage`, `StopAlarmOnActor`, `SetHeadtrackTarget`, `ClearHeadtrackTarget`, `StopMoving`, `ClearExpressionOverride`, `StopCurrentIdle`, `ClearFurniture`, `EndDialogue`, `StealAlarm`, `TrespassAlarm`, `ClearQuestAlias`, `ForceRefIntoAlias`, `ActivateRef`, `MoveToNearestNavmesh`, `PlayRefAnimation`, `ForceWeather`, `ReleaseWeatherOverride`, `FormJournal` ops) | Нативный вызов на игровом потоке через `PostMutation`/`RunSyncQuery` с базовыми проверками валидности | Бинарно проверены по `SkyrimSE.exe` 1.5.97 / `CommonLibSSE-NG`: соответствуют ванильному поведению или уже защищены | низк (ОК) | Изменения не требуются |

---

## Что исправлено (коммиты в `master`)

1. `a5f2732` — `ModActorValue`: переведён на `kPermanent` в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
2. `c49551d` — `AddItem` / `RemoveItem`: HUD-уведомления при `!silent`, проверка `IsInventoryObject()`, ролл `TESLevItem`, раскрытие `BGSListForm`, обрезка удаления в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
3. `bef89ce` — `EquipItem` / `UnequipItem`: проверки жизни и инвентарности, авто-добавление предмета и экипировка стека стрел, снятие `kCannotWear` в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
4. `6da28bf` — `CastSpell` / `DispelSpell`: отказ при неразрешённых ID цели/кастера, запрет permanent-заклинаний и неприкреплённых ячеек, `InterruptCast(false)` в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
5. `9e9da45` — `SetPosition` / `SetAngle` / `MoveTo`: единый `MoveTo_Impl` и `CanBeMoved()` в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
6. `7fa73eb` — `PlaceAtMe`: проверка ячейки/мира якоря, ролл `TESLevCharacter`/`TESLevItem`, пропуск `Disable()` для `Hazard` в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
7. `208786f` — `SetActivationBlocked` (`kGameOnlyExtra`), `SetEssential`/`SetProtected` (взаимоисключение, `SetFlagBit`, `IsUnique()`), `StartCombat`/`StopCombat`/`EvaluatePackage`/`StopQuest` в [src/Engine/GameApi.cpp](../src/Engine/GameApi.cpp).
8. `b932c99` — `AddPerk` / `RemovePerk` для NPC (`TESNPC` + `perkEntries`), полный `UnlockWord` (`SetPlayerKnows(true)` + крики), `ResurrectActor` (`kStartsDead` + `Get3D()`), `PlaySound` (`TESSound::descriptor`) в [src/Engine/GameApiAi.cpp](../src/Engine/GameApiAi.cpp).
9. `398b472` — `SetDontMove`, `SetPlayerTeammate`, `SetAlpha`, `SetLock`, живой `SetRefCollision`, `AddSkillExperience` и проверки 3D/dead/player/target в [src/Engine/GameApiAi.cpp](../src/Engine/GameApiAi.cpp).
10. `29c3dee` — `FormJournal::FixupClonedForm` для `WEAP`/`AMMO`/`BOOK`/`MISC`/`LIGH` в [src/Engine/FormJournal.cpp](../src/Engine/FormJournal.cpp).
11. `8a33e9b` — блокировка `sessionBound`-задач вне игры в [src/Engine/GameThreadDispatcher.cpp](../src/Engine/GameThreadDispatcher.cpp) и `a_sessionBound=false` для `EmitGameLoaded` в [src/main.cpp](../src/main.cpp).
12. `52f3b60` — smoke-test модуль [examples/api_smoke_test/main.py](../examples/api_smoke_test/main.py) ([spf_module.json](../examples/api_smoke_test/spf_module.json), `enabled: false`, `Tests & Debug`).
13. `102a73c` — запись изменений в [docs/CHANGELOG.md](CHANGELOG.md).
14. `68db72d` *(попутный багфикс, обнаруженный при прогоне `pytest`)* — очистка `__pycache__/*.pyc` модуля при выгрузке в [python/spf/hot_reload.py](../python/spf/hot_reload.py), из-за которой предсуществующий `test_relative_helper_imports_are_private_and_reload` падал на Windows при перезаписи `utils.py` той же длины в ту же секунду.

---

## Подозрительно, но оставлено (и почему)

- `SetActorBehaviorFlags` (`kNoBleedoutRecovery`): нет проверенного AE ID для внутренней функции поднятия из bleedout (`SE:37583`), угадывание ID для AE 1.6.x недопустимо.
- `SetRefDisplayName`: без `AddChange` повторяет SKSE; для сохраняемых переименований есть `set_form_name` (`FormJournal`).
- `AddPerk`/`RemovePerk` на неуникальных NPC: правят базовый `TESNPC` (как `po3_PapyrusExtender::AddBasePerk`), т.к. в движке нет per-ref списка перков NPC.
- `SetAngle` в радианах: осознанный контракт SPF (согласован со снимками `get_actor`/`get_ref_details` и автотестами).
- `SetGameHour` / `EquipSpell`: соответствуют либо прямому изменению глобальной переменной, либо публичной сигнатуре SPF.

---

## Проверки (все пройдены)

- `cmd /c "D:\SKSE_dev\SkyrimPythonFramework\build.bat"` (`SPF_DEPLOY_DIR` пуст, `post-build deploy disabled`) → `[SUCCESS] SkyrimPythonFramework compiled.` (0 ошибок).
- `ctest --test-dir D:\SKSE_dev\SkyrimPythonFramework\build -C Release --output-on-failure` → `1/1` (`spf_cpp_unit_tests`).
- `ruff check python tools examples/api_smoke_test` → `All checks passed!`.
- `cd python && python -m pytest tests -q` → `71 passed in 3.03s`.

---

## Чек-лист проверки в игре через `examples/api_smoke_test`

1. Подключите [examples/api_smoke_test](../examples/api_smoke_test/spf_module.json) в папку скриптов и включите **API Smoke Test** в Control Center (`Shift+F5`).
2. Подойдите к ближайшему живому не-essential NPC, нажмите `Shift+F9` и проверьте `SkyrimPythonFramework.log`:
   - `1.mod_actor_value`: поле `permanent` у `Stamina` выросло на `+50`, затем вернулось.
   - `3.add/remove`: при `silent=False` появилось HUD-уведомление с золотом игрока (`+5` / `-5`).
   - `4.equip/unequip(force=True)`: `IronDagger` добавился, экипировался в правую руку и снялся несмотря на `force=True` (`kCannotWear`).
   - `5.spell`: `Oakflesh` скастовался, `dispel_spell` с фиктивным кастером `0xDEADBEEF` эффект **не** снял, а с реальным кастером — снял.
   - `6.NPC perk`: `has_perk` изменился `False` → `True` → `False`.
   - `7.essential/protected`: при поочерёдной установке активен только один флаг (взаимоисключение), исходное состояние восстановлено.
   - `8.set_dont_move`: при `True` `life_state == 6` (`kRestrained`) и `blocked == True`, при `False` возвращается `0`.
   - `10.set_alpha`: NPC полупрозрачен 0.6 сек и не сбрасывается движком, затем `1.0`.
   - `11.transforms`: `set_angle`, `set_position`, `move_to` поворачивают/перемещают NPC без рассинхрона 3D и возвращают обратно.
   - `14.play_sound`: глобальный `TESSound` (`UIItemGoldUp`) проигрывается со звуком.
   - `15.add_skill_experience`: для `"Health"` возвращает `False`.
   - `16.clone_form`: клоны `IronSword`, `IronArrow`, `SpellTomeFlames` сохраняют имя, цену, вес, ключевые слова и урон.
   - `17.kill/resurrect`: NPC падает в рэгдолл (`is_dead=True`), затем встаёт живым (`is_dead=False`).
