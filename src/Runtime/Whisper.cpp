#include "Runtime/Whisper.h"

#include "Core/Config.h"
#include "Core/Paths.h"
#include "Runtime/AgentSetup.h"

#include <bcrypt.h>
#include <dxgi.h>
#include <winhttp.h>
#include <wrl/client.h>

namespace SPF::Runtime
{
	namespace
	{
		namespace fs = std::filesystem;
		using Core::Paths;

		struct File
		{
			const wchar_t* host;
			const wchar_t* path;
			const char*    sha256;
			std::uint64_t  size;
			const char*    name;  // for the player
		};
		struct Package
		{
			const wchar_t* folder;
			File           program;
			File           model;
			const char*    audio;  // how much of the 30 s window the model looks at; "0": all of it
		};

#define SPF_MODELS L"/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/"
#define SPF_PROGRAMS L"/ggml-org/whisper.cpp/releases/download/v1.9.2/"
		constexpr Package kPackages[]{
			{ L"quick",
				{ L"github.com", SPF_PROGRAMS L"whisper-bin-x64.zip", "49dcc16de826f20bd53d44f947a1ae49dfa81f86cad67a64d80820cb192d674a", 8194445, "Whisper" },
				{ L"huggingface.co", SPF_MODELS L"ggml-base-q5_1.bin", "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898", 59707625, "base" },
				"0" },
			{ L"best",
				{ L"github.com", SPF_PROGRAMS L"whisper-cublas-12.4.0-bin-x64.zip", "443110ddaad70d4290ab2e77179e31cf712035bbc4fad56bb4519a90c917b39c", 670611449, "Whisper, CUDA" },
				{ L"huggingface.co", SPF_MODELS L"ggml-large-v3-turbo-q5_0.bin", "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2", 574041195, "large-v3-turbo" },
				"0" },
		};
#undef SPF_MODELS
#undef SPF_PROGRAMS

		constexpr DWORD kLongest = 60000;  // ms for one transcription

		const Package& Of(Whisper::Kind a_kind) { return kPackages[static_cast<int>(a_kind)]; }
		fs::path       Folder(Whisper::Kind a_kind) { return AgentSetup::Folder().parent_path() / L"whisper" / Of(a_kind).folder; }

		struct Closer
		{
			void operator()(HINTERNET a_handle) const { ::WinHttpCloseHandle(a_handle); }
		};
		using Net = std::unique_ptr<void, Closer>;

		[[noreturn]] void Fail(const std::string& a_what) { throw std::runtime_error(a_what); }

		/// To a_to, whole and with the right hash, or not at all.
		void Download(const File& a_file, const fs::path& a_to, const std::atomic<bool>& a_cancel, const std::function<void(std::uint64_t)>& a_got)
		{
			const Net session{ ::WinHttpOpen(L"TheElderPythonScrolls", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0) };
			const Net server{ session ? ::WinHttpConnect(session.get(), a_file.host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr };
			const Net request{ server ? ::WinHttpOpenRequest(server.get(), L"GET", a_file.path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr };
			if (!request || !::WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) || !::WinHttpReceiveResponse(request.get(), nullptr)) {
				Fail(std::format("no connection (error {})", ::GetLastError()));
			}
			DWORD status = 0, size = sizeof(status);
			::WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
			if (status != 200) Fail(std::format("the server answered {}", status));

			static const auto sha256 = [] {
				BCRYPT_ALG_HANDLE opened = nullptr;
				::BCryptOpenAlgorithmProvider(&opened, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
				return opened;
			}();
			BCRYPT_HASH_HANDLE raw = nullptr;
			if (!sha256 || ::BCryptCreateHash(sha256, &raw, nullptr, 0, nullptr, 0, 0) != 0) Fail("no SHA-256");
			const std::unique_ptr<void, decltype([](void* a_hash) { ::BCryptDestroyHash(a_hash); })> hash{ raw };

			std::ofstream        out(a_to, std::ios::binary | std::ios::trunc);
			std::vector<UCHAR>   part(1 << 18);
			std::uint64_t        all = 0;
			for (;;) {
				if (a_cancel) Fail("");
				DWORD got = 0;
				if (!::WinHttpReadData(request.get(), part.data(), static_cast<DWORD>(part.size()), &got)) Fail(std::format("the connection was lost (error {})", ::GetLastError()));
				if (got == 0) break;
				all += got;
				if (all > a_file.size) Fail("the file is not the expected one");
				::BCryptHashData(raw, part.data(), got, 0);
				if (!out.write(reinterpret_cast<const char*>(part.data()), got)) Fail("cannot write to the disk");
				a_got(got);
			}
			out.close();
			if (!out) Fail("cannot write to the disk");
			std::array<UCHAR, 32> digest{};
			::BCryptFinishHash(raw, digest.data(), static_cast<ULONG>(digest.size()), 0);
			std::string hex;
			for (const auto byte : digest) hex += std::format("{:02x}", byte);
			if (all != a_file.size || hex != a_file.sha256) Fail("the file is damaged or not the expected one");
		}

		/// Runs a program hidden and waits; it dies with the game. The folder is its current one, so the
		/// arguments need no paths: the name of the user may have any letters.
		DWORD Run(const fs::path& a_program, const std::wstring& a_args, const fs::path& a_folder, DWORD a_longest, const std::atomic<bool>* a_cancel)
		{
			static const HANDLE job = [] {
				const auto                           made = ::CreateJobObjectW(nullptr, nullptr);
				JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
				limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
				::SetInformationJobObject(made, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
				return made;
			}();
			std::wstring        line = L"\"" + a_program.wstring() + L"\" " + a_args;
			STARTUPINFOW        start{ sizeof(start) };
			PROCESS_INFORMATION process{};
			if (!::CreateProcessW(a_program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, a_folder.c_str(), &start, &process)) {
				Fail(std::format("a program does not start (error {})", ::GetLastError()));
			}
			::AssignProcessToJobObject(job, process.hProcess);
			::ResumeThread(process.hThread);
			DWORD      code = STILL_ACTIVE;
			const auto end = ::GetTickCount64() + a_longest;
			while (::WaitForSingleObject(process.hProcess, 100) == WAIT_TIMEOUT) {
				if (::GetTickCount64() > end || (a_cancel && *a_cancel)) {
					::TerminateProcess(process.hProcess, STILL_ACTIVE);
					::WaitForSingleObject(process.hProcess, 5000);
					break;
				}
			}
			::GetExitCodeProcess(process.hProcess, &code);
			::CloseHandle(process.hThread);
			::CloseHandle(process.hProcess);
			return code;
		}

		void WriteWav(const fs::path& a_to, const std::vector<std::int16_t>& a_sound)
		{
			const auto    bytes = static_cast<std::uint32_t>(a_sound.size() * 2);
			std::ofstream out(a_to, std::ios::binary | std::ios::trunc);
			const auto    number = [&](std::uint32_t a_value, int a_size) { out.write(reinterpret_cast<const char*>(&a_value), a_size); };
			out << "RIFF";
			number(bytes + 36, 4);
			out << "WAVEfmt ";
			number(16, 4), number(1, 2), number(1, 2), number(16000, 4), number(32000, 4), number(2, 2), number(16, 2);
			out << "data";
			number(bytes, 4);
			out.write(reinterpret_cast<const char*>(a_sound.data()), bytes);
			if (!out) Fail("cannot write to the disk");
		}

		/// What it writes about sounds, "[BLANK_AUDIO]" or "(music)", is not speech.
		std::string Words(std::string_view a_text)
		{
			std::string out;
			int         inside = 0;
			for (const char c : a_text) {
				if (c == '[' || c == '(') ++inside;
				else if (c == ']' || c == ')') inside = std::max(0, inside - 1);
				else if (!inside && static_cast<unsigned char>(c) >= ' ') out += c;
				else if (!inside && !out.empty() && out.back() != ' ') out += ' ';
			}
			const auto first = out.find_first_not_of(' ');
			return first == std::string::npos ? std::string{} : out.substr(first, out.find_last_not_of(' ') - first + 1);
		}
	}

	Whisper* Whisper::GetSingleton()
	{
		static auto* singleton = new Whisper;  // its threads may outlive the statics of the DLL
		return singleton;
	}

	bool Whisper::HasNvidia()
	{
		static const bool found = [] {
			Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
			Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
			if (FAILED(::CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
			for (UINT i = 0; factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
				DXGI_ADAPTER_DESC1 desc{};
				if (SUCCEEDED(adapter->GetDesc1(&desc)) && desc.VendorId == 0x10DE) return true;
			}
			return false;
		}();
		return found;
	}

	int Whisper::Megabytes(Kind a_kind) { return static_cast<int>((Of(a_kind).program.size + Of(a_kind).model.size) / 1000000); }

	void Whisper::Look()
	{
		for (int i = 0; i < static_cast<int>(Kind::kTotal); ++i) {
			std::error_code ec;
			state_.installed[i] = fs::is_regular_file(Folder(static_cast<Kind>(i)) / L"ready", ec);
		}
		looked_ = ::GetTickCount64();
	}

	Whisper::State Whisper::GetState()
	{
		std::scoped_lock lk(mutex_);
		if (!looked_ || (!state_.busy && ::GetTickCount64() - looked_ > 3000)) Look();  // it is also installed from outside
		return state_;
	}

	Whisper::Kind Whisper::Chosen()
	{
		std::scoped_lock lk(mutex_);
		if (!chosen_) {
			const auto kept = Core::ConfigManager::GetSingleton()->GetUiSetting("whisper");
			if (kept.is_string()) chosen_ = kept.get<std::string>() == "best" ? Kind::kBest : Kind::kQuick;
			else {
				if (!looked_) Look();
				const bool quick = state_.installed[static_cast<int>(Kind::kQuick)], best = state_.installed[static_cast<int>(Kind::kBest)];
				return best || (HasNvidia() && !quick) ? Kind::kBest : Kind::kQuick;
			}
		}
		return *chosen_;
	}

	void Whisper::Choose(Kind a_kind)
	{
		{
			std::scoped_lock lk(mutex_);
			chosen_ = a_kind;
			if (!state_.busy) state_.error.clear();
		}
		Core::ConfigManager::GetSingleton()->SetUiSetting("whisper", a_kind == Kind::kBest ? "best" : "quick");
	}

	std::optional<Whisper::Kind> Whisper::Usable()
	{
		const auto state = GetState();
		const auto chosen = Chosen();
		const auto other = chosen == Kind::kBest ? Kind::kQuick : Kind::kBest;
		if (state.installed[static_cast<int>(chosen)]) return chosen;
		if (state.installed[static_cast<int>(other)]) return other;
		return std::nullopt;
	}

	void Whisper::Install(Kind a_kind)
	{
		{
			std::scoped_lock lk(mutex_);
			if (state_.busy) return;
			state_.busy = true;
			state_.part = 0.0f;
			state_.error.clear();
		}
		cancel_ = false;
		Choose(a_kind);
		std::thread([this, a_kind] {
			const auto&     package = Of(a_kind);
			const auto      folder = Folder(a_kind);
			const auto      zip = folder / L"program.zip";
			std::string     error;
			std::error_code ec;
			try {
				fs::remove_all(folder, ec);
				fs::create_directories(folder);
				const double all = static_cast<double>(package.program.size + package.model.size);
				if (const auto space = fs::space(folder, ec); !ec && static_cast<double>(space.available) < all * 2.5) Fail("not enough space on the disk");
				double     done = 0.0;
				const auto fetch = [&](const File& a_file, const fs::path& a_to) {
					{
						std::scoped_lock lk(mutex_);
						state_.file = a_file.name;
					}
					Download(a_file, a_to, cancel_, [&](std::uint64_t a_got) {
						done += static_cast<double>(a_got);
						std::scoped_lock lk(mutex_);
						state_.part = static_cast<float>(done / all);
					});
				};
				fetch(package.program, zip);
				wchar_t system[MAX_PATH]{};
				::GetSystemDirectoryW(system, MAX_PATH);
				const auto code = Run(fs::path(system) / L"tar.exe",
					L"-xf program.zip --strip-components=1 Release/whisper-cli.exe Release/whisper.dll Release/ggml*.dll" + std::wstring(a_kind == Kind::kBest ? L" Release/cu*.dll" : L""),
					folder, 180000, &cancel_);
				fs::remove(zip, ec);
				if (cancel_) Fail("");
				if (code != 0 || !fs::is_regular_file(folder / L"whisper-cli.exe", ec)) Fail("the archive cannot be unpacked");
				fetch(package.model, folder / L"model.bin");
				std::ofstream(folder / L"ready") << "1";
				logger::info("[Whisper] installed: {}", Paths::PathToUtf8(folder));
			} catch (const std::exception& e) {
				error = Paths::WideToUtf8(Paths::Utf8ToWide(e.what()));
				fs::remove_all(folder, ec);
				logger::warn("[Whisper] not installed: {}", error.empty() ? "cancelled" : error);
			}
			std::scoped_lock lk(mutex_);
			state_.busy = false;
			state_.error = std::move(error);
			Look();
		}).detach();
	}

	void Whisper::Remove(Kind a_kind)
	{
		{
			std::scoped_lock lk(mutex_);
			if (state_.busy) return;
		}
		std::unique_lock running(run_, std::try_to_lock);
		if (!running) return;
		std::error_code ec;
		fs::remove(Folder(a_kind) / L"ready", ec);
		fs::remove_all(Folder(a_kind), ec);
		std::scoped_lock lk(mutex_);
		Look();
	}

	std::string Whisper::Transcribe(const std::vector<std::int16_t>& a_sound, std::string& a_error)
	{
		const auto       kind = Usable().value_or(Kind::kQuick);
		const auto       folder = Folder(kind);
		std::scoped_lock running(run_);
		std::error_code  ec;
		std::string      text;
		try {
			WriteWav(folder / L"heard.wav", a_sound);
			const auto threads = std::clamp(std::thread::hardware_concurrency() / 2, 2u, 8u);
			const auto start = ::GetTickCount64();
			const auto code = Run(folder / L"whisper-cli.exe",
				std::format(L"-m model.bin -f heard.wav -l auto -nt -np -t {} -ac {} -otxt -of heard", threads, Paths::Utf8ToWide(Of(kind).audio)), folder, kLongest, nullptr);
			if (code != 0) Fail(std::format("Whisper failed (code {})", code));
			std::ifstream     in(folder / L"heard.txt", std::ios::binary);
			const std::string raw{ std::istreambuf_iterator<char>(in), {} };
			text = Words(raw);
			logger::info("[Whisper] {:.1f} s of speech read in {} ms", static_cast<double>(a_sound.size()) / 16000.0, ::GetTickCount64() - start);
		} catch (const std::exception& e) {
			a_error = Paths::WideToUtf8(Paths::Utf8ToWide(e.what()));
			logger::warn("[Whisper] {}", a_error);
		}
		fs::remove(folder / L"heard.wav", ec);
		fs::remove(folder / L"heard.txt", ec);
		return text;
	}
}
