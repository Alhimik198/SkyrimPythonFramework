#include "Engine/PlayerControl.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <numbers>
#include <queue>
#include <unordered_map>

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

		// The game takes the first argument as the number of the answer and reads it always.
		bool Call(RE::IMenu* a_menu, const char* a_method, const std::vector<Arg>& a_args)
		{
			if (!a_menu || !a_menu->fxDelegate || !a_menu->uiMovie || a_args.empty()) return false;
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

	namespace
	{
		struct Glide  // touched on the main thread only
		{
			bool                                  on{ false };
			float                                 yaw{ 0.0f }, pitch{ 0.0f }, time{ 0.0f };
			float                                 yawSpeed{ 0.0f }, pitchSpeed{ 0.0f };
			std::chrono::steady_clock::time_point last, began;
		} g_glide;

		bool Turn(float a_yaw, float a_pitch)
		{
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
		}

		/// The part of the way left after a_dt for a critically damped spring; it starts and stops softly.
		float Ease(float a_left, float& a_speed, float a_time, float a_dt)
		{
			const float w = 2.0f / a_time;
			const float decay = std::exp(-w * a_dt);
			const float drift = (a_speed + w * a_left) * a_dt;
			const float left = (a_left + drift) * decay;
			a_speed = (a_speed - w * drift) * decay;
			return left;
		}
	}

	bool Look(float a_yaw, float a_pitch, float a_glide)
	{
		if (!std::isfinite(a_yaw) || !std::isfinite(a_pitch) || !std::isfinite(a_glide)) return false;
		return Try("PlayerLook", [=]() {
			if (a_glide <= 0.0f) {
				g_glide.on = false;
				return Turn(a_yaw, a_pitch);
			}
			const auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player || !player->Is3DLoaded()) return false;
			const auto now = std::chrono::steady_clock::now();
			if (!g_glide.on) {
				g_glide = {};
				g_glide.on = true;
				g_glide.last = now;
			}
			g_glide.began = now;
			g_glide.yaw = a_yaw;
			g_glide.pitch = std::clamp(a_pitch, -1.5f, 1.5f);
			g_glide.time = std::clamp(a_glide, 0.02f, 2.0f);
			return true;
		});
	}

	void GlideOnFrame()
	{
		if (!g_glide.on) return;
		const auto  now = std::chrono::steady_clock::now();
		const float dt = std::min(std::chrono::duration<float>(now - g_glide.last).count(), 0.1f);
		g_glide.last = now;
		const auto* player = RE::PlayerCharacter::GetSingleton();
		auto*       ui = RE::UI::GetSingleton();
		if (!player || !player->Is3DLoaded() || now - g_glide.began > std::chrono::seconds(8)) {
			g_glide.on = false;
			return;
		}
		if (dt <= 0.0f || ui && ui->GameIsPaused()) return;
		// How far the view still is from where it should look, the short way round.
		const float yawLeft = std::remainder(player->GetAngleZ() - g_glide.yaw, 2.0f * std::numbers::pi_v<float>);
		const float pitchLeft = player->GetAngleX() - g_glide.pitch;
		const float yaw = Ease(yawLeft, g_glide.yawSpeed, g_glide.time, dt);
		const float pitch = Ease(pitchLeft, g_glide.pitchSpeed, g_glide.time, dt);
		Turn(g_glide.yaw + yaw, g_glide.pitch + pitch);
		if (std::abs(yaw) < 0.002f && std::abs(pitch) < 0.002f) g_glide.on = false;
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
			if (key != 0 && key < 255) return key;  // 255 = none
			const auto button = map->GetMappedKey(name, RE::INPUT_DEVICE::kMouse);
			return button < 16 ? 256 + button : 0;
		}).value_or(0);
	}

	namespace
	{
		using Clock = std::chrono::steady_clock;

		constexpr std::uint32_t kFirstButton = 256;  // codes of the mouse, as SKSE counts them

		struct Key
		{
			bool              wanted{ false };
			bool              sent{ false };  // the game has seen it go down
			Clock::time_point since;
			RE::ButtonEvent*  event{ nullptr };
		};
		std::mutex                        g_keyLock;
		std::array<Key, kFirstButton + 8> g_keys;
		std::atomic<bool>                 g_anyKey{ false };

		/// What the key does now: in the topmost open menu that knows it, else in the game.
		RE::BSFixedString UserEvent(const RE::ControlMap& a_map, std::uint32_t a_id, RE::INPUT_DEVICE a_device)
		{
			const auto& contexts = a_map.GetRuntimeData().contextPriorityStack;
			for (auto i = contexts.size(); i > 0; --i) {
				if (contexts[i - 1] >= RE::UserEvents::INPUT_CONTEXT_ID::kTotal) continue;
				if (const auto name = a_map.GetUserEventName(a_id, a_device, contexts[i - 1]); !name.empty()) return RE::BSFixedString(name);
			}
			return RE::BSFixedString("");
		}
	}

	bool HoldKey(std::uint32_t a_key, bool a_down)
	{
		if (a_key == 0 || a_key >= g_keys.size()) return false;
		std::scoped_lock lk(g_keyLock);
		auto&            key = g_keys[a_key];
		if (a_down && !key.wanted) {
			key.since = Clock::now();
			key.sent = false;
		}
		// Let go before the game has seen it: AddKeys still sends one press, then the release.
		key.wanted = a_down;
		if (a_down) g_anyKey.store(true, std::memory_order_release);
		return true;
	}

	RE::InputEvent* AddKeys(RE::InputEvent* a_first)
	{
		if (!g_anyKey.load(std::memory_order_acquire)) return a_first;
		std::scoped_lock lk(g_keyLock);
		const auto*      map = RE::ControlMap::GetSingleton();
		const auto       now = Clock::now();
		bool             left = false;
		for (std::uint32_t code = 0; map && code < g_keys.size(); ++code) {
			auto& key = g_keys[code];
			if (key.since == Clock::time_point{}) continue;
			const float held = std::chrono::duration<float>(now - key.since).count();
			if (held > 60.0f) key.wanted = false;
			const bool down = key.wanted || !key.sent;
			const auto device = code < kFirstButton ? RE::INPUT_DEVICE::kKeyboard : RE::INPUT_DEVICE::kMouse;
			const auto id = code < kFirstButton ? code : code - kFirstButton;
			if (!key.event) key.event = RE::ButtonEvent::Create(device, "", id, 0.0f, 0.0f);
			if (!key.event) continue;
			key.event->Init(device, static_cast<std::int32_t>(id), down ? 1.0f : 0.0f, key.sent ? std::max(held, 0.001f) : 0.0f, UserEvent(*map, id, device));
			key.event->next = a_first;
			a_first = key.event;
			if (down) {
				key.sent = true;
				left = true;
			} else {
				key.since = {};
			}
		}
		g_anyKey.store(left, std::memory_order_release);
		return a_first;
	}

	void ForgetKeys()
	{
		if (!g_anyKey.exchange(false, std::memory_order_acq_rel)) return;
		std::scoped_lock lk(g_keyLock);
		for (auto& key : g_keys) {
			key.wanted = false;
			key.since = {};
		}
	}


	namespace
	{
		/// The worldspace outdoors, else the cell. Works for references that are not loaded.
		RE::FormID PlaceOf(const RE::TESObjectREFR* a_ref)
		{
			if (const auto* world = a_ref->GetWorldspace(); world) return world->GetFormID();
			const auto* cell = a_ref->GetParentCell() ? a_ref->GetParentCell() : a_ref->GetSaveParentCell();
			return cell ? cell->GetFormID() : 0;
		}

		struct Gate
		{
			RE::FormID   id{ 0 };
			RE::NiPoint3 pos;       // of the door
			RE::FormID   leadsTo{ 0 };
			RE::NiPoint3 exit;      // of the door on the other side
		};

		std::unordered_map<RE::FormID, std::vector<Gate>> AllGates()
		{
			std::unordered_map<RE::FormID, std::vector<Gate>> out;
			std::vector<const RE::TESObjectREFR*>             doors;
			{
				const auto& [map, lock] = RE::TESForm::GetAllForms();
				if (!map) return out;
				const RE::BSReadLockGuard guard{ lock };
				for (const auto& [id, form] : *map) {
					const auto* ref = form && form->Is(RE::FormType::Reference) ? form->As<RE::TESObjectREFR>() : nullptr;
					const auto* base = ref ? ref->GetBaseObject() : nullptr;
					if (base && base->Is(RE::FormType::Door)) doors.push_back(ref);
				}
			}
			for (const auto* door : doors) {
				const auto* teleport = door->extraList.GetByType<RE::ExtraTeleport>();
				if (!teleport || !teleport->teleportData || door->IsDisabled() || door->IsDeleted() || door->IsLocked()) continue;
				const auto exit = teleport->teleportData->linkedDoor.get();
				if (!exit) continue;
				const auto from = PlaceOf(door), to = PlaceOf(exit.get());
				if (from && to && from != to) out[from].push_back({ door->GetFormID(), door->GetPosition(), to, exit->GetPosition() });
			}
			return out;
		}
	}

	std::optional<std::vector<RE::FormID>> FindDoorRoute(RE::FormID a_from, RE::FormID a_to)
	{
		using Route = std::optional<std::vector<RE::FormID>>;
		return Ask<Route>("FindDoorRoute", [a_from, a_to]() -> Route {
			constexpr float kDoor = 1500.0f;  // a door costs as much as this walk

			const auto* from = ObjectHandle::ResolveRefrByIdOnGameThread(a_from);
			const auto* to = ObjectHandle::ResolveRefrByIdOnGameThread(a_to);
			if (!from || !to) return std::nullopt;
			const auto start = PlaceOf(from), goal = PlaceOf(to);
			if (!start || !goal) return std::nullopt;
			if (start == goal) return std::vector<RE::FormID>{};

			struct Step
			{
				float        cost{ 0.0f };
				RE::FormID   before{ 0 };
				RE::FormID   place{ 0 };
				RE::NiPoint3 pos;
				bool         closed{ false };
			};
			using Item = std::pair<float, RE::FormID>;  // the door just passed; 0 = the start
			const auto                                                       gates = AllGates();
			std::unordered_map<RE::FormID, Step>                             steps;
			std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
			steps[0] = { 0.0f, 0, start, from->GetPosition() };
			open.push({ 0.0f, 0 });
			while (!open.empty()) {
				const auto id = open.top().second;
				open.pop();
				auto& step = steps[id];
				if (std::exchange(step.closed, true)) continue;
				if (step.place == goal) {
					std::vector<RE::FormID> route;
					for (auto at = id; at != 0; at = steps[at].before) route.push_back(at);
					std::ranges::reverse(route);
					return route;
				}
				const auto here = gates.find(step.place);
				if (here == gates.end()) continue;
				const Step now = step;  // the map may move while it grows
				for (const auto& gate : here->second) {
					const float cost = now.cost + now.pos.GetDistance(gate.pos) + kDoor;
					const auto  known = steps.find(gate.id);
					if (known != steps.end() && known->second.cost <= cost) continue;
					steps[gate.id] = { cost, id, gate.leadsTo, gate.exit };
					open.push({ cost, gate.id });
				}
			}
			return std::nullopt;
		}).value_or(std::nullopt);
	}
}
