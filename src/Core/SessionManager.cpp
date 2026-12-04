#include "Core/SessionManager.h"

namespace SPF::Core
{
	SessionManager* SessionManager::GetSingleton()
	{
		static SessionManager singleton;
		return &singleton;
	}

	std::uint64_t SessionManager::Generation() const noexcept
	{
		return generation_.load(std::memory_order_acquire);
	}

	bool SessionManager::IsInGame() const noexcept
	{
		return inGame_.load(std::memory_order_acquire);
	}

	void SessionManager::OnDataLoaded()
	{
		generation_.fetch_add(1, std::memory_order_acq_rel);
	}

	void SessionManager::OnPreLoadGame()
	{
		inGame_.store(false, std::memory_order_release);
		const auto gen = generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
		logger::info("[Session] PreLoadGame -> generation={}", gen);
	}

	void SessionManager::OnPostLoadGame()
	{
		inGame_.store(true, std::memory_order_release);
		logger::info("[Session] PostLoadGame -> generation={}", Generation());
	}

	void SessionManager::OnNewGame()
	{
		const auto gen = generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
		inGame_.store(true, std::memory_order_release);
		logger::info("[Session] NewGame -> generation={}", gen);
	}

	void SessionManager::OnRevert()
	{
		inGame_.store(false, std::memory_order_release);
		const auto gen = generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
		logger::info("[Session] Revert -> generation={}", gen);
	}
}
