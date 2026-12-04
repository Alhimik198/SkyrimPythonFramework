#include "Engine/CombatRuleEngine.h"

#include <algorithm>
#include <cmath>

namespace SPF::Engine
{
	CombatRuleEngine* CombatRuleEngine::GetSingleton()
	{
		static CombatRuleEngine instance;
		return &instance;
	}

	void CombatRuleEngine::AddOrUpdateRule(DamageRule a_rule)
	{
		if (a_rule.id.empty()) {
			return;
		}
		if (!std::isfinite(a_rule.multiplier)) {
			a_rule.multiplier = 1.0f;
		}
		if (!std::isfinite(a_rule.flatDelta)) {
			a_rule.flatDelta = 0.0f;
		}

		std::scoped_lock lk(mutex_);
		for (auto& existing : rules_) {
			if (existing.id == a_rule.id) {
				existing = std::move(a_rule);
				return;
			}
		}
		rules_.push_back(std::move(a_rule));
	}

	bool CombatRuleEngine::RemoveRule(const std::string& a_id)
	{
		std::scoped_lock lk(mutex_);
		const auto before = rules_.size();
		std::erase_if(rules_, [&](const DamageRule& a_rule) { return a_rule.id == a_id; });
		return rules_.size() != before;
	}

	std::size_t CombatRuleEngine::ClearOwnerRules(std::string_view a_owner)
	{
		if (a_owner.empty()) {
			return 0;
		}
		std::scoped_lock lk(mutex_);
		const auto       before = rules_.size();
		std::erase_if(rules_, [a_owner](const DamageRule& a_rule) { return a_rule.owner == a_owner; });
		return before - rules_.size();
	}

	void CombatRuleEngine::ClearSessionRules()
	{
		std::scoped_lock lk(mutex_);
		std::erase_if(rules_, [](const DamageRule& a_rule) { return a_rule.sessionBound; });
	}

	void CombatRuleEngine::ClearAllRules()
	{
		std::scoped_lock lk(mutex_);
		rules_.clear();
	}

	std::vector<DamageRule> CombatRuleEngine::ListRules() const
	{
		std::scoped_lock lk(mutex_);
		return rules_;
	}

	DamageEvalResult CombatRuleEngine::Evaluate(
		std::uint32_t a_targetFormId,
		std::uint32_t a_attackerFormId,
		float         a_incomingPositiveDamage,
		std::uint64_t a_nowMs)
	{
		DamageEvalResult result;
		float            damage = std::max(0.0f, std::isfinite(a_incomingPositiveDamage) ? a_incomingPositiveDamage : 0.0f);

		std::scoped_lock lk(mutex_);
		if (a_nowMs > 0) {
			std::erase_if(rules_, [a_nowMs](const DamageRule& a_r) {
				return a_r.expiresMs > 0 && a_r.expiresMs <= a_nowMs;
			});
		}

		for (const auto& rule : rules_) {
			if (rule.targetPlayerOnly && a_targetFormId != kPlayerFormId) {
				continue;
			}
			if (rule.attackerPlayerOnly && a_attackerFormId != kPlayerFormId) {
				continue;
			}
			if (rule.targetFormId != 0 && rule.targetFormId != a_targetFormId) {
				continue;
			}
			if (rule.attackerFormId != 0 && rule.attackerFormId != a_attackerFormId) {
				continue;
			}

			result.matchedRuleIds.push_back(rule.id);
			if (rule.cancel) {
				result.cancelled = true;
				result.finalDamage = 0.0f;
				return result;
			}

			damage = std::max(0.0f, damage * rule.multiplier + rule.flatDelta);
		}

		result.finalDamage = damage;
		return result;
	}
}
