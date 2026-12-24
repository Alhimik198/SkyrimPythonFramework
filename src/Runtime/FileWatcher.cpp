#include "Runtime/FileWatcher.h"

#include "Core/Paths.h"

namespace SPF::Runtime
{
	namespace
	{
		std::string NormalizeRelPath(std::wstring_view a_relWide)
		{
			std::string utf8 = Core::Paths::WideToUtf8(a_relWide);
			std::replace(utf8.begin(), utf8.end(), '\\', '/');
			return utf8;
		}

		bool EndsWithInsensitive(std::string_view a_str, std::string_view a_suffix)
		{
			if (a_str.size() < a_suffix.size()) {
				return false;
			}
			const auto tail = a_str.substr(a_str.size() - a_suffix.size());
			return std::equal(
				tail.begin(),
				tail.end(),
				a_suffix.begin(),
				[](char a_lhs, char a_rhs) {
					return std::tolower(static_cast<unsigned char>(a_lhs)) ==
						   std::tolower(static_cast<unsigned char>(a_rhs));
				});
		}
	}

	FileWatcher* FileWatcher::GetSingleton()
	{
		static FileWatcher instance;
		return &instance;
	}

	FileWatcher::~FileWatcher()
	{
		// Static destructor (DLL_PROCESS_DETACH, loader lock held): never join here.
		running_.store(false, std::memory_order_release);
		if (stopEvent_) {
			SetEvent(stopEvent_);
		}
		if (worker_.joinable()) {
			worker_.detach();
		}
	}

	bool FileWatcher::IsWatchedFile(std::string_view a_relPath)
	{
		if (a_relPath.find("__pycache__") != std::string_view::npos) {
			return false;
		}
		return EndsWithInsensitive(a_relPath, ".py") ||
			   EndsWithInsensitive(a_relPath, "/spf_module.json") ||
			   a_relPath == "spf_module.json";
	}

	void FileWatcher::Start(const std::filesystem::path& a_watchDir, std::uint32_t a_debounceMs)
	{
		Stop();

		std::error_code ec;
		std::filesystem::create_directories(a_watchDir, ec);

		{
			std::scoped_lock lock(mutex_);
			watchDir_ = a_watchDir;
			// A reload waits until the file has been quiet this long: editors that save in several
			// writes (or autosave mid-typing) never hand a half-written script to the loader.
			debounce_ = std::chrono::milliseconds(std::max<std::uint32_t>(500, a_debounceMs));
			pending_.clear();
		}

		stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (!stopEvent_) {
			logger::warn("FileWatcher failed to create stop event (err={})", GetLastError());
			return;
		}

		running_.store(true, std::memory_order_release);
		worker_ = std::jthread([this]() { WatchLoop(); });
		logger::info("FileWatcher started on '{}'", Core::Paths::PathToUtf8(a_watchDir));
	}

	void FileWatcher::Stop()
	{
		running_.store(false, std::memory_order_release);
		if (stopEvent_) {
			SetEvent(stopEvent_);
		}
		if (worker_.joinable()) {
			worker_.join();
		}
		if (stopEvent_) {
			CloseHandle(stopEvent_);
			stopEvent_ = nullptr;
		}
	}

	std::vector<std::string> FileWatcher::PopChangedFiles()
	{
		std::vector<std::string> ready;
		const auto now = std::chrono::steady_clock::now();

		std::scoped_lock lock(mutex_);
		for (auto it = pending_.begin(); it != pending_.end();) {
			if ((now - it->second) >= debounce_) {
				ready.push_back(it->first);
				it = pending_.erase(it);
			} else {
				++it;
			}
		}
		std::sort(ready.begin(), ready.end());
		return ready;
	}

	void FileWatcher::PollChanges(
		const std::filesystem::path&                                              a_dirPath,
		std::unordered_map<std::string, std::pair<std::int64_t, std::uintmax_t>>& a_snapshot,
		bool                                                                      a_emitEvents,
		std::string_view                                                          a_prefix)
	{
		std::unordered_map<std::string, std::pair<std::int64_t, std::uintmax_t>> current;
		std::error_code ec;
		constexpr auto  kOpts = std::filesystem::directory_options::skip_permission_denied;

		for (std::filesystem::recursive_directory_iterator it(a_dirPath, kOpts, ec), end; it != end && !ec; it.increment(ec)) {
			if (!it->is_regular_file(ec)) {
				continue;
			}
			std::error_code relEc;
			const auto      relPath = std::filesystem::relative(it->path(), a_dirPath, relEc);
			if (relEc) {
				continue;
			}
			std::string relUtf8 = Core::Paths::PathToUtf8(relPath);
			std::replace(relUtf8.begin(), relUtf8.end(), '\\', '/');
			if (!a_prefix.empty()) {
				relUtf8.insert(0, std::string(a_prefix) + "/");
			}
			if (!IsWatchedFile(relUtf8)) {
				continue;
			}
			const auto wt = it->last_write_time(ec);
			const auto sz = it->file_size(ec);
			const auto ticks = ec ? 0LL : static_cast<std::int64_t>(wt.time_since_epoch().count());
			const auto fsize = ec ? 0ULL : sz;
			current.emplace(std::move(relUtf8), std::pair{ ticks, fsize });
		}

		if (a_emitEvents) {
			const auto       now = std::chrono::steady_clock::now();
			std::scoped_lock lock(mutex_);
			for (const auto& [rel, stamp] : current) {
				const auto prevIt = a_snapshot.find(rel);
				if (prevIt == a_snapshot.end() || prevIt->second != stamp) {
					pending_[rel] = now;
				}
			}
			for (const auto& [rel, _] : a_snapshot) {
				if (current.find(rel) == current.end()) {
					pending_[rel] = now;
				}
			}
		}

		a_snapshot = std::move(current);
	}

	void FileWatcher::RefreshRealRoots(const std::filesystem::path& a_dirPath)
	{
		std::vector<RealRoot> next;
		std::error_code       ec;
		for (std::filesystem::directory_iterator it(a_dirPath, std::filesystem::directory_options::skip_permission_denied, ec), end;
			 it != end && !ec; it.increment(ec)) {
			if (!it->is_directory(ec)) {
				continue;
			}
			const auto manifest = it->path() / "spf_module.json";
			if (!std::filesystem::is_regular_file(manifest, ec)) {
				continue;
			}
			const auto realDir = Core::Paths::ResolveRealFile(manifest).parent_path();
			// Compare the paths, not the files: under MO2 both paths open the same file, yet directory
			// listings of the virtual folder keep the old times and sizes, so edits would go unnoticed.
			if (realDir.empty() || _wcsicmp(realDir.c_str(), it->path().c_str()) == 0) {
				continue;  // not redirected: the main watch already covers it
			}
			RealRoot root;
			root.real = realDir;
			root.folder = Core::Paths::PathToUtf8(it->path().filename());
			for (auto& old : realRoots_) {
				if (old.real == realDir) {
					root.snapshot = std::move(old.snapshot);
				}
			}
			if (root.snapshot.empty()) {
				PollChanges(root.real, root.snapshot, false, root.folder);
			}
			next.push_back(std::move(root));
		}
		if (next.size() != realRoots_.size()) {
			logger::info("FileWatcher: {} module folder(s) live outside '{}' (MO2); watching them directly.",
				next.size(), Core::Paths::PathToUtf8(a_dirPath));
		}
		realRoots_ = std::move(next);
	}

	void FileWatcher::PollRealRoots()
	{
		for (auto& root : realRoots_) {
			PollChanges(root.real, root.snapshot, true, root.folder);
		}
	}

	void FileWatcher::WatchLoop()
	{
		std::filesystem::path dirPath;
		{
			std::scoped_lock lock(mutex_);
			dirPath = watchDir_;
		}

		std::unordered_map<std::string, std::pair<std::int64_t, std::uintmax_t>> fileSnapshot;
		PollChanges(dirPath, fileSnapshot, false);
		realRoots_.clear();
		RefreshRealRoots(dirPath);
		auto lastRealPoll = std::chrono::steady_clock::now();
		auto lastRootsRefresh = lastRealPoll;
		auto pollReal = [&]() {
			const auto now = std::chrono::steady_clock::now();
			if (now - lastRootsRefresh >= std::chrono::seconds(5)) {
				lastRootsRefresh = now;
				RefreshRealRoots(dirPath);
			}
			if (now - lastRealPoll >= std::chrono::milliseconds(500)) {
				lastRealPoll = now;
				PollRealRoots();
			}
		};

		constexpr DWORD kPollIntervalMs = 500;
		auto runPollingFallback = [&](std::string_view a_reason) {
			logger::info("FileWatcher falling back to mtime polling ({} ms) on '{}' ({}).",
				kPollIntervalMs, Core::Paths::PathToUtf8(dirPath), a_reason);
			while (running_.load(std::memory_order_acquire)) {
				const DWORD waitRes = WaitForSingleObject(stopEvent_, kPollIntervalMs);
				if (waitRes == WAIT_OBJECT_0 || !running_.load(std::memory_order_acquire)) {
					break;
				}
				PollChanges(dirPath, fileSnapshot, true);
				pollReal();
			}
		};

		const HANDLE dirHandle = CreateFileW(
			dirPath.c_str(),
			FILE_LIST_DIRECTORY,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr,
			OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
			nullptr);

		if (dirHandle == INVALID_HANDLE_VALUE) {
			logger::warn("FileWatcher could not open '{}': err={}", Core::Paths::PathToUtf8(dirPath), GetLastError());
			runPollingFallback("CreateFileW failed");
			return;
		}

		const HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (!ioEvent) {
			CloseHandle(dirHandle);
			runPollingFallback("CreateEventW failed");
			return;
		}

		alignas(DWORD) std::array<std::uint8_t, 32768> buffer{};
		constexpr DWORD kNotifyFilter =
			FILE_NOTIFY_CHANGE_FILE_NAME |
			FILE_NOTIFY_CHANGE_LAST_WRITE |
			FILE_NOTIFY_CHANGE_CREATION |
			FILE_NOTIFY_CHANGE_SIZE;

		OVERLAPPED overlapped{};
		bool       ioPending = false;
		bool       switchToPolling = false;

		while (running_.load(std::memory_order_acquire)) {
			if (!ioPending) {
				ResetEvent(ioEvent);
				overlapped = OVERLAPPED{};
				overlapped.hEvent = ioEvent;

				DWORD      bytesReturned = 0;
				const BOOL issued = ReadDirectoryChangesW(
					dirHandle,
					buffer.data(),
					static_cast<DWORD>(buffer.size()),
					TRUE,
					kNotifyFilter,
					&bytesReturned,
					&overlapped,
					nullptr);

				if (!issued) {
					const DWORD err = GetLastError();
					if (err != ERROR_IO_PENDING) {
						logger::warn("FileWatcher ReadDirectoryChangesW failed (err={})", err);
						switchToPolling = true;
						break;
					}
				}
				ioPending = true;
			}

			pollReal();
			HANDLE      waitHandles[2]{ ioEvent, stopEvent_ };
			const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, kPollIntervalMs);
			if (waitRes == WAIT_OBJECT_0 + 1 || !running_.load(std::memory_order_acquire)) {
				if (ioPending) {
					CancelIoEx(dirHandle, &overlapped);
					// Wait for the cancelled request to complete before buffer/overlapped go away.
					DWORD ignored = 0;
					GetOverlappedResult(dirHandle, &overlapped, &ignored, TRUE);
					ioPending = false;
				}
				break;
			}
			if (waitRes == WAIT_TIMEOUT) {
				// Keep existing ReadDirectoryChangesW request pending; run USVFS mtime fallback poll.
				PollChanges(dirPath, fileSnapshot, true);
				continue;
			}
			if (waitRes != WAIT_OBJECT_0) {
				if (ioPending) {
					CancelIoEx(dirHandle, &overlapped);
					// Wait for the cancelled request to complete before buffer/overlapped go away.
					DWORD ignored = 0;
					GetOverlappedResult(dirHandle, &overlapped, &ignored, TRUE);
					ioPending = false;
				}
				switchToPolling = true;
				break;
			}

			ioPending = false;
			DWORD transferred = 0;
			if (!GetOverlappedResult(dirHandle, &overlapped, &transferred, FALSE) || transferred == 0) {
				continue;
			}

			const auto       now = std::chrono::steady_clock::now();
			std::size_t      offset = 0;
			{
				std::scoped_lock lock(mutex_);
				while (offset + offsetof(FILE_NOTIFY_INFORMATION, FileName) <= transferred) {
					const auto*             info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data() + offset);
					const std::wstring_view relWide(info->FileName, info->FileNameLength / sizeof(wchar_t));
					const std::string       relPath = NormalizeRelPath(relWide);

					if (IsWatchedFile(relPath)) {
						pending_[relPath] = now;
					}

					if (info->NextEntryOffset == 0) {
						break;
					}
					offset += info->NextEntryOffset;
				}
			}

			// Sync baseline snapshot so the next 500 ms fallback poll does not double-emit this edit.
			PollChanges(dirPath, fileSnapshot, false);
		}

		CloseHandle(ioEvent);
		CloseHandle(dirHandle);

		if (switchToPolling && running_.load(std::memory_order_acquire)) {
			runPollingFallback("ReadDirectoryChangesW fallback");
		}
	}
}
