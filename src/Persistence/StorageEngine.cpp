#include "Persistence/StorageEngine.h"
#include "Core/Paths.h"

namespace SPF::Persistence
{
	namespace
	{
		std::filesystem::path GlobalStoragePath()
		{
			return Core::Paths::GetStorageDir() / L"global.json";
		}
	}

	StorageEngine* StorageEngine::GetSingleton()
	{
		static StorageEngine singleton;
		return &singleton;
	}

	bool StorageEngine::IsGlobalScope(std::string_view a_scope) noexcept
	{
		return a_scope == "global" || a_scope.starts_with("global:");
	}

	std::optional<nlohmann::json> StorageEngine::GetJson(std::string_view a_scope, std::string_view a_key) const
	{
		std::shared_lock lk(mutex_);
		const auto&      table = IsGlobalScope(a_scope) ? globalScopes_ : saveScopes_;
		const auto       sit = table.find(std::string(a_scope));
		if (sit == table.end()) return std::nullopt;
		const auto kit = sit->second.find(std::string(a_key));
		if (kit == sit->second.end()) return std::nullopt;
		return std::optional<nlohmann::json>(kit->second);
	}

	void StorageEngine::SetJson(std::string_view a_scope, std::string_view a_key, nlohmann::json a_value)
	{
		std::unique_lock lk(mutex_);
		auto&            table = IsGlobalScope(a_scope) ? globalScopes_ : saveScopes_;
		table[std::string(a_scope)][std::string(a_key)] = std::move(a_value);
	}

	bool StorageEngine::DeleteKey(std::string_view a_scope, std::string_view a_key)
	{
		std::unique_lock lk(mutex_);
		auto&            table = IsGlobalScope(a_scope) ? globalScopes_ : saveScopes_;
		const auto       sit = table.find(std::string(a_scope));
		if (sit == table.end()) return false;
		return sit->second.erase(std::string(a_key)) > 0;
	}

	std::vector<std::string> StorageEngine::ListKeys(std::string_view a_scope) const
	{
		std::shared_lock         lk(mutex_);
		const auto&              table = IsGlobalScope(a_scope) ? globalScopes_ : saveScopes_;
		std::vector<std::string> out;
		const auto               sit = table.find(std::string(a_scope));
		if (sit == table.end()) return out;
		out.reserve(sit->second.size());
		for (const auto& [k, _] : sit->second) {
			out.push_back(k);
		}
		std::sort(out.begin(), out.end());
		return out;
	}

	bool StorageEngine::SaveGlobalToDisk()
	{
		static std::mutex fileLock;  // scripts and the save of the game may write at once
		std::scoped_lock  file(fileLock);
		nlohmann::json root = nlohmann::json::object();
		{
			std::shared_lock lk(mutex_);
			for (const auto& [scope, kvs] : globalScopes_) {
				nlohmann::json obj = nlohmann::json::object();
				for (const auto& [k, v] : kvs) {
					obj[k] = v;
				}
				root[scope] = std::move(obj);
			}
		}

		const auto      dst = GlobalStoragePath();
		std::error_code ec;
		std::filesystem::create_directories(dst.parent_path(), ec);
		auto tmp = dst;
		tmp += L".tmp";

		std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		const auto dumped = root.dump(2);
		out.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
		out.flush();
		if (!out) return false;
		out.close();

		std::filesystem::rename(tmp, dst, ec);
		if (ec) {
			std::filesystem::remove(dst, ec);
			std::filesystem::rename(tmp, dst, ec);
		}
		return !ec;
	}

	bool StorageEngine::LoadGlobalFromDisk()
	{
		const auto      src = GlobalStoragePath();
		std::error_code ec;
		if (!std::filesystem::exists(src, ec)) return true;

		std::ifstream in(src, std::ios::binary);
		if (!in) return false;
		try {
			const auto j = nlohmann::json::parse(in, nullptr, true, true);
			if (!j.is_object()) return false;
			std::unique_lock lk(mutex_);
			globalScopes_.clear();
			for (const auto& [scope, kvs] : j.items()) {
				if (!kvs.is_object()) continue;
				for (const auto& [k, v] : kvs.items()) {
					globalScopes_[scope][k] = v;
				}
			}
			return true;
		} catch (const std::exception& e) {
			logger::warn("[Storage] Failed to load global.json: {}", e.what());
			return false;
		}
	}

	void StorageEngine::RevertSaveData()
	{
		std::unique_lock lk(mutex_);
		saveScopes_.clear();
	}

	void StorageEngine::SaveCosave(SKSE::SerializationInterface* a_intfc)
	{
		if (!a_intfc) return;

		nlohmann::json root = nlohmann::json::object();
		{
			std::shared_lock lk(mutex_);
			for (const auto& [scope, kvs] : saveScopes_) {
				nlohmann::json obj = nlohmann::json::object();
				for (const auto& [k, v] : kvs) {
					obj[k] = v;
				}
				root[scope] = std::move(obj);
			}
		}

		const std::string blob = root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
		const auto len = static_cast<std::uint32_t>(blob.size());
		if (len > 16u * 1024u * 1024u) {
			logger::error("[Storage] Save storage is {} bytes (> 16 MiB limit); it is not saved. A script stores too much.", len);
			return;
		}
		if (!a_intfc->OpenRecord(kCosaveRecord, kCosaveVersion)) {
			logger::error("[Storage] OpenRecord failed for SPFS.");
			return;
		}
		if (!a_intfc->WriteRecordData(&len, sizeof(len)) || (len > 0 && !a_intfc->WriteRecordData(blob.data(), len))) {
			logger::error("[Storage] WriteRecordData failed for SPFS.");
			return;
		}
		logger::info("[Storage] Saved cosave record ({} bytes).", len);
	}

	void StorageEngine::LoadCosave(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
	{
		if (!a_intfc || a_version != kCosaveVersion || a_length < sizeof(std::uint32_t)) {
			logger::warn("[Storage] Unsupported SPFS cosave record version={} len={}.", a_version, a_length);
			return;
		}

		std::uint32_t len = 0;
		if (a_intfc->ReadRecordData(&len, sizeof(len)) != sizeof(len)) {
			logger::error("[Storage] Truncated SPFS record header; save storage not restored.");
			return;
		}
		if (len == 0) return;
		if (len > 16u * 1024u * 1024u || len > a_length - sizeof(len)) {
			logger::error("[Storage] SPFS record size {} invalid (record {} bytes); save storage not restored.", len, a_length);
			return;
		}

		std::string blob(len, '\0');
		if (a_intfc->ReadRecordData(blob.data(), len) != len) {
			logger::error("[Storage] Truncated SPFS record; save storage not restored.");
			return;
		}

		try {
			const auto j = nlohmann::json::parse(blob);
			if (!j.is_object()) return;
			std::unique_lock lk(mutex_);
			saveScopes_.clear();
			for (const auto& [scope, kvs] : j.items()) {
				if (!kvs.is_object()) continue;
				for (const auto& [k, v] : kvs.items()) {
					saveScopes_[scope][k] = v;
				}
			}
			logger::info("[Storage] Loaded cosave record ({} scopes).", saveScopes_.size());
		} catch (const std::exception& e) {
			logger::error("[Storage] Failed to parse SPFS cosave: {}", e.what());
		}
	}
}
