#pragma once

namespace SPF::Engine
{
	struct Vec3
	{
		float x{ 0.0f };
		float y{ 0.0f };
		float z{ 0.0f };
	};

	struct ActorSnapshot
	{
		RE::FormID    formId{ 0 };
		std::string   stableKey;
		std::string   name;
		std::string   editorId;
		std::uint16_t level{ 0 };
		bool          isPlayer{ false };
		bool          isDead{ false };
		bool          isInCombat{ false };
		bool          isSneaking{ false };

		float health{ 0.0f };
		float maxHealth{ 0.0f };
		float magicka{ 0.0f };
		float maxMagicka{ 0.0f };
		float stamina{ 0.0f };
		float maxStamina{ 0.0f };

		Vec3 pos{};
		Vec3 angle{};

		RE::FormID   cellFormId{ 0 };
		std::string  cellName;
		RE::FormID   worldspaceFormId{ 0 };
		std::string  worldspaceName;
		std::int32_t goldCount{ 0 };

		// v5 Fast actor state & flags
		RE::FormID    baseFormId{ 0 };
		std::uint32_t attackState{ 0 };
		std::uint32_t sitSleepState{ 0 };
		std::uint32_t weaponState{ 0 };
		std::uint32_t lifeState{ 0 };
		bool          isWeaponDrawn{ false };
		bool          isRunning{ false };
		bool          isSprinting{ false };
		bool          isSwimming{ false };
		bool          isGuard{ false };
		bool          isPlayerTeammate{ false };
		bool          isEssential{ false };
		bool          isProtected{ false };
	};

	struct FactionRankSnapshot
	{
		RE::FormID  formId{ 0 };
		std::string editorId;
		std::string name;
		std::int8_t rank{ 0 };
		bool        isVendor{ false };
	};

	struct ActiveEffectSnapshot
	{
		RE::FormID  baseEffectFormId{ 0 };
		std::string baseEffectEditorId;
		std::string name;
		RE::FormID  spellFormId{ 0 };
		float       magnitude{ 0.0f };
		float       duration{ 0.0f };
		float       elapsedSeconds{ 0.0f };
		bool        inactive{ false };
		bool        dispelled{ false };
	};

	struct ActorExtendedSnapshot
	{
		bool                              valid{ false };
		RE::FormID                        formId{ 0 };
		RE::FormID                        raceFormId{ 0 };
		std::string                       raceEditorId;
		std::string                       raceName;
		RE::FormID                        combatTargetFormId{ 0 };
		RE::FormID                        currentPackageFormId{ 0 };
		std::string                       currentPackageEditorId;
		std::vector<std::string>          keywords;
		std::vector<FactionRankSnapshot>  factions;
		std::vector<ActiveEffectSnapshot> activeEffects;

		// v5 Extended AI, combat state, equipment, furniture & location
		bool        isAlarmed{ false };
		bool        isChild{ false };
		bool        isInWater{ false };
		bool        isSwimming{ false };
		bool        isAiEnabled{ true };
		bool        isAttacking{ false };
		bool        isBlocking{ false };
		bool        isCasting{ false };
		bool        isGhost{ false };
		bool        isInBleedout{ false };
		bool        isOnMount{ false };
		bool        isOverEncumbered{ false };
		bool        isStaggering{ false };
		bool        isTrespassing{ false };
		bool        isMovementBlocked{ false };
		bool        canTalkToPlayer{ true };
		RE::FormID  crimeFactionFormId{ 0 };
		std::string crimeFactionEditorId;
		RE::FormID  equippedRightFormId{ 0 };
		RE::FormID  equippedLeftFormId{ 0 };
		RE::FormID  currentAmmoFormId{ 0 };
		RE::FormID  currentShoutFormId{ 0 };
		RE::FormID  mountFormId{ 0 };
		RE::FormID  commandingActorFormId{ 0 };
		RE::FormID  occupiedFurnitureRefId{ 0 };
		RE::FormID  occupiedFurnitureBaseId{ 0 };
		std::string occupiedFurnitureEditorId;
		RE::FormID  currentLocationFormId{ 0 };
		std::string currentLocationName;
	};

	// A projectile in flight (arrow, bolt, spell missile...), from the engine's projectile manager.
	struct ProjectileSnapshot
	{
		RE::FormID  refId{ 0 };
		RE::FormID  baseId{ 0 };
		RE::FormID  shooterId{ 0 };
		std::string kind;  // missile, arrow, grenade, beam, flame, cone, barrier
		float       pos[3]{};
		float       velocity[3]{};  // units/s
		float       livingTime{ 0.0f };
		float       distanceMoved{ 0.0f };
		bool        hasImpact{ false };  // it hit something (the first impact below)
		float       impactPos[3]{};
		RE::FormID  impactRefId{ 0 };  // 0 = landscape / no reference
	};

	// Player camera in world space: where it is and where it looks.
	struct CameraSnapshot
	{
		bool  valid{ false };
		bool  firstPerson{ false };
		float pos[3]{};
		float forward[3]{};
	};

	struct NearbyRefSnapshot
	{
		RE::FormID   formId{ 0 };
		std::string  stableKey;
		std::string  name;
		std::string  editorId;
		std::uint8_t formType{ 0 };
		bool         isActor{ false };
		bool         isDead{ false };
		float        distance{ 0.0f };
		Vec3         pos{};
		RE::FormID   baseFormId{ 0 };
		std::string  baseEditorId;
		std::uint8_t baseFormType{ 0 };  // type of the base object (ALCH, INGR, WEAP...); formType is the REFR/ACHR itself
		bool         isDisabled{ false };
		bool         isLocked{ false };
		bool         is3dLoaded{ false };
	};

	struct ActorValueSnapshot
	{
		bool        valid{ false };
		std::string name;
		float       current{ 0.0f };
		float       base{ 0.0f };
		float       permanent{ 0.0f };
		float       max{ 0.0f };
	};

	struct FormSnapshot
	{
		bool         valid{ false };
		RE::FormID   formId{ 0 };
		RE::FormID   localFormId{ 0 };
		std::string  pluginName;
		std::string  stableKey;
		std::uint8_t formType{ 0 };
		std::string  editorId;
		std::string  name;
	};

	struct FormDetailsSnapshot
	{
		bool                         valid{ false };
		RE::FormID                   formId{ 0 };
		RE::FormID                   localFormId{ 0 };
		std::string                  pluginName;
		std::string                  stableKey;
		std::uint8_t                 formType{ 0 };
		std::uint8_t                 baseFormType{ 0 };  // for references: type of the base object, else = formType
		std::string                  editorId;
		std::string                  name;
		std::int32_t                 value{ 0 };
		float                        weight{ 0.0f };
		std::vector<std::string>     keywords;
		std::optional<std::uint16_t> attackDamage;
		std::optional<float>         weaponSpeed;
		std::optional<float>         weaponReach;
		std::optional<float>         weaponStagger;
		std::optional<std::uint16_t> critDamage;
		std::optional<float>         armorRating;
		std::optional<std::uint32_t> armorSlots;  // parts of the body it covers, a bit for each
		std::optional<std::int32_t>  spellCost;
		std::optional<float>         spellChargeTime;
		std::optional<float>         spellCastDuration;
		std::optional<float>         spellRange;
		std::string                  model;  // file of the 3D model, "" when the form has none
		std::optional<std::string>   furnitureUse;  // FURN: sit, sleep or lean
		std::optional<std::int32_t>  furniturePlaces;  // FURN: how many can use it at once
		std::optional<std::string>   consumeAs;  // ALCH: food, drink, potion, poison
		std::optional<bool>          isEssential;
		std::optional<bool>          isProtected;
	};

	struct WorldSnapshot
	{
		bool        valid{ false };
		float       gameHour{ 0.0f };
		float       daysPassed{ 0.0f };
		float       timeScale{ 0.0f };
		RE::FormID  weatherFormId{ 0 };
		std::string weatherEditorId;
		std::string weatherKind;  // snow, rain, cloudy, clear or ""
		RE::FormID  cellFormId{ 0 };
		std::string cellName;
		RE::FormID  worldspaceFormId{ 0 };
		std::string worldspaceName;
		bool        isInterior{ false };
		RE::FormID  locationFormId{ 0 };
		std::string locationName;
		RE::FormID  cellOwnerFormId{ 0 };  // faction or NPC
	};

	struct RefDetailsSnapshot
	{
		bool         valid{ false };
		RE::FormID   formId{ 0 };
		RE::FormID   baseFormId{ 0 };
		std::string  baseEditorId;
		std::string  stableKey;
		std::string  name;
		std::string  editorId;
		std::uint8_t formType{ 0 };
		Vec3         pos{};
		Vec3         angle{};
		// Where the plugin placed it (ExtraStartingPosition); false for runtime-created refs or
		// refs the engine keeps no start for.
		bool         hasStartPosition{ false };
		Vec3         startPos{};
		Vec3         startAngle{};
		float        scale{ 1.0f };
		RE::FormID   cellFormId{ 0 };
		RE::FormID   worldspaceFormId{ 0 };
		RE::FormID   locationFormId{ 0 };
		std::string  locationName;
		RE::FormID   ownerFormId{ 0 };
		RE::FormID   linkedRefFormId{ 0 };
		RE::FormID   leadsToFormId{ 0 };  // the door on the other side
		Vec3         leadsToPos{};        // where one stands after going through
		bool         isActor{ false };
		bool         isDead{ false };
		bool         isDisabled{ false };
		bool         is3dLoaded{ false };
		bool         isLocked{ false };
		std::int32_t lockLevel{ 0 };
		bool         isCrimeToActivate{ false };
		bool         isOffLimits{ false };
		bool         hasQuestObject{ false };
		bool         isActivationBlocked{ false };
	};

	struct CrimeGoldSnapshot
	{
		bool         valid{ false };
		RE::FormID   factionFormId{ 0 };
		std::int32_t total{ 0 };
		std::int32_t violent{ 0 };
		std::int32_t nonViolent{ 0 };
		bool         isPlayerEnemy{ false };
		bool         isPlayerExpelled{ false };
	};

	struct PlayerExtraSnapshot
	{
		bool       valid{ false };
		bool       isGodMode{ false };
		bool       isGrabbing{ false };
		RE::FormID grabbedRefFormId{ 0 };
		RE::FormID commandActorFormId{ 0 };
	};

	struct InventoryItemSnapshot
	{
		RE::FormID   formId{ 0 };
		std::string  stableKey;
		std::string  name;
		std::string  editorId;
		std::uint8_t formType{ 0 };
		std::int32_t count{ 0 };
		bool         worn{ false };
		bool         isQuest{ false };
		bool         isFavorite{ false };
		std::int32_t value{ 0 };  // of one, with its enchantment and tempering
	};

	struct QuestObjectiveSnapshot
	{
		std::uint16_t index{ 0 };
		std::uint8_t  state{ 0 };
		std::string   stateName;
		std::string   displayText;
	};

	struct QuestAliasSnapshot
	{
		std::uint32_t aliasId{ 0 };
		std::string   name;
		std::string   type;
		RE::FormID    refFormId{ 0 };
	};

	struct QuestSnapshot
	{
		bool                                valid{ false };
		RE::FormID                          formId{ 0 };
		std::string                         stableKey;
		std::string                         editorId;
		std::string                         name;
		std::uint16_t                       currentStage{ 0 };
		bool                                isRunning{ false };
		bool                                isEnabled{ false };
		bool                                isCompleted{ false };
		bool                                isActive{ false };
		bool                                isStarting{ false };
		bool                                isStopping{ false };
		bool                                isStopped{ false };
		std::vector<std::uint16_t>          executedStages;
		std::vector<QuestObjectiveSnapshot> objectives;
		std::vector<QuestAliasSnapshot>     aliases;
	};

	class GameApi
	{
	public:
		// Sync read queries (caller must NOT hold the Python GIL when calling from worker thread).
		static std::optional<ActorSnapshot>                      GetPlayerSnapshot();
		static std::optional<ActorSnapshot>                      GetActorSnapshot(RE::FormID a_formId);
		static std::optional<ActorExtendedSnapshot>              GetActorExtendedSnapshot(RE::FormID a_formId);
		static std::optional<bool>                               HasPerk(RE::FormID a_actorId, RE::FormID a_perkId);
		static std::optional<bool>                               HasSpell(RE::FormID a_actorId, RE::FormID a_spellId);
		static std::optional<bool>                               HasKeyword(RE::FormID a_actorId, std::string_view a_keywordEditorId);
		static std::optional<std::int32_t>                       GetDetectionLevel(RE::FormID a_observerId, RE::FormID a_targetId);
		static std::optional<std::vector<NearbyRefSnapshot>>     GetReferencesInRange(
			RE::FormID  a_originId,
			float       a_radius,
			std::size_t a_maxResults = 64,
			bool        a_actorsOnly = false,
			std::vector<std::uint8_t> a_baseFormTypes = {},  // empty = any; else base object types
			bool        a_includeDisabled = false);
		static std::optional<NearbyRefSnapshot>                  GetCrosshairRef();
		static std::optional<CameraSnapshot>                     GetCamera();
		// a_shooterId 0 = any shooter
		static std::optional<std::vector<ProjectileSnapshot>>    GetProjectiles(RE::FormID a_shooterId, std::uint32_t a_maxResults);
		static std::optional<float>                              GetGraphVariableFloat(RE::FormID a_actorId, std::string_view a_varName);
		static std::optional<std::int32_t>                       GetGraphVariableInt(RE::FormID a_actorId, std::string_view a_varName);
		static std::optional<bool>                               GetGraphVariableBool(RE::FormID a_actorId, std::string_view a_varName);
		static std::optional<ActorValueSnapshot>                 GetActorValue(RE::FormID a_formId, std::string_view a_avName);
		static std::optional<FormSnapshot>                       LookupForm(RE::FormID a_formId);
		static std::optional<FormSnapshot>                       LookupFormByEditorId(std::string_view a_editorId);
		static std::optional<FormSnapshot>                       LookupFormByModAndId(std::string_view a_plugin, std::uint32_t a_localId);
		static std::optional<FormSnapshot>                       LookupFormByStableKey(std::string_view a_stableKey);
		static std::optional<WorldSnapshot>                      GetWorldSnapshot();
		static std::optional<std::vector<InventoryItemSnapshot>> GetInventory(RE::FormID a_formId, std::size_t a_limit = 256);
		static std::optional<NearbyRefSnapshot>                  PlaceAtMe(
			RE::FormID a_anchorId,
			RE::FormID a_baseFormId,
			bool       a_forcePersist = false,
			bool       a_initiallyDisabled = false);
		static std::optional<bool>              IsInDialogueWithPlayer(RE::FormID a_actorId = 0);
		static std::optional<NearbyRefSnapshot> GetDialogueSpeaker();
		static std::optional<QuestSnapshot>     GetQuestSnapshot(RE::FormID a_questId);
		static std::optional<bool>              IsQuestStageDone(RE::FormID a_questId, std::uint16_t a_stage);
		static std::optional<NearbyRefSnapshot> GetQuestAliasRef(
			RE::FormID       a_questId,
			std::uint32_t    a_aliasId,
			std::string_view a_aliasName = {});

		// v4 Sync queries & runtime form creation
		static std::optional<float>               GetGlobalValue(RE::FormID a_globalId);
		static std::optional<std::int32_t>        GetFactionRank(RE::FormID a_actorId, RE::FormID a_factionId);
		static std::optional<FormDetailsSnapshot> GetFormDetails(RE::FormID a_formId);
		static std::optional<FormSnapshot>        CloneForm(RE::FormID a_templateFormId, std::string_view a_newEditorId = {});

		// v5 Universal AI, Actor, Faction, Crime, Reference & Player Sync Queries
		static std::optional<bool>                      HasLineOfSight(RE::FormID a_observerId, RE::FormID a_targetId);
		static std::optional<bool>                      IsHostileToActor(RE::FormID a_actorId, RE::FormID a_targetId);
		static std::optional<std::int32_t>              GetRelationshipRank(RE::FormID a_actorId, RE::FormID a_targetId);
		static std::optional<std::int32_t>              GetFactionReaction(RE::FormID a_actorId, RE::FormID a_otherId);
		static std::optional<float>                     GetHeadingAngle(RE::FormID a_refId, RE::FormID a_targetId, bool a_abs = false);
		static std::optional<float>                     GetDistance(RE::FormID a_refAId, RE::FormID a_refBId);
		static std::optional<bool>                      HasMagicEffectWithKeyword(RE::FormID a_actorId, std::string_view a_keywordEditorId);
		static std::optional<RefDetailsSnapshot>        GetRefDetails(RE::FormID a_refId);
		static std::optional<std::vector<FormSnapshot>> GetFormList(RE::FormID a_listId, std::size_t a_limit = 512);
		static std::optional<bool>                      FormListHasForm(RE::FormID a_listId, RE::FormID a_formId);
		static std::optional<CrimeGoldSnapshot>         GetCrimeGold(RE::FormID a_factionId);
		static std::optional<PlayerExtraSnapshot>       GetPlayerExtra();

		// Async validated mutations posted to GameThreadDispatcher.
		static bool RestoreActorValue(RE::FormID a_formId, std::string a_avName, float a_amount);
		static bool DamageActorValue(RE::FormID a_formId, std::string a_avName, float a_amount);
		static bool ModActorValue(RE::FormID a_formId, std::string a_avName, float a_amount);
		static bool ShowNotification(std::string a_text);
		static bool PrintConsole(std::string a_text);
		static bool AddItem(RE::FormID a_actorId, RE::FormID a_itemId, std::int32_t a_count, bool a_silent = true);
		static bool RemoveItem(RE::FormID a_actorId, RE::FormID a_itemId, std::int32_t a_count, bool a_silent = true);

		// P1/P2 Magic, Equipment & Animation mutations
		static bool AddSpell(RE::FormID a_actorId, RE::FormID a_spellId);
		static bool RemoveSpell(RE::FormID a_actorId, RE::FormID a_spellId);
		static bool CastSpell(
			RE::FormID a_casterId,
			RE::FormID a_spellId,
			RE::FormID a_targetId,
			float      a_effectiveness = 1.0f,
			float      a_magnitudeOverride = 0.0f);
		static bool DispelSpell(RE::FormID a_actorId, RE::FormID a_spellId, RE::FormID a_casterId = 0);
		static bool EquipItem(
			RE::FormID    a_actorId,
			RE::FormID    a_itemId,
			std::uint32_t a_count = 1,
			bool          a_force = false,
			bool          a_silent = false);
		static bool UnequipItem(
			RE::FormID    a_actorId,
			RE::FormID    a_itemId,
			std::uint32_t a_count = 1,
			bool          a_force = false,
			bool          a_silent = false);
		static bool EquipSpell(RE::FormID a_actorId, RE::FormID a_spellId, RE::FormID a_equipSlotId = 0);
		static bool EquipShout(RE::FormID a_actorId, RE::FormID a_shoutId);
		static bool SetGraphVariableFloat(RE::FormID a_actorId, std::string a_varName, float a_value);
		static bool SetGraphVariableInt(RE::FormID a_actorId, std::string a_varName, std::int32_t a_value);
		static bool SetGraphVariableBool(RE::FormID a_actorId, std::string a_varName, bool a_value);
		static bool SendAnimationEvent(RE::FormID a_actorId, std::string a_eventName);

		// v3 Positioning, Spawning, AI & Quests
		static bool SetPosition(RE::FormID a_refId, float a_x, float a_y, float a_z);
		static bool SetAngle(RE::FormID a_refId, float a_x, float a_y, float a_z);
		static bool MoveTo(
			RE::FormID a_refId,
			RE::FormID a_targetRefId,
			float      a_offsetX = 0.0f,
			float      a_offsetY = 0.0f,
			float      a_offsetZ = 0.0f);
		static bool SetScale(RE::FormID a_refId, float a_scale);
		static bool SetDisabled(RE::FormID a_refId, bool a_disabled);
		static bool DeleteReference(RE::FormID a_refId);
		/// "snow", "rain", "cloudy", "clear" or "".
		static const char* WeatherKind(const RE::TESWeather* a_weather);
		static void OnFrame();  // any thread: finishes deferred deletions
		static void RestoreBasePerks();  // of NPCs: those of the base, shared by all saves
		static void ForgetSession();  // main thread, see EndSession
		static bool EvaluatePackage(RE::FormID a_actorId, bool a_immediate = false, bool a_resetAI = false);
		static bool StartCombat(RE::FormID a_actorId, RE::FormID a_targetId);
		static bool StopCombat(RE::FormID a_actorId);
		static bool StartQuest(RE::FormID a_questId);
		static bool StopQuest(RE::FormID a_questId);
		static bool ResetQuest(RE::FormID a_questId);
		static bool ForceRefIntoAlias(
			RE::FormID    a_questId,
			std::uint32_t a_aliasId,
			RE::FormID    a_refId,
			std::string   a_aliasName = {});

		// v4 Direct native state & live form authoring
		static bool SetGlobalValue(RE::FormID a_globalId, float a_value);
		static bool SetGameHour(float a_hour);
		static bool SetTimeScale(float a_scale);
		static bool SetFactionRank(RE::FormID a_actorId, RE::FormID a_factionId, std::int8_t a_rank);
		static bool RemoveFromFaction(RE::FormID a_actorId, RE::FormID a_factionId);
		static bool ForceWeather(RE::FormID a_weatherId, bool a_override = true);
		static bool ReleaseWeatherOverride();
		static bool SetActivationBlocked(RE::FormID a_refId, bool a_blocked = true);
		static bool SetEssential(RE::FormID a_actorOrNpcId, bool a_essential = true);
		static bool SetProtected(RE::FormID a_actorOrNpcId, bool a_protected = true);
		static RE::BGSKeyword* ResolveKeywordOnGameThread(std::string_view a_spec);
		static bool SetFormName(RE::FormID a_formId, std::string a_name);
		static bool SetFormValue(RE::FormID a_formId, std::int32_t a_value);
		static bool SetFormWeight(RE::FormID a_formId, float a_weight);
		static bool AddKeywordToForm(RE::FormID a_formId, std::string a_keywordSpec);
		static bool RemoveKeywordFromForm(RE::FormID a_formId, std::string a_keywordSpec);
		static bool EditWeapon(
			RE::FormID                   a_weaponId,
			std::optional<std::uint16_t> a_damage = std::nullopt,
			std::optional<float>         a_speed = std::nullopt,
			std::optional<float>         a_reach = std::nullopt,
			std::optional<float>         a_stagger = std::nullopt,
			std::optional<std::uint16_t> a_critDamage = std::nullopt);
		static bool EditArmor(RE::FormID a_armorId, float a_armorRating);
		static bool EditSpell(
			RE::FormID                  a_spellId,
			std::optional<std::int32_t> a_costOverride = std::nullopt,
			std::optional<float>        a_chargeTime = std::nullopt,
			std::optional<float>        a_castDuration = std::nullopt,
			std::optional<float>        a_range = std::nullopt);

		// v5 Universal AI, Packages, Headtracking, Crime, References, FormLists, Audio & Player Mutations
		static bool InitiateFlee(
			RE::FormID a_actorId,
			RE::FormID a_fleeFromId,
			bool       a_runOnce = true,
			bool       a_knows = true,
			bool       a_combatMode = false,
			float      a_fleeFromDist = 500.0f,
			float      a_fleeToDist = 1000.0f);
		static bool SetRunOncePackage(RE::FormID a_actorId, RE::FormID a_packageId);
		static bool PutCreatedPackage(
			RE::FormID a_actorId,
			RE::FormID a_packageId,
			bool       a_tempPackage = true,
			bool       a_allowFromFurniture = true);
		// Runtime-created temp Travel package to a reference: overrides the actor's own schedule
		// (sandbox/eat/wander) until it arrives or ClearTravelPackage is called. speed: 0 walk,
		// 1 jog, 2 run, 3 fast walk.
		static bool TravelToRef(RE::FormID a_actorId, RE::FormID a_targetId, float a_radius = 64.0f, std::uint8_t a_speed = 0);
		static bool ClearTravelPackage(RE::FormID a_actorId);
		static bool EndInterruptPackage(RE::FormID a_actorId, bool a_skipDialogue = false);
		static bool StopAlarmOnActor(RE::FormID a_actorId);
		static bool SetHeadtrackTarget(RE::FormID a_actorId, RE::FormID a_targetRefId, std::uint32_t a_type = 2);
		static bool SetHeadtrackPosition(RE::FormID a_actorId, float a_x, float a_y, float a_z);
		static bool ClearHeadtrackTarget(RE::FormID a_actorId, std::uint32_t a_type = 2, bool a_defaultHold = false);
		static bool DrawWeapon(RE::FormID a_actorId, bool a_draw = true);
		static bool SetDontMove(RE::FormID a_actorId, bool a_dontMove = true);
		static bool StopMoving(RE::FormID a_actorId, float a_delta = 0.0f);
		static bool EnableAI(RE::FormID a_actorId, bool a_enable = true);
		static bool SetPlayerTeammate(RE::FormID a_actorId, bool a_teammate = true);
		static bool SetActorBehaviorFlags(
			RE::FormID          a_actorId,
			std::optional<bool> a_noBleedoutRecovery = std::nullopt,
			std::optional<bool> a_attackingDisabled = std::nullopt,
			std::optional<bool> a_castingDisabled = std::nullopt,
			std::optional<bool> a_allowPcDialogue = std::nullopt);
		static bool SetAlpha(RE::FormID a_actorId, float a_alpha = 1.0f);
		static bool SetExpression(RE::FormID a_actorId, std::uint32_t a_idx, float a_value);
		static bool ClearExpressionOverride(RE::FormID a_actorId);
		static bool PlayIdle(RE::FormID a_actorId, RE::FormID a_idleId, RE::FormID a_targetRefId = 0);
		// Plays a graph event (or an idle form when a_idleId != 0) and reports whether the actor took it.
		static std::optional<bool> PlayAnimation(
			RE::FormID a_actorId, std::string a_eventName, RE::FormID a_idleId, RE::FormID a_targetRefId);
		static bool StopCurrentIdle(RE::FormID a_actorId, bool a_force = true);
		static bool ClearFurniture(RE::FormID a_actorId);
		static bool InterruptCast(RE::FormID a_actorId, bool a_restoreMagicka = false);
		static bool KnockExplosion(RE::FormID a_actorId, float a_x, float a_y, float a_z, float a_magnitude = 1.0f);
		static bool KnockParalyze(RE::FormID a_actorId);
		static bool CreateDetectionEvent(
			RE::FormID   a_actorId,
			float        a_x,
			float        a_y,
			float        a_z,
			std::int32_t a_soundLevel = 50,
			RE::FormID   a_sourceRefId = 0);
		static bool KillActor(RE::FormID a_actorId);
		static bool ResurrectActor(RE::FormID a_actorId, bool a_resetInventory = false, bool a_attach3d = true);
		static bool AddPerk(RE::FormID a_actorId, RE::FormID a_perkId, std::uint32_t a_rank = 0);
		static bool RemovePerk(RE::FormID a_actorId, RE::FormID a_perkId);
		static bool AddShout(RE::FormID a_actorId, RE::FormID a_shoutId);
		static bool UnlockWord(RE::FormID a_actorId, RE::FormID a_wordId);
		static bool SetDefaultOutfit(RE::FormID a_actorId, RE::FormID a_outfitId, bool a_update3d = true);
		static bool ResetInventory(RE::FormID a_actorId, bool a_leveledOnly = false);
		static bool EndDialogue(RE::FormID a_actorId);
		static bool ModCrimeGold(RE::FormID a_factionId, std::int32_t a_amount, bool a_violent = false);
		static bool SetCrimeGold(RE::FormID a_factionId, std::int32_t a_gold, bool a_violent = false);
		static bool ClearAllCrimeGold(RE::FormID a_factionId = 0);
		static bool PlayerPayCrimeGold(RE::FormID a_factionId, bool a_removeStolen = true, bool a_goToJail = false);
		static bool SendPlayerToJail(RE::FormID a_factionId, bool a_removeInventory = true, bool a_realJail = true);
		static bool SetFactionAlly(
			RE::FormID a_factionAId,
			RE::FormID a_factionBId,
			bool       a_selfFriend = false,
			bool       a_otherFriend = false);
		static bool SetFactionEnemy(
			RE::FormID a_factionAId,
			RE::FormID a_factionBId,
			bool       a_selfNeutral = false,
			bool       a_otherNeutral = false);
		static bool StealAlarm(
			RE::FormID   a_thiefId,
			RE::FormID   a_refId,  // the thing, or somebody near by
			RE::FormID   a_itemId,
			std::int32_t a_num = 1,
			std::int32_t a_total = 1,
			RE::FormID   a_ownerId = 0,
			bool         a_allowWarning = true);
		static bool TrespassAlarm(
			RE::FormID   a_trespasserId,
			RE::FormID   a_refId,
			RE::FormID   a_ownershipId = 0,
			std::int32_t a_crime = -1);
		static bool ClearQuestAlias(RE::FormID a_questId, std::uint32_t a_aliasId = 0, std::string a_aliasName = {});
		static bool ActivateRef(RE::FormID a_refId, RE::FormID a_activatorId, bool a_defaultProcessingOnly = false);
		static bool SetLock(RE::FormID a_refId, bool a_locked, std::int32_t a_lockLevel = -1);
		static bool SetRefOwner(RE::FormID a_refId, RE::FormID a_ownerFormId);
		static bool SetRefCollision(RE::FormID a_refId, bool a_enabled = true);
		static bool SetRefDisplayName(RE::FormID a_refId, std::string a_name, bool a_force = true);
		static bool MoveToNearestNavmesh(RE::FormID a_refId, float a_minOffset = 0.0f);
		static bool PlayRefAnimation(RE::FormID a_refId, std::string a_fromSeq, std::string a_toSeq);
		static bool ApplyEffectShader(RE::FormID a_refId, RE::FormID a_shaderId, float a_duration = -1.0f);
		static bool ApplyArtObject(RE::FormID a_refId, RE::FormID a_artId, float a_duration = -1.0f);
		static bool AddFormToList(RE::FormID a_listId, RE::FormID a_formId);
		static bool PlaySound(RE::FormID a_soundFormId, RE::FormID a_actorId = 0);
		static bool AddSkillExperience(std::string a_skillName, float a_amount);
		static bool SetGodMode(bool a_enabled);
		static bool SetPlayerAiDriven(bool a_enabled);

		// Shared helpers for modular GameApi translation units (Game Thread only)
		static FormSnapshot                 BuildFormSnapshot(const RE::TESForm* a_form);
		static std::optional<std::uint32_t> ResolveQuestAliasId(
			const RE::TESQuest* a_quest,
			std::uint32_t       a_aliasId,
			std::string_view    a_aliasName);

		static std::optional<RE::ActorValue> ParseActorValueName(std::string_view a_name);
		// Game thread, once at kDataLoaded: snapshot engine actor-value names so parsing never
		// calls into the engine from the Python worker thread.
		static void BuildActorValueNameCache();
	};
}
