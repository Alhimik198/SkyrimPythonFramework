#include "Engine/PlayerControl.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine::PlayerControl
{
	namespace
	{
		template <class T, class F>
		std::optional<T> Ask(const char* a_tag, F&& a_fn)
		{
			return GameThreadDispatcher::GetSingleton()->RunSyncQuery<T>(a_tag, std::forward<F>(a_fn));
		}

		template <class F>
		bool Try(const char* a_tag, F&& a_fn)
		{
			return Ask<bool>(a_tag, std::forward<F>(a_fn)).value_or(false);
		}

		std::string Text(const char* a_text) { return a_text ? a_text : ""; }

		RE::GPtr<RE::IMenu> OpenMenu(const std::string& a_name)
		{
			auto* ui = RE::UI::GetSingleton();
			return ui && ui->IsMenuOpen(a_name) ? ui->GetMenu(a_name) : nullptr;
		}

		std::vector<RE::GFxValue> ToGfx(const std::vector<Arg>& a_args)  // borrows the strings
		{
			std::vector<RE::GFxValue> out;
			out.reserve(a_args.size());
			for (const auto& arg : a_args) {
				if (const auto* number = std::get_if<double>(&arg)) out.emplace_back(*number);
				else if (const auto* flag = std::get_if<bool>(&arg)) out.emplace_back(*flag);
				else out.emplace_back(std::get<std::string>(arg).c_str());
			}
			return out;
		}

		Value FromGfx(const RE::GFxValue& a_value)
		{
			if (a_value.IsNumber()) return a_value.GetNumber();
			if (a_value.IsBool()) return a_value.GetBool();
			if (a_value.IsString()) return Text(a_value.GetString());
			return std::monostate{};
		}

		bool Call(RE::IMenu* a_menu, const char* a_method, const std::vector<Arg>& a_args)
		{
			if (!a_menu || !a_menu->fxDelegate || !a_menu->uiMovie) return false;
			const auto args = ToGfx(a_args);
			a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), a_method, args.data(), static_cast<std::uint32_t>(args.size()));
			return true;
		}

		RE::ItemList* ListOf(const std::string& a_name)
		{
			const auto menu = OpenMenu(a_name);
			if (!menu) return nullptr;
			if (a_name == RE::InventoryMenu::MENU_NAME) return static_cast<RE::InventoryMenu*>(menu.get())->GetRuntimeData().itemList;
			if (a_name == RE::ContainerMenu::MENU_NAME) return static_cast<RE::ContainerMenu*>(menu.get())->GetRuntimeData().itemList;
			if (a_name == RE::BarterMenu::MENU_NAME) return static_cast<RE::BarterMenu*>(menu.get())->GetRuntimeData().itemList;
			if (a_name == RE::GiftMenu::MENU_NAME) return static_cast<RE::GiftMenu*>(menu.get())->GetRuntimeData().itemList;
			return nullptr;
		}

		void ReadTalk(State& a_state)
		{
			const auto* topics = RE::MenuTopicManager::GetSingleton();
			if (!topics || !topics->menuOpen) return;
			const auto speaker = topics->speaker.get();
			a_state.talkingTo = speaker ? speaker->GetFormID() : 0;
			a_state.speaking = topics->currentTopicInfo != nullptr;
			if (!topics->dialogueList) return;
			for (const auto* line : *topics->dialogueList) {
				if (!line) {
					a_state.topics.emplace_back();  // keeps the numbers right
					continue;
				}
				a_state.topics.push_back({ Text(line->topicText.c_str()),
					line->parentTopic ? line->parentTopic->GetFormID() : 0,
					line->parentTopicInfo ? line->parentTopicInfo->GetFormID() : 0,
					line->neverSaid });
			}
		}
	}

	std::optional<State> GetState()
	{
		return Ask<State>("PlayerUiState", []() {
			State out;
			if (auto* ui = RE::UI::GetSingleton()) {
				out.paused = ui->GameIsPaused();
				for (const auto& shown : ui->menuStack) {
					for (const auto& [name, entry] : ui->menuMap) {
						if (shown && entry.menu == shown) {
							out.menus.push_back(Text(name.c_str()));
							break;
						}
					}
				}
			}
			if (const auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData()) {
				out.hasMessage = true;
				out.message = Text(data->bodyText.c_str());
				for (const auto& button : data->buttonText) out.buttons.push_back(Text(button.c_str()));
			}
			ReadTalk(out);
			if (const auto* shown = RE::SubtitleManager::GetSingleton()) {
				RE::BSSpinLockGuard lock(shown->lock);
				for (const auto& line : shown->subtitles) {
					const auto speaker = line.speaker.get();
					out.subtitles.push_back({ speaker ? speaker->GetFormID() : 0, Text(line.subtitle.c_str()) });
				}
			}
			return out;
		});
	}

	bool PressButton(std::int32_t a_index)
	{
		return Try("PlayerPressButton", [a_index]() {
			const auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData();
			if (!data || a_index < 0 || a_index >= static_cast<std::int32_t>(data->buttonText.size())) return false;
			const auto before = RE::MessageBoxMenu::GetQueueSize();
			// As a click does it; this also shows the next box when several wait.
			const auto menu = OpenMenu(std::string(RE::MessageBoxMenu::MENU_NAME));
			Call(menu.get(), "buttonPress", { static_cast<double>(a_index) });
			if (RE::MessageBoxMenu::GetCurrentMessageBoxData() == data && RE::MessageBoxMenu::GetQueueSize() == before) {
				RE::MessageBoxMenu::SelectOption(a_index);
			}
			return true;
		});
	}

	bool ChooseTopic(std::int32_t a_index)
	{
		return Try("PlayerChooseTopic", [a_index]() {
			State state;
			ReadTalk(state);
			if (a_index < 0 || a_index >= static_cast<std::int32_t>(state.topics.size())) return false;
			const auto menu = OpenMenu(std::string(RE::DialogueMenu::MENU_NAME));
			return Call(menu.get(), "TopicClicked", { static_cast<double>(a_index) });
		});
	}

	bool ShowMenu(std::string a_menu, bool a_show)
	{
		return Try("PlayerShowMenu", [name = std::move(a_menu), a_show]() {
			auto* ui = RE::UI::GetSingleton();
			auto* queue = RE::UIMessageQueue::GetSingleton();
			if (!ui || !queue || !ui->menuMap.contains(name)) return false;
			if (ui->IsMenuOpen(name) != a_show) {
				queue->AddMessage(name, a_show ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
			}
			return true;
		});
	}

	bool OpenContainer(RE::FormID a_refId)
	{
		return Try("PlayerOpenContainer", [a_refId]() {
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
			if (!ref || ref->IsDeleted() || ref->IsPlayerRef() || !ref->HasContainer()) return false;
			RE::ContainerMenu::OpenMenu(ref, ref->As<RE::Actor>() ? RE::ContainerMenu::ContainerMode::kNPCMode : RE::ContainerMenu::ContainerMode::kLoot);
			return true;
		});
	}

	bool OpenBarter(RE::FormID a_actorId)
	{
		return Try("PlayerOpenBarter", [a_actorId]() {
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_actorId);
			auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
			if (!actor || actor->IsDeleted() || actor->IsDead() || actor->IsPlayerRef()) return false;
			RE::BarterMenu::OpenMenu(actor);
			return true;
		});
	}

	std::optional<std::vector<MenuItem>> GetMenuItems(std::string a_menu)
	{
		auto found = Ask<std::optional<std::vector<MenuItem>>>("PlayerMenuItems", [name = std::move(a_menu)]() -> std::optional<std::vector<MenuItem>> {
			auto* list = ListOf(name);
			if (!list) return std::nullopt;
			std::vector<MenuItem> out;
			std::int32_t          index = 0;
			for (auto* item : list->items) {
				const auto at = index++;
				if (!item || !item->data.objDesc) continue;
				const auto* object = item->data.objDesc->GetObject();
				RE::NiPointer<RE::TESObjectREFR> owner;
				RE::LookupReferenceByHandle(item->data.owner, owner);
				out.push_back({ at, object ? object->GetFormID() : 0, Text(item->data.GetName()), item->data.GetCount(),
					item->data.GetEquipState() != 0, owner ? owner->GetFormID() : 0 });
			}
			return out;
		});
		return found ? std::move(*found) : std::nullopt;
	}

	bool SelectMenuItem(std::string a_menu, std::int32_t a_index)
	{
		return Try("PlayerSelectItem", [name = std::move(a_menu), a_index]() {
			auto* list = ListOf(name);
			if (!list || a_index < 0 || a_index >= static_cast<std::int32_t>(list->items.size())) return false;
			list->root.SetMember("selectedIndex", RE::GFxValue(static_cast<double>(a_index)));
			return list->GetSelectedItem() == list->items[a_index];
		});
	}

	bool CallMenu(std::string a_menu, std::string a_method, std::vector<Arg> a_args)
	{
		return Try("PlayerCallMenu", [=]() { return Call(OpenMenu(a_menu).get(), a_method.c_str(), a_args); });
	}

	Value InvokeMenu(std::string a_menu, std::string a_path, std::vector<Arg> a_args)
	{
		return Ask<Value>("PlayerInvokeMenu", [=]() -> Value {
			const auto menu = OpenMenu(a_menu);
			if (!menu || !menu->uiMovie) return std::monostate{};
			const auto   args = ToGfx(a_args);
			RE::GFxValue result;
			if (!menu->uiMovie->Invoke(a_path.c_str(), &result, args.data(), static_cast<std::uint32_t>(args.size()))) return std::monostate{};
			return FromGfx(result);
		}).value_or(Value{});
	}

	Value GetMenuValue(std::string a_menu, std::string a_path)
	{
		return Ask<Value>("PlayerMenuValue", [=]() -> Value {
			const auto   menu = OpenMenu(a_menu);
			RE::GFxValue result;
			if (!menu || !menu->uiMovie || !menu->uiMovie->GetVariable(&result, a_path.c_str())) return std::monostate{};
			return FromGfx(result);
		}).value_or(Value{});
	}

	bool SetMenuValue(std::string a_menu, std::string a_path, Arg a_value)
	{
		return Try("PlayerSetMenuValue", [=]() {
			const auto menu = OpenMenu(a_menu);
			if (!menu || !menu->uiMovie) return false;
			return menu->uiMovie->SetVariable(a_path.c_str(), ToGfx({ a_value }).front());
		});
	}

	bool Look(float a_yaw, float a_pitch)
	{
		if (!std::isfinite(a_yaw) || !std::isfinite(a_pitch)) return false;
		return Try("PlayerLook", [=]() {
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* camera = RE::PlayerCamera::GetSingleton();
			if (!player || !player->Is3DLoaded()) return false;
			player->SetHeading(a_yaw);
			player->SetLooking(std::clamp(a_pitch, -1.5f, 1.5f));
			// With the weapon put away the camera turns around the player on its own.
			if (camera && camera->currentState && camera->currentState->id == RE::CameraState::kThirdPerson) {
				static_cast<RE::ThirdPersonState*>(camera->currentState.get())->freeRotation = {};
			}
			return true;
		});
	}

	bool SetFirstPerson(bool a_first)
	{
		return Try("PlayerView", [a_first]() {
			auto* camera = RE::PlayerCamera::GetSingleton();
			if (!camera) return false;
			if (a_first) camera->ForceFirstPerson();
			else camera->ForceThirdPerson();
			return true;
		});
	}

	bool SetGameSpeed(float a_multiplier)
	{
		if (!std::isfinite(a_multiplier) || a_multiplier <= 0.0f) return false;
		return Try("PlayerGameSpeed", [a_multiplier]() {
			auto* timer = RE::BSTimer::GetSingleton();
			if (!timer) return false;
			timer->SetGlobalTimeMultiplier(std::clamp(a_multiplier, 0.05f, 20.0f), true);
			return true;
		});
	}

	std::uint32_t GetControlKey(std::string a_control)
	{
		return Ask<std::uint32_t>("PlayerControlKey", [name = std::move(a_control)]() -> std::uint32_t {
			const auto* map = RE::ControlMap::GetSingleton();
			if (!map) return 0;
			const auto key = map->GetMappedKey(name, RE::INPUT_DEVICE::kKeyboard);
			if (key != 0 && key < 256) return key;
			const auto button = map->GetMappedKey(name, RE::INPUT_DEVICE::kMouse);
			return button < 16 ? 256 + button : 0;
		}).value_or(0);
	}
}
