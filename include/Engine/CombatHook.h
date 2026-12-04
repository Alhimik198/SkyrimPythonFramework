#pragma once

namespace SPF::Engine
{
	class CombatHook
	{
	public:
		static CombatHook* GetSingleton();

		void Install();
		bool IsInstalled() const noexcept;

	private:
		CombatHook() = default;

		struct CharacterDamageHook
		{
			static void thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage);
			static inline REL::Relocation<decltype(thunk)> orig;
		};

		struct PlayerDamageHook
		{
			static void thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage);
			static inline REL::Relocation<decltype(thunk)> orig;
		};

		template <typename HookT>
		static void ProcessHealthDamage(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage);

		std::atomic<bool> installed_{ false };
	};
}
