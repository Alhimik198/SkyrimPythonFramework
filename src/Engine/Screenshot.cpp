#include "Engine/Observe.h"

#include "Engine/Film.h"
#include "Engine/PictureFile.h"
#include "Engine/WindowShot.h"

#include <d3d11.h>
#include <dxgi.h>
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

		void Mark(Picture& a_to, const Request& a_request)
		{
			// Drawn before the picture is made smaller, so the dots are as much bigger.
			const auto wide = a_request.maxWidth ? std::min(a_request.maxWidth, a_to.width) : a_to.width;
			const int  dot = std::max(1, static_cast<int>(std::lround(2.4 * a_to.width / wide * std::max(wide, 900u) / 1280.0)));
			for (const auto& label : a_request.labels) {
				const auto [w, h] = BoxOf(label.digits, dot);
				DrawNumber(a_to, static_cast<int>(label.x * a_to.width) - w / 2, static_cast<int>(label.y * a_to.height) - h / 2, dot, label.digits, label.color);
			}
		}

		void Save(const Picture& a_picture, const std::vector<Request>& a_requests)
		{
			for (const auto& request : a_requests) {
				if (request.labels.empty()) {
					PictureFile::Report(request.name, PictureFile::Save(a_picture, request.name, request.maxWidth));
				} else {
					auto marked = a_picture;
					Mark(marked, request);
					PictureFile::Report(request.name, PictureFile::Save(marked, request.name, request.maxWidth));
				}
			}
		}

		void Fail(std::vector<Request> a_requests, const char* a_why)
		{
			for (const auto& request : a_requests) PictureFile::Report(request.name, { .error = a_why });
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
			const auto kind = PictureFile::KindOf(g_copy.desc.Format);
			Picture    picture;
			if (kind != Pixels::kUnknown) picture = ToBgr(static_cast<const std::uint8_t*>(map.pData), map.RowPitch, g_copy.desc.Width, g_copy.desc.Height, kind);
			a_context->Unmap(g_copy.texture.Get(), 0);
			g_copy.texture.Reset();
			if (kind == Pixels::kUnknown) return Fail(std::move(requests), "unknown picture format");
			std::thread([picture = std::move(picture), requests = std::move(requests)] { Save(picture, requests); }).detach();
		}
	}

	bool RequestScreenshot(std::string a_name, std::uint32_t a_maxWidth, std::vector<Label> a_labels, bool a_window)
	{
		if (!PictureFile::IsGoodName(a_name) || REL::Module::IsVR()) return false;
		if (a_window) {
			const auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
			if (!data) return false;
			const auto window = reinterpret_cast<HWND__*>(data->renderWindows[0].hWnd);
			std::thread([window, request = Request{ std::move(a_name), a_maxWidth, std::move(a_labels) }] {
				Picture picture;
				if (const auto error = WindowShot::Grab(window, picture); !error.empty()) {
					Fail({ request }, error.c_str());
				} else {
					Save(picture, { request });
				}
			}).detach();
			return true;
		}
		std::scoped_lock lk(g_lock);
		if (g_requests.size() >= 8) return false;
		g_requests.push_back({ std::move(a_name), a_maxWidth, std::move(a_labels) });
		g_active.store(true, std::memory_order_release);
		return true;
	}

	namespace
	{
		void TakePicture(RE::BSGraphics::RendererData* a_data)
		{
			auto* context = reinterpret_cast<ID3D11DeviceContext*>(a_data->context);
			if (!context) {
				Fail(std::exchange(g_copy.requests, {}), "no picture to copy");
				g_copy.texture.Reset();
			} else if (g_copy.texture) {
				Finish(context);
			} else {
				Start(reinterpret_cast<ID3D11Device*>(a_data->forwarder), context, reinterpret_cast<IDXGISwapChain*>(a_data->renderWindows[0].swapChain));
			}
			std::scoped_lock lk(g_lock);
			if (!g_copy.texture && g_requests.empty()) g_active.store(false, std::memory_order_release);
		}
	}

	void OnFrameReady() noexcept
	{
		const bool picture = g_active.load(std::memory_order_acquire), film = Film::Wanted();
		if (!picture && !film) return;
		try {
			auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
			if (!data) return;
			if (picture) TakePicture(data);
			if (film && data->context) {
				Film::OnFrameReady(reinterpret_cast<ID3D11Device*>(data->forwarder), reinterpret_cast<ID3D11DeviceContext*>(data->context),
					reinterpret_cast<IDXGISwapChain*>(data->renderWindows[0].swapChain));
			}
		} catch (const std::exception& e) {
			g_copy = {};
			Film::Drop();
			g_active.store(false, std::memory_order_release);
			logger::error("[Observe] Screenshot: {}", e.what());
		} catch (...) {  // nothing may leave a hook of the game
			g_copy = {};
			Film::Drop();
			g_active.store(false, std::memory_order_release);
		}
	}
}
