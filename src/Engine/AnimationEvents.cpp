#include "Engine/AnimationEvents.h"

#include "Core/Diagnostics.h"
#include "Core/StringUtils.h"
#include "Engine/EventBridge.h"

namespace SPF::Engine
{
	namespace
	{
		constexpr std::string_view kTagPrefix{ "anim:" };
		constexpr std::string_view kCommandPrefix{ "animcmd:" };
		constexpr std::string_view kPayloadPrefix{ "@SPF|" };

		template <int I>
		struct ProcessEventHook
		{
			static RE::BSEventNotifyControl thunk(
				RE::BSTEventSink<RE::BSAnimationGraphEvent>*   a_sink,
				const RE::BSAnimationGraphEvent*               a_event,
				RE::BSTEventSource<RE::BSAnimationGraphEvent>* a_source)
			{
				AnimationEvents::GetSingleton()->OnEvent(a_event);
				return reinterpret_cast<decltype(&thunk)>(func)(a_sink, a_event, a_source);
			}
			static inline std::uintptr_t func{ 0 };
		};

		template <int I>
		void Hook(REL::VariantID a_vtable)
		{
			REL::Relocation<std::uintptr_t> vt{ a_vtable };
			// The original goes into place before the slot is live: animation jobs may already run.
			ProcessEventHook<I>::func = reinterpret_cast<const std::uintptr_t*>(vt.address())[1];
			vt.write_vfunc(1, ProcessEventHook<I>::thunk);
		}

		std::string_view View(const RE::BSFixedString& a_str)
		{
			return a_str.empty() ? std::string_view{} : std::string_view{ a_str.c_str(), a_str.size() };
		}

		std::string ActorSuffix(RE::FormID a_actorId)
		{
			return fmt::format("@{:X}", a_actorId);
		}
	}

	AnimationEvents* AnimationEvents::GetSingleton()
	{
		static AnimationEvents singleton;
		return &singleton;
	}

	void AnimationEvents::Install()
	{
		if (installed_.exchange(true, std::memory_order_acq_rel)) return;
		// [2] is the BSTEventSink<BSAnimationGraphEvent> base of TESObjectREFR.
		Hook<0>(RE::VTABLE_Character[2]);
		Hook<1>(RE::VTABLE_PlayerCharacter[2]);
		logger::info("[AnimationEvents] Hooked animation graph events of actors.");
	}

	bool AnimationEvents::IsSubscription(std::string_view a_eventName) noexcept
	{
		return a_eventName.starts_with(kTagPrefix) || a_eventName.starts_with(kCommandPrefix);
	}

	void AnimationEvents::SetFilter(const std::vector<std::string>& a_eventNames)
	{
		WatchMap tags;
		WatchMap commands;
		for (const auto& name : a_eventNames) {
			const auto lowered = Core::ToLowerAscii(name);
			std::string_view view{ lowered };
			if (view.starts_with(kCommandPrefix)) {
				view.remove_prefix(kCommandPrefix.size());
				if (!view.empty()) commands[std::string(view)].anyActor = true;
				continue;
			}
			if (!view.starts_with(kTagPrefix)) continue;
			view.remove_prefix(kTagPrefix.size());

			RE::FormID actorId = 0;
			if (const auto at = view.rfind('@'); at != std::string_view::npos) {
				const auto* first = view.data() + at + 1;
				const auto* last = view.data() + view.size();
				const auto  parsed = std::from_chars(first, last, actorId, 16);
				if (parsed.ec != std::errc{} || parsed.ptr != last || actorId == 0) continue;
				view = view.substr(0, at);
			}
			if (view.empty() || (view == "*" && actorId == 0)) continue;  // everything of everyone would flood the queue
			auto& watch = tags[std::string(view)];
			if (actorId == 0) {
				watch.anyActor = true;
			} else {
				watch.actors.push_back(actorId);
			}
		}

		const bool any = !tags.empty() || !commands.empty();
		std::unique_lock lk(mutex_);
		tags_ = std::move(tags);
		commands_ = std::move(commands);
		any_.store(any, std::memory_order_release);
	}

	void AnimationEvents::OnEvent(const RE::BSAnimationGraphEvent* a_event) noexcept
	{
		if (!any_.load(std::memory_order_acquire) || !a_event || !a_event->holder) return;
		try {
			Forward(*a_event);
		} catch (const std::exception& e) {
			Core::Diagnostics::GetSingleton()->Record("warn", "AnimationEvents", e.what());
		} catch (...) {
		}
	}

	void AnimationEvents::Forward(const RE::BSAnimationGraphEvent& a_event)
	{
		const auto rawTag = View(a_event.tag);
		const auto rawPayload = View(a_event.payload);
		const auto actorId = a_event.holder->GetFormID();
		if (rawTag.empty() || actorId == 0) return;

		const auto tag = Core::ToLowerAscii(rawTag);
		std::string_view commandName;
		std::string_view commandArgs;
		bool             hasArgs = false;
		if (rawPayload.starts_with(kPayloadPrefix)) {
			auto rest = rawPayload.substr(kPayloadPrefix.size());
			const auto bar = rest.find('|');
			commandName = rest.substr(0, bar);
			if (bar != std::string_view::npos) {
				hasArgs = true;
				commandArgs = rest.substr(bar + 1);
			}
		}
		const auto command = Core::ToLowerAscii(commandName);

		// Decide under the lock, push after it.
		std::vector<std::string> names;
		{
			std::shared_lock lk(mutex_);
			const auto watches = [actorId](const Watch& a_watch) {
				return std::ranges::find(a_watch.actors, actorId) != a_watch.actors.end();
			};
			if (const auto it = tags_.find(tag); it != tags_.end()) {
				if (it->second.anyActor) names.push_back(std::string(kTagPrefix) + tag);
				if (watches(it->second)) names.push_back(std::string(kTagPrefix) + tag + ActorSuffix(actorId));
			}
			if (const auto it = tags_.find(std::string_view{ "*" }); it != tags_.end() && watches(it->second)) {
				names.push_back(std::string(kTagPrefix) + "*" + ActorSuffix(actorId));
			}
			if (!command.empty() && commands_.contains(command)) {
				names.push_back(std::string(kCommandPrefix) + command);
			}
		}
		if (names.empty()) return;

		nlohmann::json payload{
			{ "actor_id", actorId },
			{ "event", std::string(rawTag) },
			{ "payload", std::string(rawPayload) },
			{ "actor_is_player", actorId == 0x14 }
		};
		for (auto& name : names) {
			auto data = payload;
			if (name.starts_with(kCommandPrefix)) {
				auto args = nlohmann::json::array();
				while (hasArgs) {
					const auto bar = commandArgs.find('|');
					args.push_back(std::string(commandArgs.substr(0, bar)));
					hasArgs = bar != std::string_view::npos;
					if (hasArgs) commandArgs.remove_prefix(bar + 1);
				}
				data["command"] = std::string(commandName);
				data["args"] = std::move(args);
			}
			EventBridge::GetSingleton()->PushEvent(EventSnapshot{ std::move(name), "native", 0, 0, std::move(data) });
		}
	}
}
