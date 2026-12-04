#pragma once

namespace SPF::Persistence
{
	class StorageEngine
	{
	public:
		static constexpr std::uint32_t kCosaveRecord = 'SPFS';
		static constexpr std::uint32_t kCosaveVersion = 1;

		static StorageEngine* GetSingleton();

		std::optional<nlohmann::json> GetJson(std::string_view a_scope, std::string_view a_key) const;
		void                          SetJson(std::string_view a_scope, std::string_view a_key, nlohmann::json a_value);
		bool                          DeleteKey(std::string_view a_scope, std::string_view a_key);
		std::vector<std::string>      ListKeys(std::string_view a_scope) const;

		bool SaveGlobalToDisk();
		bool LoadGlobalFromDisk();

		void RevertSaveData();
		void SaveCosave(SKSE::SerializationInterface* a_intfc);
		void LoadCosave(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);

	private:
		StorageEngine() = default;

		static bool IsGlobalScope(std::string_view a_scope) noexcept;

		mutable std::shared_mutex                                               mutex_;
		std::unordered_map<std::string, std::unordered_map<std::string, nlohmann::json>> globalScopes_;
		std::unordered_map<std::string, std::unordered_map<std::string, nlohmann::json>> saveScopes_;
	};
}
