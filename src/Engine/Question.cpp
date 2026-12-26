#include "Engine/Question.h"

#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/PlayerControl.h"

namespace SPF::Engine::Question
{
	namespace
	{
		// The game shows no more buttons than this.
		constexpr std::size_t  kMaxButtons = 10;
		constexpr std::size_t  kInOneRow = 3;
		constexpr std::int32_t kScriptPriority = 25;
		constexpr std::int32_t kMenuDepth = 10;

		std::atomic<const RE::MessageBoxData*> g_box{ nullptr };  // the last one shown; only compared

		class Answered : public RE::IMessageBoxCallback
		{
		public:
			explicit Answered(std::uint32_t a_id) : _id(a_id) {}

			void Run(std::uint8_t a_button) override
			{
				g_box.store(nullptr, std::memory_order_release);
				EventBridge::GetSingleton()->EmitSyntheticEvent("question_answered", "native", { { "question_id", _id }, { "button", a_button } });
			}

		private:
			std::uint32_t _id;
		};
	}

	bool Show(std::uint32_t a_id, std::string a_text, std::vector<std::string> a_buttons, std::int32_t a_cancel)
	{
		if (a_text.empty() || a_buttons.empty() || a_buttons.size() > kMaxButtons) return false;
		return GameThreadDispatcher::GetSingleton()
			->RunSyncQuery<bool>("AskQuestion", [id = a_id, text = std::move(a_text), buttons = std::move(a_buttons), cancel = a_cancel]() {
				const auto* factories = RE::MessageDataFactoryManager::GetSingleton();
				const auto* names = RE::InterfaceStrings::GetSingleton();
				const auto* creator = factories && names ? factories->GetCreator<RE::MessageBoxData>(names->messageBoxData) : nullptr;
				auto*       box = creator ? creator->Create() : nullptr;
				if (!box) return false;
				box->bodyText = text.c_str();
				for (const auto& button : buttons) box->buttonText.push_back(button.c_str());
				box->warningType = kScriptPriority;
				box->menuDepth = kMenuDepth;
				box->cancelButtonIndex = cancel;
				box->isCancellable = cancel >= 0;
				box->verticalButtons = buttons.size() > kInOneRow;
				box->callback = RE::make_smart<Answered>(id);
				g_box.store(cancel >= 0 ? box : nullptr, std::memory_order_release);
				RE::MessageBoxMenu::QueueMessage(box);
				return true;
			})
			.value_or(false);
	}

	void Forget() { g_box.store(nullptr, std::memory_order_release); }

	bool Cancel()
	{
		if (!g_box.load(std::memory_order_acquire)) return false;
		return GameThreadDispatcher::GetSingleton()
			->RunSyncQuery<bool>("CancelQuestion", []() {
				const auto* open = RE::MessageBoxMenu::GetCurrentMessageBoxData();
				if (!open || open != g_box.load(std::memory_order_acquire)) return false;
				const double button = open->cancelButtonIndex;
				g_box.store(nullptr, std::memory_order_release);
				return PlayerControl::CallMenu(std::string(RE::MessageBoxMenu::MENU_NAME), "buttonPress", { 0.0, button });
			})
			.value_or(false);
	}
}
