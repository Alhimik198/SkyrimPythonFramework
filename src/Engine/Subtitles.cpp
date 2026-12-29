#include "Engine/Subtitles.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <mutex>

namespace SPF::Engine::Subtitles
{
	namespace
	{
		struct Line
		{
			RE::ObjectRefHandle speaker;
			std::string         text;
			std::uint64_t       until{ 0 };
		};

		std::mutex        g_lock;
		std::vector<Line> g_lines;

		// A line of nobody in the world. The game knows nothing of it: it is only written into the HUD.
		struct
		{
			std::uint64_t       until{ 0 };
			RE::ObjectRefHandle before;  // whose line the game had shown last
		} g_named;

		std::atomic<bool> g_any{ false };
		std::atomic<bool> g_ending{ false };  // Expire() is on its way

		// Only from PostUi or RunUiQuery: at other times a worker thread may be inside this movie.
		bool Hud(const char* a_method, const char* a_text = nullptr)
		{
			auto*      ui = RE::UI::GetSingleton();
			const auto  menu = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : nullptr;
			if (!menu || !menu->uiMovie) return false;
			const auto   path = std::string{ "_root.HUDMovieBaseInstance." } + a_method;
			RE::GFxValue text;
			if (a_text) menu->uiMovie->CreateString(&text, a_text);
			return menu->uiMovie->Invoke(path.c_str(), nullptr, a_text ? &text : nullptr, a_text ? 1 : 0);
		}

		// The HUD is told of a line only when the speaker changes, and to hide it only when a voice ends.
		void Remove(RE::SubtitleManager* a_shown, const Line& a_line)
		{
			bool hide = false;
			{
				RE::BSSpinLockGuard lock(a_shown->lock);
				auto&               list = a_shown->subtitles;
				for (auto it = list.begin(); it != list.end(); ++it) {
					if (it->speaker == a_line.speaker && it->subtitle.c_str() && a_line.text == it->subtitle.c_str()) {
						list.erase(it);
						break;
					}
				}
				if (a_shown->currentSpeaker == a_line.speaker) {
					a_shown->currentSpeaker = {};  // so that what is left in the list is shown anew
					hide = true;
				}
			}
			if (hide) Hud("HideSubtitle");
		}

		void EndNamed(RE::SubtitleManager* a_shown)
		{
			if (!std::exchange(g_named.until, 0)) return;
			bool ours = true;
			{
				RE::BSSpinLockGuard lock(a_shown->lock);  // the game may have written over it since
				ours = a_shown->subtitles.empty() || a_shown->currentSpeaker == g_named.before;
			}
			if (ours) Hud("HideSubtitle");
		}

		void Expire()
		{
			g_ending.store(false, std::memory_order_release);
			auto* shown = RE::SubtitleManager::GetSingleton();
			if (!shown) return;
			std::scoped_lock own(g_lock);
			const auto       now = ::GetTickCount64();
			std::erase_if(g_lines, [&](const Line& a_line) {
				if (now < a_line.until) return false;
				Remove(shown, a_line);
				return true;
			});
			if (g_named.until && now >= g_named.until) EndNamed(shown);
			g_any.store(!g_lines.empty() || g_named.until, std::memory_order_release);
		}
	}

	bool Show(RE::FormID a_speaker, std::string a_text, float a_seconds)
	{
		if (a_text.empty() || !std::isfinite(a_seconds) || a_seconds <= 0.0f) return false;
		return GameThreadDispatcher::GetSingleton()
			->RunUiQuery<bool>("ShowSubtitle", [id = a_speaker, text = std::move(a_text), seconds = std::min(a_seconds, 60.0f)]() {
				auto*       speaker = ObjectHandle::ResolveRefrByIdOnGameThread(id);
				auto*       shown = RE::SubtitleManager::GetSingleton();
				const auto* player = RE::PlayerCharacter::GetSingleton();
				if (!speaker || !shown || !player) return false;
				Line line{ speaker->CreateRefHandle(), text, ::GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f) };

				std::scoped_lock own(g_lock);
				EndNamed(shown);
				std::erase_if(g_lines, [&](const Line& a_old) {  // one person says one thing at a time
					if (a_old.speaker != line.speaker) return false;
					Remove(shown, a_old);
					return true;
				});
				{
					RE::SubtitleInfo info{};
					info.speaker = line.speaker;
					info.subtitle = text.c_str();
					info.targetDistance = speaker->GetPosition().GetSquaredDistance(player->GetPosition());
					info.forceDisplay = true;
					RE::BSSpinLockGuard lock(shown->lock);
					shown->subtitles.push_back(info);
				}
				g_lines.push_back(std::move(line));
				g_any.store(true, std::memory_order_release);
				return true;
			})
			.value_or(false);
	}

	bool ShowAs(std::string a_name, std::string a_text, float a_seconds)
	{
		if (a_text.empty() || !std::isfinite(a_seconds) || a_seconds <= 0.0f) return false;
		auto line = a_name.empty() ? std::move(a_text) : a_name + ": " + a_text;
		return GameThreadDispatcher::GetSingleton()
			->RunUiQuery<bool>("ShowSubtitleAs", [line = std::move(line), seconds = std::min(a_seconds, 300.0f)]() {
				auto* shown = RE::SubtitleManager::GetSingleton();
				if (!shown || !Hud("ShowSubtitle", line.c_str())) return false;
				std::scoped_lock own(g_lock);
				g_named.until = ::GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f);
				{
					RE::BSSpinLockGuard lock(shown->lock);
					g_named.before = shown->currentSpeaker;
				}
				g_any.store(true, std::memory_order_release);
				return true;
			})
			.value_or(false);
	}

	bool HideNamed()
	{
		return GameThreadDispatcher::GetSingleton()
			->RunUiQuery<bool>("HideSubtitleAs", []() {
				auto* shown = RE::SubtitleManager::GetSingleton();
				if (!shown) return false;
				std::scoped_lock own(g_lock);
				EndNamed(shown);
				return true;
			})
			.value_or(false);
	}

	void Forget()
	{
		std::scoped_lock own(g_lock);
		if (g_any.load(std::memory_order_acquire)) {
			GameThreadDispatcher::GetSingleton()->PostUi("HideSubtitle", [] { Hud("HideSubtitle"); }, false);
		}
		g_ending.store(false, std::memory_order_release);  // a task of the old session never runs
		g_named.until = 0;
		g_lines.clear();
		g_any.store(false, std::memory_order_release);
	}

	void OnFrame()
	{
		if (!g_any.load(std::memory_order_acquire)) return;
		{
			std::scoped_lock own(g_lock);
			const auto       now = ::GetTickCount64();
			if (!(g_named.until && now >= g_named.until) && std::ranges::none_of(g_lines, [&](const Line& a_line) { return now >= a_line.until; })) return;
		}
		if (g_ending.exchange(true, std::memory_order_acq_rel)) return;
		if (!GameThreadDispatcher::GetSingleton()->PostUi("EndSubtitles", Expire)) g_ending.store(false, std::memory_order_release);
	}
}
