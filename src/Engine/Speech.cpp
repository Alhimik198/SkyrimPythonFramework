#include "Engine/Speech.h"

#include <objbase.h>
#include <sapi.h>
#include <wrl/client.h>

namespace SPF::Engine::Speech
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		struct Order
		{
			std::uint64_t line{ 0 };  // 0: be silent
			std::wstring  text;
			std::wstring  voice;
			int           volume{ 100 };
			int           rate{ 0 };
		};

		// Never destroyed: the thread lives until the game is gone, longer than the statics of the DLL.
		struct Shared
		{
			std::mutex              lock;
			std::condition_variable wake;
			std::condition_variable found;
			std::optional<Order>    order;  // only the newest one counts
			std::vector<Voice>      voices;
			bool                    looked{ false };
			bool                    started{ false };
			std::uint64_t           newest{ 0 };
			std::uint64_t           over{ 0 };  // this line and all before it have ended
			std::uint64_t           failed{ 0 };
		};

		Shared& State()
		{
			static auto* state = new Shared;
			return *state;
		}

		std::wstring Wide(std::string_view a_text)
		{
			const int    size = ::MultiByteToWideChar(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0);
			std::wstring out(static_cast<std::size_t>(std::max(size, 0)), L'\0');
			::MultiByteToWideChar(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), out.data(), size);
			return out;
		}

		std::string Narrow(std::wstring_view a_text)
		{
			const int   size = ::WideCharToMultiByte(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0, nullptr, nullptr);
			std::string out(static_cast<std::size_t>(std::max(size, 0)), '\0');
			::WideCharToMultiByte(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), out.data(), size, nullptr, nullptr);
			return out;
		}

		/// A string that COM gave us.
		std::wstring Take(wchar_t* a_text)
		{
			std::wstring out = a_text ? a_text : L"";
			::CoTaskMemFree(a_text);
			return out;
		}

		std::string LanguageOf(ISpObjectToken* a_token)
		{
			ComPtr<ISpDataKey> attributes;
			wchar_t*           hex = nullptr;
			if (FAILED(a_token->OpenKey(L"Attributes", &attributes)) || FAILED(attributes->GetStringValue(L"Language", &hex))) return {};
			const auto lcid = static_cast<LCID>(std::wcstoul(Take(hex).c_str(), nullptr, 16));  // "409;9"
			wchar_t    name[LOCALE_NAME_MAX_LENGTH]{};
			return ::LCIDToLocaleName(lcid, name, LOCALE_NAME_MAX_LENGTH, 0) > 0 ? Narrow(name) : std::string{};
		}

		std::vector<Voice> Look()
		{
			std::vector<Voice> out;
			// The newer voices of Windows 10 and 11 stand apart from the old ones.
			for (const auto* where : { SPCAT_VOICES, L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices" }) {
				ComPtr<ISpObjectTokenCategory> category;
				ComPtr<IEnumSpObjectTokens>    tokens;
				if (FAILED(::CoCreateInstance(__uuidof(SpObjectTokenCategory), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&category))) ||
					FAILED(category->SetId(where, FALSE)) || FAILED(category->EnumTokens(nullptr, nullptr, &tokens))) {
					continue;
				}
				wchar_t*   first = nullptr;
				const auto usual = out.empty() && SUCCEEDED(category->GetDefaultTokenId(&first)) ? Take(first) : std::wstring{};
				for (ComPtr<ISpObjectToken> token; tokens->Next(1, token.ReleaseAndGetAddressOf(), nullptr) == S_OK;) {
					wchar_t *id = nullptr, *name = nullptr;
					if (FAILED(token->GetId(&id))) continue;
					const auto key = Take(id);
					token->GetStringValue(nullptr, &name);
					out.push_back({ Narrow(key), Narrow(Take(name)), LanguageOf(token.Get()), key == usual });
				}
			}
			return out;
		}

		bool Begin(ISpVoice* a_voice, const Order& a_order)
		{
			ComPtr<ISpObjectToken> token;
			if (!a_order.voice.empty()) {
				if (FAILED(::CoCreateInstance(__uuidof(SpObjectToken), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&token))) ||
					FAILED(token->SetId(nullptr, a_order.voice.c_str(), FALSE))) {
					return false;
				}
			}
			a_voice->SetOutput(nullptr, TRUE);  // the player may have put on headphones since
			if (FAILED(a_voice->SetVoice(token.Get()))) return false;
			a_voice->SetVolume(static_cast<USHORT>(std::clamp(a_order.volume, 0, 100)));
			a_voice->SetRate(std::clamp(a_order.rate, -10, 10));
			return SUCCEEDED(a_voice->Speak(a_order.text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML | SPF_PURGEBEFORESPEAK, nullptr));
		}

		void Live()
		{
			auto&            state = State();
			const bool       com = SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED));
			ComPtr<ISpVoice> voice;
			if (com) ::CoCreateInstance(__uuidof(SpVoice), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voice));
			auto voices = voice ? Look() : std::vector<Voice>{};
			logger::info("[Speech] {} voices of Windows", voices.size());

			std::unique_lock lk(state.lock);
			state.voices = std::move(voices);
			state.looked = true;
			state.found.notify_all();
			std::uint64_t speaking = 0;
			for (;;) {
				const auto called = [&] { return state.order.has_value(); };
				if (speaking) state.wake.wait_for(lk, 40ms, called);
				else state.wake.wait(lk, called);

				if (auto order = std::exchange(state.order, std::nullopt)) {
					lk.unlock();
					bool good = false;
					if (voice && order->line) good = Begin(voice.Get(), *order);
					else if (voice) voice->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr);
					lk.lock();
					speaking = good ? order->line : 0;
					if (good) {
						state.over = std::max(state.over, order->line - 1);
					} else if (order->line) {
						state.failed = state.over = order->line;
						logger::warn("[Speech] a line could not be said");
					}
				} else if (speaking) {
					lk.unlock();
					const bool over = voice->WaitUntilDone(0) != S_FALSE;
					lk.lock();
					if (over) state.over = std::max(state.over, std::exchange(speaking, 0));
				}
			}
		}

		void Start(Shared& a_state)  // under its lock
		{
			if (!std::exchange(a_state.started, true)) std::thread(Live).detach();
		}
	}

	std::vector<Voice> Voices(bool a_wait)
	{
		auto&            state = State();
		std::unique_lock lk(state.lock);
		Start(state);
		if (a_wait) state.found.wait_for(lk, 3s, [&] { return state.looked; });
		return state.voices;
	}

	std::uint64_t Speak(std::string a_text, std::string a_voice, int a_volume, int a_rate)
	{
		if (a_text.empty()) return 0;
		auto&            state = State();
		std::scoped_lock lk(state.lock);
		Start(state);
		state.order = Order{ ++state.newest, Wide(a_text), Wide(a_voice), a_volume, a_rate };
		state.wake.notify_one();
		return state.newest;
	}

	Stage StageOf(std::uint64_t a_line)
	{
		auto&            state = State();
		std::scoped_lock lk(state.lock);
		if (a_line && a_line == state.failed) return Stage::kFailed;
		return a_line < state.newest || a_line <= state.over ? Stage::kOver : Stage::kSpeaking;
	}

	void Silence()
	{
		auto&            state = State();
		std::scoped_lock lk(state.lock);
		if (!state.started || state.over >= state.newest) return;
		state.over = state.newest;
		state.order = Order{};
		state.wake.notify_one();
	}
}
