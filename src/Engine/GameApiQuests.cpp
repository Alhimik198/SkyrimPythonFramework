#include "GameApiShared.h"
#include "Core/StringUtils.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine
{
	using namespace Shared;

	using Core::ToLowerAscii;

	namespace
	{
		std::string QuestObjectiveStateName(RE::QUEST_OBJECTIVE_STATE a_state)
		{
			switch (a_state) {
			case RE::QUEST_OBJECTIVE_STATE::kDormant: return "dormant";
			case RE::QUEST_OBJECTIVE_STATE::kDisplayed: return "displayed";
			case RE::QUEST_OBJECTIVE_STATE::kCompleted: return "completed";
			case RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed: return "completed_displayed";
			case RE::QUEST_OBJECTIVE_STATE::kFailed: return "failed";
			case RE::QUEST_OBJECTIVE_STATE::kFailedDisplayed: return "failed_displayed";
			default: return "unknown";
			}
		}
	}

	std::optional<std::uint32_t> GameApi::ResolveQuestAliasId(
		const RE::TESQuest* a_quest,
		std::uint32_t       a_aliasId,
		std::string_view    a_aliasName)
	{
		if (!a_quest) {
			return std::nullopt;
		}
		const auto trimmed = Core::TrimAscii(a_aliasName);
		if (trimmed.empty()) {
			return a_aliasId;
		}
		const auto          wantedLower = ToLowerAscii(trimmed);
		RE::BSReadLockGuard lk(a_quest->aliasAccessLock);
		for (const auto* alias : a_quest->aliases) {
			if (!alias) continue;
			const char* nm = alias->aliasName.c_str();
			if (nm && ToLowerAscii(nm) == wantedLower) {
				return alias->aliasID;
			}
		}
		return std::nullopt;
	}

	std::optional<bool> GameApi::IsInDialogueWithPlayer(RE::FormID a_actorId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"IsInDialogueWithPlayer",
			[a_actorId]() -> bool {
				auto* mtm = RE::MenuTopicManager::GetSingleton();
				if (!mtm || !mtm->menuOpen) {
					return false;
				}
				const auto speakerRef = mtm->speaker.get();
				if (!speakerRef || speakerRef->IsDeleted()) {
					return false;
				}
				return a_actorId == 0 ? true : (speakerRef->GetFormID() == a_actorId);
			});
	}

	std::optional<NearbyRefSnapshot> GameApi::GetDialogueSpeaker()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"GetDialogueSpeaker",
			[]() -> NearbyRefSnapshot {
				auto* mtm = RE::MenuTopicManager::GetSingleton();
				if (!mtm || !mtm->menuOpen) {
					return NearbyRefSnapshot{};
				}
				const auto speakerRef = mtm->speaker.get();
				if (!speakerRef || speakerRef->IsDeleted()) {
					return NearbyRefSnapshot{};
				}
				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(speakerRef->GetPosition());
				}
				return BuildNearbyRefSnapshot(speakerRef.get(), dist);
			});
	}

	std::optional<QuestSnapshot> GameApi::GetQuestSnapshot(RE::FormID a_questId)
	{
		if (a_questId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<QuestSnapshot>(
			"GetQuestSnapshot",
			[a_questId]() -> QuestSnapshot {
				QuestSnapshot out;
				auto*         form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto*         quest = form ? form->As<RE::TESQuest>() : nullptr;
				if (!quest) {
					return out;
				}

				const auto id = ObjectHandle::DescribeFormOnGameThread(quest);
				out.valid = true;
				out.formId = id.formId;
				out.stableKey = ObjectHandle::MakeStableFormKey(quest);
				out.editorId = id.editorId;
				out.name = id.name;
				out.currentStage = quest->GetCurrentStageID();
				out.isRunning = quest->IsRunning();
				out.isEnabled = quest->IsEnabled();
				out.isCompleted = quest->IsCompleted();
				out.isActive = quest->IsActive();
				out.isStarting = quest->IsStarting();
				out.isStopping = quest->IsStopping();
				out.isStopped = quest->IsStopped();

				if (quest->executedStages) {
					for (const auto& st : *quest->executedStages) {
						out.executedStages.push_back(st.data.index);
					}
				}

				for (const auto* obj : quest->objectives) {
					if (!obj) continue;
					QuestObjectiveSnapshot os;
					os.index = obj->index;
					const auto rawState = obj->state.get();
					os.state = static_cast<std::uint8_t>(rawState);
					os.stateName = QuestObjectiveStateName(rawState);
					if (const char* txt = obj->displayText.c_str(); txt) {
						os.displayText = txt;
					}
					out.objectives.push_back(std::move(os));
				}

				{
					RE::BSReadLockGuard lk(quest->aliasAccessLock);
					for (const auto* alias : quest->aliases) {
						if (!alias) continue;
						QuestAliasSnapshot as;
						as.aliasId = alias->aliasID;
						if (const char* nm = alias->aliasName.c_str(); nm) {
							as.name = nm;
						}
						if (const char* qt = alias->QType().c_str(); qt) {
							as.type = qt;
						}
						if (const auto it = quest->refAliasMap.find(alias->aliasID);
							it != quest->refAliasMap.end()) {
							if (const auto refPtr = it->second.get(); refPtr) {
								as.refFormId = refPtr->GetFormID();
							}
						}
						out.aliases.push_back(std::move(as));
					}
				}

				return out;
			});
	}

	std::optional<bool> GameApi::IsQuestStageDone(RE::FormID a_questId, std::uint16_t a_stage)
	{
		if (a_questId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"IsQuestStageDone",
			[a_questId, a_stage]() -> bool {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto* quest = form ? form->As<RE::TESQuest>() : nullptr;
				if (!quest || !quest->executedStages) {
					return false;
				}
				for (const auto& st : *quest->executedStages) {
					if (st.data.index == a_stage) {
						return true;
					}
				}
				return false;
			});
	}

	std::optional<NearbyRefSnapshot> GameApi::GetQuestAliasRef(
		RE::FormID       a_questId,
		std::uint32_t    a_aliasId,
		std::string_view a_aliasName)
	{
		if (a_questId == 0) return std::nullopt;
		std::string nameCopy(a_aliasName);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"GetQuestAliasRef",
			[a_questId, a_aliasId, nameCopy = std::move(nameCopy)]() -> NearbyRefSnapshot {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto* quest = form ? form->As<RE::TESQuest>() : nullptr;
				const auto resolvedId = ResolveQuestAliasId(quest, a_aliasId, nameCopy);
				if (!quest || !resolvedId.has_value()) {
					return NearbyRefSnapshot{};
				}
				const auto refPtr = quest->GetAliasedRef(*resolvedId).get();
				if (!refPtr || refPtr->IsDeleted()) {
					return NearbyRefSnapshot{};
				}
				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(refPtr->GetPosition());
				}
				return BuildNearbyRefSnapshot(refPtr.get(), dist);
			});
	}

	bool GameApi::StartQuest(RE::FormID a_questId)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StartQuest",
			[a_questId]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr; quest) {
					quest->Start();
				}
			});
	}

	bool GameApi::StopQuest(RE::FormID a_questId)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StopQuest",
			[a_questId]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				// Only queue shutdown for quests that are actually enabled/running.
				if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr; quest && quest->IsEnabled()) {
					quest->Stop();
					if (auto* st = RE::BGSStoryTeller::GetSingleton(); st) {
						st->BeginShutDownQuest(quest);
					}
				}
			});
	}

	bool GameApi::ResetQuest(RE::FormID a_questId)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ResetQuest",
			[a_questId]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr; quest) {
					quest->ResetAndUpdate();
				}
			});
	}

	bool GameApi::ForceRefIntoAlias(
		RE::FormID    a_questId,
		std::uint32_t a_aliasId,
		RE::FormID    a_refId,
		std::string   a_aliasName)
	{
		if (a_questId == 0 || a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ForceRefIntoAlias",
			[a_questId, a_aliasId, a_refId, aliasName = std::move(a_aliasName)]() {
				auto* qForm = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto* quest = qForm ? qForm->As<RE::TESQuest>() : nullptr;
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				const auto resolvedId = ResolveQuestAliasId(quest, a_aliasId, aliasName);
				if (quest && refr && !refr->IsDeleted() && resolvedId.has_value()) {
					quest->ForceRefIntoAlias(*resolvedId, refr);
				}
			});
	}
}
