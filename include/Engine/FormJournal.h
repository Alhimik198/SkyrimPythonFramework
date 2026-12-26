#pragma once

#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SPF::Engine
{
	// Per-save journal of runtime form authoring (clones + base-form edits).
	//
	// Problem it solves: runtime form edits live only in memory. They were lost on game restart,
	// and - worse - leaked into OTHER saves loaded in the same session. The journal:
	//  * records every clone/edit op (forms addressed by stable key, clones by "clone:<n>"),
	//  * captures each edited field's ORIGINAL value the first time it is touched,
	//  * on revert (load / new game) restores originals and clears the journal,
	//  * writes the journal into the SKSE cosave and replays it after kPostLoadGame.
	// Clones cannot be destroyed at runtime; recreated clones are pooled and reused by key, and
	// a "forms_restored" event maps the clone keys to their (possibly new) FormIDs.
	// Edits applied to placed references are not journaled: the game saves those itself.
	class FormJournal
	{
	public:
		static constexpr std::uint32_t kRecordType = 'SPFJ';
		static constexpr std::uint32_t kVersion = 1;

		static FormJournal* GetSingleton();
		static void         Install();  // guards the ids of clones, see KeepIdHook

		// Game thread only. Applies an op, capturing originals, and appends it to the journal.
		// Returns the affected form (clone result for "clone").
		RE::TESForm* ApplyAndRecord(nlohmann::json a_op);

		void Save(SKSE::SerializationInterface* a_intfc);
		void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
		void Revert();          // game thread: restore originals, clear journal
		void ReplayPending();   // game thread, after kPostLoadGame
		void DiscardPending();  // load failed: drop the journal read from the cosave
		// kPreLoadGame, before the game reads the save: ends the old session, then reads this plugin's
		// journal straight from the save's .skse file and gets the FormIDs of its clones ready. A clone
		// of another save never stays at an id where this one expects something else. With a_create
		// (persistent_clones) the missing clones are made at once, under their saved ids.
		void PrepareForLoad(std::string_view a_saveName, std::uint32_t a_pluginUid, bool a_create);

		std::string   JournalJson() const;
		std::size_t   Size() const;
		std::string   KeyForForm(const RE::TESForm* a_form) const;  // stable or "clone:<n>"
		RE::TESForm*  ResolveKey(std::string_view a_key) const;

	private:
		FormJournal() = default;
		RE::TESForm* Apply(const nlohmann::json& a_op, bool a_capture);
		void         Pool(const std::string& a_poolKey, RE::FormID a_id);  // one id, one key
		friend struct KeepIdHook;
		bool         IsOurs(const RE::TESForm* a_form) const;  // by address too: the game may have deleted ours and used the id again
		bool         MoveClone(RE::FormID a_from, RE::FormID a_to);           // 0 = any free id
		void         CaptureOriginal(RE::TESForm* a_form, const std::string& a_field, nlohmann::json a_value);

		mutable std::recursive_mutex                   mutex_;
		std::vector<nlohmann::json>                    ops_;
		std::vector<nlohmann::json>                    pendingReplay_;
		std::unordered_map<std::string, RE::FormID>    clones_;      // clone key -> live form id
		std::unordered_map<RE::FormID, std::string>    cloneKeys_;   // live form id -> clone key
		std::unordered_map<std::string, RE::FormID>    clonePool_;   // "template|key" -> reusable clone
		std::unordered_map<RE::FormID, std::string>    cloneEditorIds_;  // editor ids we assigned to clones
		std::vector<std::pair<RE::FormID, std::pair<std::string, nlohmann::json>>> originals_;
		std::uint32_t                                  nextCloneSeq_{ 1 };
		std::unordered_set<RE::FormID>                 preloadedIds_;  // ready for the current load
		std::unordered_map<RE::FormID, const RE::TESForm*> made_;      // every clone of this game run, of any save
	};
}
