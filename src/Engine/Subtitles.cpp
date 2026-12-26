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
		std::atomic<bool> g_any{ false };

		void Remove(RE::SubtitleManager* a_shown, const Line& a_line)
		{
			RE::BSSpinLockGuard lock(a_shown->lock);
			auto&               list = a_shown->subtitles;
			for (auto it = list.begin(); it != list.end(); ++it) {
				if (it->speaker == a_line.speaker && it->subtitle.c_str() && a_line.text == it->subtitle.c_str()) {
					list.erase(it);
					return;
				}
			}
		}
	}

	bool Show(RE::FormID a_speaker, std::string a_text, float a_seconds)
	{
		if (a_text.empty() || !std::isfinite(a_seconds) || a_seconds <= 0.0f) return false;
		return GameThreadDispatcher::GetSingleton()
			->RunSyncQuery<bool>("ShowSubtitle", [id = a_speaker, text = std::move(a_text), seconds = std::min(a_seconds, 60.0f)]() {
				auto*       speaker = ObjectHandle::ResolveRefrByIdOnGameThread(id);
				auto*       shown = RE::SubtitleManager::GetSingleton();
				const auto* player = RE::PlayerCharacter::GetSingleton();
				if (!speaker || !shown || !player) return false;
				Line line{ speaker->CreateRefHandle(), text, ::GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f) };

				std::scoped_lock own(g_lock);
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

	void Forget()
	{
		std::scoped_lock own(g_lock);
		g_lines.clear();
		g_any.store(false, std::memory_order_release);
	}

	void OnFrame()
	{
		if (!g_any.load(std::memory_order_acquire)) return;
		auto* shown = RE::SubtitleManager::GetSingleton();
		if (!shown) return;
		std::scoped_lock own(g_lock);
		const auto       now = ::GetTickCount64();
		std::erase_if(g_lines, [&](const Line& a_line) {
			if (now < a_line.until) return false;
			Remove(shown, a_line);
			return true;
		});
		g_any.store(!g_lines.empty(), std::memory_order_release);
	}
}
