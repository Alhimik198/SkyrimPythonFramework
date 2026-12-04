#pragma once

namespace SPF::Core
{
	class SessionManager
	{
	public:
		static SessionManager* GetSingleton();

		std::uint64_t Generation() const noexcept;
		bool          IsInGame() const noexcept;

		void OnDataLoaded();
		void OnPreLoadGame();
		void OnPostLoadGame();
		void OnNewGame();
		void OnRevert();

	private:
		SessionManager() = default;

		std::atomic<std::uint64_t> generation_{ 1 };
		std::atomic<bool>          inGame_{ false };
	};
}
