#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/Paths.h"
#include "Core/SessionManager.h"
#include "Engine/Observe.h"
#include "Engine/AnimationEvents.h"
#include "Engine/CombatHook.h"
#include "Engine/ProjectileWatcher.h"
#include "Engine/SessionEnd.h"
#include "Engine/CombatRuleEngine.h"
#include "Engine/EventBridge.h"
#include "Engine/FormJournal.h"
#include "Engine/Inspect.h"
#include "Engine/NpcControl.h"
#include "Engine/GameApi.h"
#include "Engine/GameThreadDispatcher.h"
#include "Papyrus/PapyrusBridge.h"
#include "Papyrus/PapyrusEventHook.h"
#include "Papyrus/PythonCall.h"
#include "Persistence/StorageEngine.h"
#include "Runtime/PluginRegistry.h"
#include "Runtime/AgentSetup.h"
#include "Runtime/PythonRuntime.h"
#include "SDK/SpfPluginApi.h"
#include "UI/ControlCenter.h"
#include "UI/Localization.h"
#include "UI/SmfPanel.h"

namespace
{
	constexpr std::uint32_t kSerializationUniqueId = 'SPFR';

	void SetupLogging()
	{
		auto logDir = SKSE::log::log_directory();
		if (!logDir) {
			return;
		}
		std::error_code ec;
		std::filesystem::create_directories(*logDir, ec);
		const auto logPath = *logDir / L"SkyrimPythonFramework.log";

		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), false);
		auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		log->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");

		spdlog::set_default_logger(std::move(log));
	}

	void ApplyConfiguredLogLevel()
	{
		const auto cfg = SPF::Core::ConfigManager::GetSingleton()->Get();
		spdlog::level::level_enum lvl = spdlog::level::info;
		if (cfg.logLevel == "trace") {
			lvl = spdlog::level::trace;
		} else if (cfg.logLevel == "debug") {
			lvl = spdlog::level::debug;
		} else if (cfg.logLevel == "warn" || cfg.logLevel == "warning") {
			lvl = spdlog::level::warn;
		} else if (cfg.logLevel == "error") {
			lvl = spdlog::level::err;
		}
		spdlog::set_level(lvl);
		spdlog::flush_on(lvl);
	}

	void SetupPluginRegistryHooks()
	{
		SPF::Runtime::PluginRegistry::GetSingleton()->SetHostHooks(
			[](const char* a_name, const char* a_source, const char* a_payloadJson) {
				nlohmann::json parsed = nlohmann::json::object();
				if (a_payloadJson && *a_payloadJson) {
					try {
						parsed = nlohmann::json::parse(a_payloadJson);
					} catch (...) {
						parsed = nlohmann::json{ { "raw", a_payloadJson } };
					}
				}
				SPF::Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
					a_name ? a_name : "",
					a_source ? a_source : "external_plugin",
					std::move(parsed));
			},
			[]() -> bool {
				return SPF::Runtime::PythonRuntime::GetSingleton()->IsReady();
			});
	}

	void OnExternalPluginMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg || a_msg->type != SPF_MSG_REQUEST_API || !a_msg->sender) {
			return;
		}
		if (const auto* messaging = SKSE::GetMessagingInterface(); messaging) {
			auto* apiPtr = const_cast<SPF_PluginApiV1*>(SPF::Runtime::PluginRegistry::GetSingleton()->GetApiV1());
			messaging->Dispatch(
				SPF_MSG_REQUEST_API,
				apiPtr,
				static_cast<std::uint32_t>(sizeof(SPF_PluginApiV1)),
				a_msg->sender);
		}
	}

	void OnRevert(SKSE::SerializationInterface*)
	{
		try {
			SPF::Core::SessionManager::GetSingleton()->OnRevert();
			SPF::Engine::GameThreadDispatcher::GetSingleton()->ClearSessionTasks();
			SPF::Engine::CombatRuleEngine::GetSingleton()->ClearSessionRules();
			SPF::Papyrus::PapyrusBridge::ClearAllMailboxChunks();
			SPF::UI::ControlCenter::GetSingleton()->ResetControlsOnLoad();
			SPF::Persistence::StorageEngine::GetSingleton()->RevertSaveData();
			SPF::Engine::FormJournal::GetSingleton()->Revert();
			SPF::Engine::NpcControl::GetSingleton()->OnRevert();
			SPF::Engine::EndSession();
			SPF::Papyrus::PythonCall::ClearOnRevert();
		} catch (const std::exception& e) {
			logger::error("[Serialization] OnRevert failed: {}", e.what());
		} catch (...) {
			logger::error("[Serialization] OnRevert failed (unknown exception)");
		}
	}

	void OnSave(SKSE::SerializationInterface* a_intfc)
	{
		try {
			auto* storage = SPF::Persistence::StorageEngine::GetSingleton();
			storage->SaveCosave(a_intfc);
			storage->SaveGlobalToDisk();
			SPF::Engine::FormJournal::GetSingleton()->Save(a_intfc);
			SPF::Engine::NpcControl::GetSingleton()->Save(a_intfc);
		} catch (const std::exception& e) {
			logger::error("[Serialization] OnSave failed: {}", e.what());
		} catch (...) {
			logger::error("[Serialization] OnSave failed (unknown exception)");
		}
	}

	void OnLoad(SKSE::SerializationInterface* a_intfc)
	{
		try {
			auto* storage = SPF::Persistence::StorageEngine::GetSingleton();
			storage->RevertSaveData();

			std::uint32_t type = 0;
			std::uint32_t version = 0;
			std::uint32_t length = 0;
			while (a_intfc && a_intfc->GetNextRecordInfo(type, version, length)) {
				if (type == SPF::Persistence::StorageEngine::kCosaveRecord) {
					storage->LoadCosave(a_intfc, version, length);
				} else if (type == SPF::Engine::FormJournal::kRecordType) {
					SPF::Engine::FormJournal::GetSingleton()->Load(a_intfc, version, length);
				} else if (type == SPF::Engine::NpcControl::kRecordType) {
					SPF::Engine::NpcControl::GetSingleton()->Load(a_intfc, version, length);
				}
			}
		} catch (const std::exception& e) {
			logger::error("[Serialization] OnLoad failed: {}", e.what());
		} catch (...) {
			logger::error("[Serialization] OnLoad failed (unknown exception)");
		}
	}

	void OnSKSEMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}

		const auto cfg = SPF::Core::ConfigManager::GetSingleton()->Get();

		try {
			switch (a_msg->type) {
			case SKSE::MessagingInterface::kPostPostLoad:
				SPF::Persistence::StorageEngine::GetSingleton()->LoadGlobalFromDisk();
				SPF::UI::ControlCenter::GetSingleton()->Install(cfg.uiEnabled);
				SPF::Engine::Inspect::Install();
				break;

			case SKSE::MessagingInterface::kDataLoaded:
			{
				SPF::Core::SessionManager::GetSingleton()->OnDataLoaded();
				SPF::Engine::GameThreadDispatcher::GetSingleton()->RecordGameThreadId();
				SPF::Engine::EventBridge::GetSingleton()->InstallSinks();
				SPF::Engine::GameApi::BuildActorValueNameCache();
				SPF::Papyrus::PapyrusEventHook::GetSingleton()->Install();
				SPF::Engine::ProjectileWatcher::GetSingleton()->InstallImpactHooks();
				SPF::Engine::NpcControl::GetSingleton()->Install();
				SPF::Engine::FormJournal::Install();
				SPF::Engine::AnimationEvents::GetSingleton()->Install();
				SPF::Engine::Observe::Install();
				SPF::UI::ControlCenter::GetSingleton()->VerifyHooksAtDataLoaded();
				SPF::UI::ControlCenter::GetSingleton()->InstallFallbackInputSinkIfNeeded();
				SPF::UI::SmfPanel::Register();
				if (cfg.combatHookEnabled) {
					SPF::Engine::CombatHook::GetSingleton()->Install();
				}
				SPF::Engine::EventBridge::GetSingleton()->EmitLifecycleEvent("data_loaded");
				SPF::UI::Localization::Get().Load();  // scripts ask for the language before the menu opens
				SPF::Runtime::PythonRuntime::GetSingleton()->Start();
				SPF::Runtime::AgentSetup::GetSingleton()->Start();
				break;
			}

			case SKSE::MessagingInterface::kPreLoadGame:
				try {
					const auto* name = static_cast<const char*>(a_msg->data);
					SPF::Engine::FormJournal::GetSingleton()->PrepareForLoad(
						name ? std::string_view(name, ::strnlen(name, a_msg->dataLen)) : std::string_view{}, kSerializationUniqueId, cfg.persistentClones);
				} catch (const std::exception& e) {
					logger::error("[FormJournal] clones could not be prepared for the load: {}", e.what());
				}
				SPF::Core::SessionManager::GetSingleton()->OnPreLoadGame();
				SPF::Engine::GameThreadDispatcher::GetSingleton()->ClearSessionTasks();
				SPF::Engine::NpcControl::GetSingleton()->OnPreLoad();
				SPF::Engine::EndSession();
				SPF::Engine::CombatRuleEngine::GetSingleton()->ClearSessionRules();
				SPF::Papyrus::PapyrusBridge::ClearAllMailboxChunks();
				SPF::UI::ControlCenter::GetSingleton()->ResetControlsOnLoad();
				SPF::Engine::EventBridge::GetSingleton()->EmitLifecycleEvent("game_pre_load");
				break;

			case SKSE::MessagingInterface::kPostLoadGame:
			{
				// SKSE64 (SE/AE/VR) always encodes bLoadedSuccessfully directly in the void* value (0x0/0x1)
				// while setting dataLen = 1 — NEVER dereference a_msg->data for kPostLoadGame.
				const auto rawData = reinterpret_cast<std::uintptr_t>(a_msg->data);
				const bool success = rawData != 0;
				logger::info("[Lifecycle] kPostLoadGame (success={}, rawData=0x{:X}, dataLen={})", success, rawData, a_msg->dataLen);
				if (success) {
					SPF::Core::SessionManager::GetSingleton()->OnPostLoadGame();
				} else {
					// OnLoad may already have read the failed save's cosave: drop it.
					SPF::Persistence::StorageEngine::GetSingleton()->RevertSaveData();
				}
				SPF::Engine::GameThreadDispatcher::GetSingleton()->RecordGameThreadId();
				// Defer Python notification to the first live SKSE TaskInterface frame so sync queries (e.g. get_player)
				// never time out while Skyrim finishes loading the world.
				SPF::Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
					"EmitGameLoaded",
					[success]() {
						// Re-create clones / re-apply edits on the first live frame, before game_loaded,
						// so forms_restored handlers can safely use sync queries.
						if (success) {
							SPF::Engine::FormJournal::GetSingleton()->ReplayPending();
							SPF::Engine::NpcControl::GetSingleton()->ApplyPendingUndo();
						} else {
							SPF::Engine::FormJournal::GetSingleton()->DiscardPending();
							SPF::Engine::NpcControl::GetSingleton()->DiscardPending();
						}
						SPF::Engine::EventBridge::GetSingleton()->RefreshGamePausedState();
						SPF::Engine::EventBridge::GetSingleton()->EmitLifecycleEvent(
							"game_loaded",
							nlohmann::json{ { "success", success } });
					},
					false);
				break;
			}

			case SKSE::MessagingInterface::kNewGame:
				SPF::Core::SessionManager::GetSingleton()->OnNewGame();
				SPF::Engine::GameThreadDispatcher::GetSingleton()->RecordGameThreadId();
				SPF::Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
					"EmitNewGame",
					[]() {
						SPF::Engine::EventBridge::GetSingleton()->RefreshGamePausedState();
						SPF::Engine::EventBridge::GetSingleton()->EmitLifecycleEvent("new_game");
					});
				break;

			case SKSE::MessagingInterface::kSaveGame:
				// Scripts first: they may still store things and change the world.
				SPF::Engine::EventBridge::GetSingleton()->AnnounceSaving();
				SPF::Engine::NpcControl::GetSingleton()->OnSaving();
				SPF::Persistence::StorageEngine::GetSingleton()->SaveGlobalToDisk();
				break;

			default:
				break;
			}
		} catch (const std::exception& e) {
			logger::error("[Lifecycle] OnSKSEMessage exception: {}", e.what());
		} catch (...) {
			logger::error("[Lifecycle] OnSKSEMessage unknown exception.");
		}
	}
}

extern "C" __declspec(dllexport) bool SPF_CoreInit(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, SKSE::InitInfo{ .log = false, .trampoline = true, .trampolineSize = 128 });
	SetupLogging();

	SPF::Core::ConfigManager::GetSingleton()->Load();
	ApplyConfiguredLogLevel();
	SetupPluginRegistryHooks();

	logger::info(
		"SkyrimPythonFramework v{} Core initializing (runtime {})",
		SPF_VERSION_STRING,
		REL::Module::get().version().string());
	logger::info(
		"SPF data root: '{}'",
		SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetDataRootDir()));
	logger::info(
		"SPF scripts dir: '{}'",
		SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetScriptsDir()));

	if (const auto* serialization = SKSE::GetSerializationInterface()) {
		serialization->SetUniqueID(kSerializationUniqueId);
		serialization->SetRevertCallback(OnRevert);
		serialization->SetSaveCallback(OnSave);
		serialization->SetLoadCallback(OnLoad);
	} else {
		logger::warn("SKSE SerializationInterface unavailable");
	}

	if (const auto* papyrus = SKSE::GetPapyrusInterface()) {
		if (!papyrus->Register(SPF::Papyrus::PapyrusBridge::RegisterNativeFunctions)) {
			logger::warn("Failed to register SPF Papyrus functions");
		}
	}

	const auto* messaging = SKSE::GetMessagingInterface();
	if (!messaging || !messaging->RegisterListener(OnSKSEMessage)) {
		logger::critical("Failed to register SKSE messaging listener");
		return false;
	}
	messaging->RegisterListener(nullptr, OnExternalPluginMessage);

	return true;
}
