#include "Engine/WorldFacts.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine::WorldFacts
{
	namespace
	{
		template <class T, class F>
		std::optional<T> Ask(const char* a_tag, F&& a_fn)
		{
			return GameThreadDispatcher::GetSingleton()->RunSyncQuery<T>(a_tag, std::forward<F>(a_fn));
		}

		RE::Setting* Find(const std::string& a_name, bool a_ini)
		{
			if (!a_ini) {
				auto* all = RE::GameSettingCollection::GetSingleton();
				return all ? all->GetSetting(a_name.c_str()) : nullptr;
			}
			if (auto* prefs = RE::INIPrefSettingCollection::GetSingleton(); prefs) {
				if (auto* found = prefs->GetSetting(a_name); found) return found;
			}
			auto* ini = RE::INISettingCollection::GetSingleton();
			return ini ? ini->GetSetting(a_name) : nullptr;
		}

		Setting Read(const RE::Setting* a_setting)
		{
			using Type = RE::Setting::Type;
			if (!a_setting) return std::monostate{};
			switch (a_setting->GetType()) {
			case Type::kBool: return a_setting->data.b;
			case Type::kFloat: return static_cast<double>(a_setting->data.f);
			case Type::kInteger: return static_cast<double>(a_setting->data.i);
			case Type::kUnsignedInteger: return static_cast<double>(a_setting->data.u);
			case Type::kString: return std::string(a_setting->data.s ? a_setting->data.s : "");
			default: return std::monostate{};
			}
		}
	}

	std::optional<std::vector<Relation>> GetRelations(RE::FormID a_actor)
	{
		return Ask<std::vector<Relation>>("GetRelations", [a_actor]() {
			std::vector<Relation> out;
			const auto*           actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actor);
			auto*                 self = actor ? actor->GetActorBase() : nullptr;
			if (!self || !self->relationships) return out;
			for (const auto* bond : *self->relationships) {
				if (!bond || !bond->npc1 || !bond->npc2) continue;
				const bool  first = bond->npc1 == self;  // the first of the two is the elder: parent, aunt, master
				const auto* other = first ? bond->npc2 : bond->npc1;
				Relation    relation;
				relation.npcId = other->GetFormID();
				relation.rank = 4 - static_cast<int>(bond->level.underlying());
				if (const auto* type = bond->assocType; type) {
					using Members = RE::BGSAssociationType::Members;
					using Sexes = RE::BGSAssociationType::Sexes;
					const char* label = type->associationLabels[first ? Members::kChild : Members::kParent][other->IsFemale() ? Sexes::kFemale : Sexes::kMale].c_str();
					relation.kind = label ? label : "";
					relation.family = type->flags.any(RE::BGSAssociationType::FLAGS::kFamily);
				}
				out.push_back(std::move(relation));
			}
			return out;
		});
	}

	namespace
	{
		Vendor Describe(const RE::TESFaction* a_faction)
		{
			const auto& data = a_faction->vendorData;
			const auto* chest = data.merchantContainer;
			const auto* cell = chest ? chest->GetParentCell() : nullptr;
			if (chest && !cell) cell = const_cast<RE::TESObjectREFR*>(chest)->GetSaveParentCell();
			return Vendor{ a_faction->GetFormID(), chest ? chest->GetFormID() : 0, data.vendorValues.startHour,
				data.vendorValues.endHour, data.vendorValues.buysStolen, cell ? cell->GetFormID() : 0 };
		}
	}

	std::optional<Vendor> GetVendor(RE::FormID a_actor)
	{
		return Ask<std::optional<Vendor>>("GetVendor", [a_actor]() -> std::optional<Vendor> {
			auto*       actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actor);
			const auto* faction = actor ? actor->GetVendorFaction() : nullptr;
			if (!faction) return std::nullopt;
			return Describe(faction);
		}).value_or(std::nullopt);
	}

	std::optional<std::vector<Vendor>> ListVendors()
	{
		return Ask<std::vector<Vendor>>("ListVendors", []() {
			std::vector<Vendor> out;
			auto*               data = RE::TESDataHandler::GetSingleton();
			if (!data) return out;
			for (const auto* faction : data->GetFormArray<RE::TESFaction>()) {
				if (faction && faction->IsVendor() && faction->vendorData.merchantContainer) out.push_back(Describe(faction));
			}
			return out;
		});
	}

	std::optional<bool> VendorTakes(RE::FormID a_faction, RE::FormID a_item)
	{
		return Ask<bool>("VendorTakes", [=]() {
			auto*       form = ObjectHandle::ResolveFormByIdOnGameThread(a_faction);
			auto*       item = ObjectHandle::ResolveFormByIdOnGameThread(a_item);
			const auto* faction = form ? form->As<RE::TESFaction>() : nullptr;
			if (!faction || !item || !faction->IsVendor()) return false;
			auto* list = faction->vendorData.vendorSellBuyList;
			if (!list) return true;
			const auto* words = item->As<RE::BGSKeywordForm>();
			bool        listed = false;
			list->ForEachForm([&](RE::TESForm* a_entry) {
				const auto* word = a_entry ? a_entry->As<RE::BGSKeyword>() : nullptr;
				listed = a_entry == item || (word && words && words->HasKeyword(word));
				return listed ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
			});
			return listed != faction->vendorData.vendorValues.notBuySell;
		});
	}

	std::optional<std::vector<RE::FormID>> GetCombatGroup(RE::FormID a_actor)
	{
		return Ask<std::vector<RE::FormID>>("GetCombatGroup", [a_actor]() {
			std::vector<RE::FormID> out;
			const auto*             actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actor);
			auto*                   group = actor ? actor->GetCombatGroup() : nullptr;
			if (!group) return out;
			RE::BSReadLockGuard lock(group->lock);
			for (const auto& member : group->members) {
				if (const auto one = member.memberHandle.get(); one && one.get() != actor) out.push_back(one->GetFormID());
			}
			return out;
		});
	}

	std::optional<float> GetGroundHeight(float a_x, float a_y, float a_z)
	{
		return Ask<std::optional<float>>("GetGroundHeight", [=]() -> std::optional<float> {
			auto* world = RE::TES::GetSingleton();
			float height = 0.0f;
			if (!world || !world->GetLandHeight({ a_x, a_y, a_z }, height)) return std::nullopt;
			return height;
		}).value_or(std::nullopt);
	}

	Setting GetSetting(std::string a_name, bool a_ini)
	{
		return Ask<Setting>("GetSetting", [=]() { return Read(Find(a_name, a_ini)); }).value_or(std::monostate{});
	}

	bool SetGameSetting(std::string a_name, double a_value)
	{
		return Ask<bool>("SetGameSetting", [=]() {
			using Type = RE::Setting::Type;
			auto* setting = Find(a_name, false);
			if (!setting || !std::isfinite(a_value)) return false;
			switch (setting->GetType()) {
			case Type::kBool: setting->data.b = a_value != 0.0; return true;
			case Type::kFloat: setting->data.f = static_cast<float>(a_value); return true;
			case Type::kInteger: setting->data.i = static_cast<std::int32_t>(a_value); return true;
			case Type::kUnsignedInteger: setting->data.u = static_cast<std::uint32_t>(std::max(a_value, 0.0)); return true;
			default: return false;
			}
		}).value_or(false);
	}

	bool SaveGame(std::string a_name)
	{
		if (a_name.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation("SaveGame", [=]() {
			if (auto* saves = RE::BGSSaveLoadManager::GetSingleton(); saves) saves->Save(a_name.c_str());
		});
	}

	bool LoadGame(std::string a_name)
	{
		if (a_name.empty()) return false;
		// Nobody waits: loading takes seconds, and the script may not live to see its end
		return GameThreadDispatcher::GetSingleton()->PostMutation("LoadGame", [=]() {
			if (auto* saves = RE::BGSSaveLoadManager::GetSingleton(); saves) saves->Load(a_name.c_str(), true);
		}, false);
	}

	bool RunConsole(std::string a_command, RE::FormID a_target)
	{
		if (a_command.empty()) return false;
		// Nobody waits: a command may load a cell or a save ("coc"), and that takes seconds
		return GameThreadDispatcher::GetSingleton()->PostMutation("RunConsole", [=]() {
			auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
			auto* script = factory ? factory->Create() : nullptr;
			if (!script) return;
			script->SetCommand(a_command);
			script->CompileAndRun(a_target ? ObjectHandle::ResolveRefrByIdOnGameThread(a_target) : nullptr);
			delete script;
		});
	}
}
