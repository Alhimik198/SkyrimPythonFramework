#pragma once

#include <shared_mutex>
#include <unordered_map>

namespace SPF::Engine
{
	// Forwards animation graph events of actors ("weaponSwing", "FootLeft", ...) to Python.
	//
	// The filter comes from the names of the live EventBus subscriptions, so it follows module
	// load / unload by itself:
	//   anim:<tag>          the tag on any actor
	//   anim:<tag>@<HEXID>  the tag on one actor
	//   anim:*@<HEXID>      every tag of one actor
	//   animcmd:<name>      annotation payload "@SPF|<name>|arg|arg" on any actor
	// Graph events come from the game thread and from animation jobs; unsubscribed ones cost one
	// atomic load.
	//
	// Hook point adapted from Payload Interpreter (D7ry, MIT): see THIRD_PARTY_NOTICES.md.
	class AnimationEvents
	{
	public:
		static AnimationEvents* GetSingleton();

		void Install();
		static bool IsSubscription(std::string_view a_eventName) noexcept;
		void SetFilter(const std::vector<std::string>& a_eventNames);

		void OnEvent(const RE::BSAnimationGraphEvent* a_event) noexcept;

	private:
		AnimationEvents() = default;

		struct StringHash
		{
			using is_transparent = void;
			std::size_t operator()(std::string_view a_sv) const noexcept { return std::hash<std::string_view>{}(a_sv); }
		};

		struct Watch
		{
			bool                    anyActor{ false };
			std::vector<RE::FormID> actors;
		};

		using WatchMap = std::unordered_map<std::string, Watch, StringHash, std::equal_to<>>;

		void Forward(const RE::BSAnimationGraphEvent& a_event);

		std::shared_mutex mutex_;
		WatchMap          tags_;
		WatchMap          commands_;
		std::atomic<bool> any_{ false };
		std::atomic<bool> installed_{ false };
	};
}
