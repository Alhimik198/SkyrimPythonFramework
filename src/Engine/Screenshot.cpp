#include "Engine/Observe.h"

#include "Engine/EventBridge.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace SPF::Engine::Observe
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		struct Request
		{
			std::string   name;
			std::uint32_t      maxWidth{ 0 };
			std::vector<Label> labels;
		};

		std::mutex           g_lock;
		std::vector<Request> g_requests;
		std::atomic<bool>    g_active{ false };

		// Render thread only: a copy of the frame on its way from the video card.
		struct Copy
		{
			ComPtr<ID3D11Texture2D> texture;
			D3D11_TEXTURE2D_DESC    desc{};
			std::vector<Request>    requests;
			int                     frames{ 0 };
		} g_copy;

		struct Picture
		{
			std::uint32_t             width{ 0 };
			std::uint32_t             height{ 0 };
			std::vector<std::uint8_t> bgr;
		};

		void Report(const Request& a_request, const std::string& a_path, std::uint32_t a_width, std::uint32_t a_height, const std::string& a_error)
		{
			if (!a_error.empty()) logger::warn("[Observe] Screenshot '{}' failed: {}", a_request.name, a_error);
			EventBridge::GetSingleton()->EmitSyntheticEvent("screenshot_saved", "native",
				nlohmann::json{ { "name", a_request.name }, { "ok", a_error.empty() }, { "path", a_path },
					{ "width", a_width }, { "height", a_height }, { "error", a_error } });
		}

		bool ToBgr(const D3D11_MAPPED_SUBRESOURCE& a_map, const D3D11_TEXTURE2D_DESC& a_desc, Picture& a_out)
		{
			const auto format = a_desc.Format;
			const bool rgba = format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
			const bool bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8X8_UNORM;
			const bool ten = format == DXGI_FORMAT_R10G10B10A2_UNORM;
			if (!rgba && !bgra && !ten) return false;
			a_out.width = a_desc.Width;
			a_out.height = a_desc.Height;
			a_out.bgr.resize(static_cast<std::size_t>(a_desc.Width) * a_desc.Height * 3);
			auto* to = a_out.bgr.data();
			for (std::uint32_t y = 0; y < a_desc.Height; ++y) {
				const auto* from = static_cast<const std::uint8_t*>(a_map.pData) + static_cast<std::size_t>(y) * a_map.RowPitch;
				for (std::uint32_t x = 0; x < a_desc.Width; ++x, from += 4, to += 3) {
					if (ten) {
						std::uint32_t pixel;
						std::memcpy(&pixel, from, 4);
						to[0] = static_cast<std::uint8_t>(pixel >> 22);
						to[1] = static_cast<std::uint8_t>(pixel >> 12);
						to[2] = static_cast<std::uint8_t>(pixel >> 2);
					} else {
						to[0] = from[rgba ? 2 : 0];
						to[1] = from[1];
						to[2] = from[rgba ? 0 : 2];
					}
				}
			}
			return true;
		}

		constexpr std::uint16_t kDigits[10] = {  // three by five, the top left dot is the highest bit
			0b111101101101111, 0b010110010010111, 0b111001111100111, 0b111001111001111, 0b101101111001001,
			0b111100111001111, 0b111100111101111, 0b111001010010010, 0b111101111101111, 0b111101111001111
		};

		void Fill(Picture& a_to, int a_x, int a_y, int a_w, int a_h, std::uint32_t a_color)
		{
			for (int y = std::max(a_y, 0); y < std::min(a_y + a_h, static_cast<int>(a_to.height)); ++y) {
				for (int x = std::max(a_x, 0); x < std::min(a_x + a_w, static_cast<int>(a_to.width)); ++x) {
					auto* at = &a_to.bgr[(static_cast<std::size_t>(y) * a_to.width + x) * 3];
					at[0] = static_cast<std::uint8_t>(a_color);
					at[1] = static_cast<std::uint8_t>(a_color >> 8);
					at[2] = static_cast<std::uint8_t>(a_color >> 16);
				}
			}
		}

		void Mark(Picture& a_to, const Request& a_request)
		{
			// Drawn before the picture is made smaller, so the dots are as much bigger.
			const auto wide = a_request.maxWidth ? std::min(a_request.maxWidth, a_to.width) : a_to.width;
			const int  dot = std::max(1, static_cast<int>(std::lround(2.4 * a_to.width / wide * std::max(wide, 900u) / 1280.0)));
			for (const auto& label : a_request.labels) {
				const int n = static_cast<int>(label.digits.size());
				const int w = (n * 4 + 3) * dot, h = 9 * dot;
				const int x = static_cast<int>(label.x * a_to.width) - w / 2, y = static_cast<int>(label.y * a_to.height) - h / 2;
				Fill(a_to, x, y, w, h, label.color);
				Fill(a_to, x + dot / 2 + 1, y + dot / 2 + 1, w - dot - 2, h - dot - 2, 0);
				for (int i = 0; i < n; ++i) {
					const auto digit = label.digits[i] - '0';
					if (digit < 0 || digit > 9) continue;
					for (int bit = 0; bit < 15; ++bit) {
						if (kDigits[digit] >> (14 - bit) & 1) Fill(a_to, x + (2 + i * 4 + bit % 3) * dot, y + (2 + bit / 3) * dot, dot, dot, label.color);
					}
				}
			}
		}

		std::string Encode(const Picture& a_picture, const std::filesystem::path& a_file, std::uint32_t a_maxWidth, std::uint32_t& a_width, std::uint32_t& a_height)
		{
			ComPtr<IWICImagingFactory>    factory;
			ComPtr<IWICBitmap>            bitmap;
			ComPtr<IWICBitmapScaler>      scaler;
			ComPtr<IWICStream>            stream;
			ComPtr<IWICBitmapEncoder>     encoder;
			ComPtr<IWICBitmapFrameEncode> frame;
			a_width = a_maxWidth ? std::min(a_maxWidth, a_picture.width) : a_picture.width;
			a_height = std::max(1u, static_cast<std::uint32_t>(static_cast<std::uint64_t>(a_picture.height) * a_width / a_picture.width));
			auto    format = GUID_WICPixelFormat24bppBGR;
			HRESULT hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
			const auto step = [&hr](auto&& a_fn) { if (SUCCEEDED(hr)) hr = a_fn(); };
			step([&] { return factory->CreateBitmapFromMemory(a_picture.width, a_picture.height, format, a_picture.width * 3,
						   static_cast<UINT>(a_picture.bgr.size()), const_cast<BYTE*>(a_picture.bgr.data()), &bitmap); });
			step([&] { return factory->CreateBitmapScaler(&scaler); });
			step([&] { return scaler->Initialize(bitmap.Get(), a_width, a_height, WICBitmapInterpolationModeFant); });
			step([&] { return factory->CreateStream(&stream); });
			step([&] { return stream->InitializeFromFilename(a_file.c_str(), GENERIC_WRITE); });
			step([&] { return factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder); });
			step([&] { return encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache); });
			step([&] { return encoder->CreateNewFrame(&frame, nullptr); });
			step([&] { return frame->Initialize(nullptr); });
			step([&] { return frame->SetSize(a_width, a_height); });
			step([&] { return frame->SetPixelFormat(&format); });
			step([&] { return frame->WriteSource(scaler.Get(), nullptr); });
			step([&] { return frame->Commit(); });
			step([&] { return encoder->Commit(); });
			return SUCCEEDED(hr) ? std::string{} : fmt::format("encoder error 0x{:08X}", static_cast<std::uint32_t>(hr));
		}

		void Save(const Picture& a_picture, const std::vector<Request>& a_requests)
		{
			const auto init = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			for (const auto& request : a_requests) {
				std::string   error;
				std::string   path;
				std::uint32_t width = 0, height = 0;
				try {
					const auto logs = SKSE::log::log_directory();
					if (!logs) {
						error = "no log folder";
					} else {
						const auto folder = *logs / "SPF_Screenshots";
						std::filesystem::create_directories(folder);
						const auto file = folder / (request.name + ".jpg");
						const auto part = folder / (request.name + ".part");
						if (request.labels.empty()) {
							error = Encode(a_picture, part, request.maxWidth, width, height);
						} else {
							auto marked = a_picture;
							Mark(marked, request);
							error = Encode(marked, part, request.maxWidth, width, height);
						}
						if (error.empty()) {
							std::filesystem::rename(part, file);  // a reader never sees half a picture
							const auto text = file.u8string();
							path.assign(text.begin(), text.end());
						} else {
							std::error_code ec;
							std::filesystem::remove(part, ec);
						}
					}
				} catch (const std::exception& e) {
					error = "cannot write the file";
					logger::warn("[Observe] {}", e.what());
				}
				Report(request, path, width, height, error);
			}
			if (SUCCEEDED(init)) ::CoUninitialize();
		}

		void Fail(std::vector<Request> a_requests, const char* a_why)
		{
			for (const auto& request : a_requests) Report(request, {}, 0, 0, a_why);
		}

		void Start(ID3D11Device* a_device, ID3D11DeviceContext* a_context, IDXGISwapChain* a_chain)
		{
			{
				std::scoped_lock lk(g_lock);
				g_copy.requests = std::exchange(g_requests, {});
			}
			if (g_copy.requests.empty()) return;
			ComPtr<ID3D11Texture2D> back;
			if (!a_device || !a_context || !a_chain || FAILED(a_chain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
				return Fail(std::exchange(g_copy.requests, {}), "no picture to copy");
			}
			back->GetDesc(&g_copy.desc);
			auto desc = g_copy.desc;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.Usage = D3D11_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.MiscFlags = 0;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (desc.SampleDesc.Count != 1 || FAILED(a_device->CreateTexture2D(&desc, nullptr, &g_copy.texture))) {
				g_copy.texture.Reset();
				return Fail(std::exchange(g_copy.requests, {}), "the frame cannot be copied");
			}
			a_context->CopySubresourceRegion(g_copy.texture.Get(), 0, 0, 0, 0, back.Get(), 0, nullptr);
			g_copy.frames = 0;
		}

		void Finish(ID3D11DeviceContext* a_context)
		{
			// The copy needs a few frames; waiting for it at once would make the game stutter.
			D3D11_MAPPED_SUBRESOURCE map{};
			const auto               hr = a_context->Map(g_copy.texture.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
			if (hr == DXGI_ERROR_WAS_STILL_DRAWING && ++g_copy.frames < 300) return;
			auto requests = std::exchange(g_copy.requests, {});
			if (FAILED(hr)) {
				g_copy.texture.Reset();
				return Fail(std::move(requests), "the frame cannot be read");
			}
			Picture    picture;
			const bool known = ToBgr(map, g_copy.desc, picture);
			a_context->Unmap(g_copy.texture.Get(), 0);
			g_copy.texture.Reset();
			if (!known) return Fail(std::move(requests), "unknown picture format");
			std::thread([picture = std::move(picture), requests = std::move(requests)] { Save(picture, requests); }).detach();
		}
	}

	bool RequestScreenshot(std::string a_name, std::uint32_t a_maxWidth, std::vector<Label> a_labels)
	{
		const bool good = !a_name.empty() && a_name.size() <= 64 && std::ranges::all_of(a_name, [](char c) {
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		});
		if (!good || REL::Module::IsVR()) return false;
		std::scoped_lock lk(g_lock);
		if (g_requests.size() >= 8) return false;
		g_requests.push_back({ std::move(a_name), a_maxWidth, std::move(a_labels) });
		g_active.store(true, std::memory_order_release);
		return true;
	}

	void OnFrameReady() noexcept
	{
		if (!g_active.load(std::memory_order_acquire)) return;
		try {
			auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
			if (!data) return;
			auto* context = reinterpret_cast<ID3D11DeviceContext*>(data->context);
			if (!context) {
				Fail(std::exchange(g_copy.requests, {}), "no picture to copy");
				g_copy.texture.Reset();
			} else if (g_copy.texture) {
				Finish(context);
			} else {
				Start(reinterpret_cast<ID3D11Device*>(data->forwarder), context, reinterpret_cast<IDXGISwapChain*>(data->renderWindows[0].swapChain));
			}
			std::scoped_lock lk(g_lock);
			if (!g_copy.texture && g_requests.empty()) g_active.store(false, std::memory_order_release);
		} catch (const std::exception& e) {
			g_copy = {};
			g_active.store(false, std::memory_order_release);
			logger::error("[Observe] Screenshot: {}", e.what());
		} catch (...) {  // nothing may leave a hook of the game
			g_copy = {};
			g_active.store(false, std::memory_order_release);
		}
	}
}
