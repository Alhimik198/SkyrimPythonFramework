#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace SPF::Engine
{
	struct DamageRule
	{
		std::string   id;
		std::uint32_t targetFormId{ 0 };
		std::uint32_t attackerFormId{ 0 };
		bool          targetPlayerOnly{ false };
		bool          attackerPlayerOnly{ false };
		float         multiplier{ 1.0f };
		float         flatDelta{ 0.0f };
		bool          cancel{ false };
		std::uint64_t expiresMs{ 0 };  // 0 = never expires
		bool          sessionBound{ true };
		std::string   owner;
	};

	struct DamageEvalResult
	{
		float                    finalDamage{ 0.0f };
		bool                     cancelled{ false };
		std::vector<std::string> matchedRuleIds;
	};

	class CombatRuleEngine
	{
	public:
		static constexpr std::uint32_t kPlayerFormId = 0x14;

		static CombatRuleEngine* GetSingleton();

		void                    AddOrUpdateRule(DamageRule a_rule);
		bool                    RemoveRule(const std::string& a_id);
		std::size_t             ClearOwnerRules(std::string_view a_owner);
		void                    ClearSessionRules();
		void                    ClearAllRules();
		std::vector<DamageRule> ListRules() const;

		DamageEvalResult Evaluate(
			std::uint32_t a_targetFormId,
			std::uint32_t a_attackerFormId,
			float         a_incomingPositiveDamage,
			std::uint64_t a_nowMs);

	private:
		CombatRuleEngine() = default;

		mutable std::mutex      mutex_;
		std::vector<DamageRule> rules_;
	};
}
