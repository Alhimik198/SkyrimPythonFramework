#pragma once

#include <shared_mutex>
#include <unordered_set>

namespace SPF::Papyrus
{
	// Observes every Papyrus event dispatched through the VM (IVirtualMachine::SendEvent /
	// SendEventAll vtable 0x24 / 0x25) - vanilla events AND custom events sent by other SKSE
	// plugins (powerofthree's Papyrus Extender, PapyrusUtil, ...). Events whose (case-insensitive)
	// name is subscribed are forwarded to Python as "papyrus:<eventname-lowercase>" without
	// requiring any ESP or compiled receiver script. Unsubscribed events cost one atomic load.
	class PapyrusEventHook
	{
	public:
		static PapyrusEventHook* GetSingleton();

		bool Install();
		bool IsInstalled() const noexcept { return installed_.load(std::memory_order_acquire); }

		// a_names: lower-case Papyrus event names ("onactorkilled"), or "*" for all (debug).
		void SetFilter(std::vector<std::string> a_names);
		std::uint64_t ForwardedCount() const noexcept { return forwarded_.load(std::memory_order_relaxed); }

		void OnEvent(RE::VMHandle a_handle, const RE::BSFixedString& a_name, RE::BSScript::IFunctionArguments* a_args, bool a_all);

	private:
		PapyrusEventHook() = default;
		bool Matches(std::string_view a_lowerName) const;

		struct StringHash
		{
			using is_transparent = void;
			std::size_t operator()(std::string_view a_sv) const noexcept { return std::hash<std::string_view>{}(a_sv); }
		};

		mutable std::shared_mutex                                         filterMutex_;
		std::unordered_set<std::string, StringHash, std::equal_to<>> filter_;
		std::atomic<bool>               anySubscribed_{ false };
		std::atomic<bool>               wildcard_{ false };
		std::atomic<bool>               installed_{ false };
		std::atomic<std::uint64_t>      forwarded_{ 0 };
	};
}
