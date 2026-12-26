#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Decisions about saved games that need no game to be tested: see tests/cpp.
namespace SPF::Engine::SaveRules
{
	/// Ids 0xFF...... are given out by the running game, and given again when their owner is gone.
	constexpr bool IsDynamicId(std::uint32_t a_id) noexcept { return (a_id >> 24) == 0xFF; }

	// ---- Clones: a save names each by its id, and wants a form of the right type there ----

	enum class CloneStep
	{
		kAdopt,    // the form at this id will do
		kReplace,  // our clone from another save sits there: move it away first
		kBlocked,  // somebody else's form: the id cannot be had
		kFree
	};
	constexpr CloneStep DecideClone(bool a_taken, bool a_ours, bool a_sameType) noexcept
	{
		if (!a_taken) return CloneStep::kFree;
		if (!a_ours) return CloneStep::kBlocked;
		return a_sameType ? CloneStep::kAdopt : CloneStep::kReplace;
	}

	/// Drops earlier edits that a new one replaces, and folds partial ones into it. Edits made before
	/// the form was cloned stay: the clone has them, and is made anew from them after a load.
	inline void Compact(std::vector<nlohmann::json>& a_ops, nlohmann::json& a_op)
	{
		const auto op = a_op.value("op", "");
		if (op == "clone") return;
		const auto form = a_op.value("form", "");
		const auto isKeyword = [](const std::string& a_name) { return a_name == "kw_add" || a_name == "kw_remove"; };
		const auto keywordOf = [](const nlohmann::json& a_it) { return a_it.value("keyword_key", a_it.value("keyword", "")); };

		std::size_t from = 0;
		for (std::size_t i = 0; i < a_ops.size(); ++i) {
			if (a_ops[i].value("op", "") == "clone" && a_ops[i].value("template", "") == form) from = i + 1;
		}
		nlohmann::json folded = nlohmann::json::object();
		for (auto it = a_ops.begin() + static_cast<std::ptrdiff_t>(from); it != a_ops.end();) {
			const auto itOp = it->value("op", "");
			const bool replaced = it->value("form", "") == form &&
			                      (isKeyword(op) ? isKeyword(itOp) && keywordOf(*it) == keywordOf(a_op) : itOp == op);
			if (replaced && (op == "weapon" || op == "spell")) folded.update(*it);
			it = replaced ? a_ops.erase(it) : it + 1;
		}
		if (!folded.empty()) {
			folded.update(a_op);
			a_op = std::move(folded);
		}
	}

	// ---- NPCs: what a script changed is put back when the NPC is in memory again ----

	enum class UndoStep
	{
		kApply,
		kWait,
		kDrop
	};
	/// The game forgets the NPCs it has made itself when their cell is reset, after 30 days at most.
	constexpr float kForgetAfterDays = 60.0f;

	/// a_kind and a_wantedKind tell NPCs with a dynamic id apart, 0 = not known.
	constexpr UndoStep DecideUndo(std::uint32_t a_id, bool a_found, bool a_liveActor, std::uint32_t a_wantedKind,
		std::uint32_t a_kind, float a_daysAgo) noexcept
	{
		if (!a_found) return IsDynamicId(a_id) && a_daysAgo > kForgetAfterDays ? UndoStep::kDrop : UndoStep::kWait;
		if (!a_liveActor || (a_wantedKind != 0 && a_wantedKind != a_kind)) return UndoStep::kDrop;
		return UndoStep::kApply;
	}
}
