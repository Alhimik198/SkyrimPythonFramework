#include "Engine/Film.h"

#include "Engine/PictureFile.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace SPF::Engine::Film
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		constexpr double        kSpan = 6.0;       // seconds kept behind
		constexpr double        kRate = 10.0;      // frames a second
		constexpr double        kMaxRate = 30.0;
		constexpr std::size_t   kMaxFrames = 100;  // about 55 MB at 480 x 300
		constexpr std::uint32_t kLeastWidth = 400;

		double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

		struct Pending : Shot
		{
			double from{ 0.0 };
			double to{ 0.0 };
		};

		std::mutex           g_lock;
		std::vector<Pending> g_shots;
		double               g_until{ 0.0 };
		std::atomic<bool>    g_wanted{ false };

		struct Frame
		{
			double                    time{ 0.0 };
			std::uint32_t             width{ 0 }, height{ 0 };
			float                     zoom{ 1.0f };
			Pixels                    kind{ Pixels::kUnknown };
			std::vector<std::uint8_t> data;  // four bytes a dot, no gaps
		};
		using FramePtr = std::shared_ptr<const Frame>;

		struct Copy
		{
			ComPtr<ID3D11Texture2D> texture;
			double                  time{ 0.0 };
			bool                    busy{ false };
		};

		// Render thread only.
		struct Camera
		{
			ComPtr<ID3D11Texture2D>          mini;  // the frame and its halves
			ComPtr<ID3D11ShaderResourceView> view;
			std::array<Copy, 4>              copies;  // on their way from the video card
			D3D11_TEXTURE2D_DESC             source{};
			D3D11_BOX                        box{};
			std::uint32_t                    halves{ 0 };
			float                            zoom{ 0.0f };
			double                           next{ 0.0 };
			std::deque<FramePtr>             frames;
			std::string                      error;
		} g_camera;

		bool Build(ID3D11Device* a_device, const D3D11_TEXTURE2D_DESC& a_source, float a_zoom)
		{
			auto& cam = g_camera;
			if (cam.source.Width == a_source.Width && cam.source.Height == a_source.Height && cam.source.Format == a_source.Format && cam.zoom == a_zoom) {
				return cam.error.empty();
			}
			auto frames = std::move(cam.frames);
			cam = {};
			cam.frames = std::move(frames);
			cam.source = a_source;
			cam.zoom = a_zoom;
			const auto kind = PictureFile::KindOf(a_source.Format);
			if (kind == Pixels::kUnknown || a_source.SampleDesc.Count != 1) {
				cam.error = "unknown picture format";
				return false;
			}
			const auto width = std::max(64u, static_cast<std::uint32_t>(a_source.Width / a_zoom));
			const auto height = std::max(36u, static_cast<std::uint32_t>(a_source.Height / a_zoom));
			const auto left = (a_source.Width - std::min(width, a_source.Width)) / 2, top = (a_source.Height - std::min(height, a_source.Height)) / 2;
			cam.box = { left, top, 0, std::min(left + width, a_source.Width), std::min(top + height, a_source.Height), 1 };
			cam.halves = HalvesFor(cam.box.right - cam.box.left, kLeastWidth);

			D3D11_TEXTURE2D_DESC desc{};
			desc.Width = cam.box.right - cam.box.left;
			desc.Height = cam.box.bottom - cam.box.top;
			desc.MipLevels = cam.halves + 1;
			desc.ArraySize = 1;
			desc.Format = a_source.Format;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D11_USAGE_DEFAULT;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
			desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
			auto mini = desc;
			mini.Width = std::max(1u, desc.Width >> cam.halves);
			mini.Height = std::max(1u, desc.Height >> cam.halves);
			mini.MipLevels = 1;
			mini.Usage = D3D11_USAGE_STAGING;
			mini.BindFlags = mini.MiscFlags = 0;
			mini.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			HRESULT hr = a_device->CreateTexture2D(&desc, nullptr, &cam.mini);
			if (SUCCEEDED(hr)) hr = a_device->CreateShaderResourceView(cam.mini.Get(), nullptr, &cam.view);
			for (auto& copy : cam.copies) {
				if (SUCCEEDED(hr)) hr = a_device->CreateTexture2D(&mini, nullptr, &copy.texture);
			}
			if (FAILED(hr)) cam.error = fmt::format("the frame cannot be copied: 0x{:08X}", static_cast<std::uint32_t>(hr));
			return SUCCEEDED(hr);
		}

		void Collect(ID3D11DeviceContext* a_context, double a_span)
		{
			auto& cam = g_camera;
			while (true) {  // oldest first, or the times would not go up
				Copy* oldest = nullptr;
				for (auto& copy : cam.copies) {
					if (copy.busy && (!oldest || copy.time < oldest->time)) oldest = &copy;
				}
				if (!oldest) break;
				D3D11_MAPPED_SUBRESOURCE map{};
				const auto hr = a_context->Map(oldest->texture.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
				if (hr == DXGI_ERROR_WAS_STILL_DRAWING) break;
				oldest->busy = false;
				if (FAILED(hr)) continue;
				D3D11_TEXTURE2D_DESC desc{};
				oldest->texture->GetDesc(&desc);
				auto frame = std::make_shared<Frame>();
				frame->time = oldest->time;
				frame->width = desc.Width;
				frame->height = desc.Height;
				frame->zoom = cam.zoom;
				frame->kind = PictureFile::KindOf(desc.Format);
				const auto row = static_cast<std::size_t>(desc.Width) * 4;
				frame->data.resize(row * desc.Height);
				for (std::uint32_t y = 0; y < desc.Height; ++y) {
					std::memcpy(frame->data.data() + y * row, static_cast<const std::uint8_t*>(map.pData) + static_cast<std::size_t>(y) * map.RowPitch, row);
				}
				a_context->Unmap(oldest->texture.Get(), 0);
				cam.frames.push_back(std::move(frame));
			}
			const auto old = Now() - a_span;
			while (!cam.frames.empty() && (cam.frames.size() > kMaxFrames || cam.frames.front()->time < old)) cam.frames.pop_front();
		}

		void Take(ID3D11DeviceContext* a_context, ID3D11Texture2D* a_back, double a_now)
		{
			auto&      cam = g_camera;
			const auto free = std::ranges::find(cam.copies, false, &Copy::busy);
			if (free == cam.copies.end()) return;  // the video card is behind: this frame is left out
			a_context->CopySubresourceRegion(cam.mini.Get(), 0, 0, 0, 0, a_back, 0, &cam.box);
			if (cam.halves) a_context->GenerateMips(cam.view.Get());
			a_context->CopySubresourceRegion(free->texture.Get(), 0, 0, 0, 0, cam.mini.Get(), cam.halves, nullptr);
			free->time = a_now;
			free->busy = true;
		}

		/// In its own thread.
		void Develop(const Pending& a_shot, const std::vector<FramePtr>& a_frames)
		{
			PictureFile::Saved  saved;
			std::vector<double> shown;
			try {
				std::vector<FramePtr> fit;
				std::vector<double>   times;
				for (const auto& frame : a_frames) {
					if (a_frames.back()->width != frame->width || a_frames.back()->height != frame->height || frame->zoom != a_shot.zoom) continue;
					fit.push_back(frame);
					times.push_back(frame->time);
				}
				std::vector<Picture>     pictures;
				std::vector<std::string> texts;
				for (const auto i : PickFrames(times, a_shot.from, a_shot.to, a_shot.frames)) {
					const auto& frame = *fit[i];
					pictures.push_back(ToBgr(frame.data.data(), static_cast<std::size_t>(frame.width) * 4, frame.width, frame.height, frame.kind));
					shown.push_back(frame.time - (a_shot.ahead ? a_shot.from : a_shot.to));
					texts.push_back(fmt::format("{:.1f}", shown.back() + 0.0));
					if (texts.back() == "-0.0") texts.back() = "0.0";
				}
				if (pictures.empty()) {
					saved.error = "nothing was recorded";
				} else {
					saved = PictureFile::Save(Sheet(pictures, texts), a_shot.name, a_shot.maxWidth);
				}
			} catch (const std::exception& e) {
				saved.error = e.what();
			}
			PictureFile::Report(a_shot.name, saved, { { "times", shown } });
		}
	}

	void Keep(double a_seconds)
	{
		std::scoped_lock lk(g_lock);
		g_until = a_seconds > 0.0 ? Now() + std::min(a_seconds, 600.0) : 0.0;
		if (a_seconds > 0.0) g_wanted.store(true, std::memory_order_release);
	}

	bool Request(Shot a_shot)
	{
		if (!PictureFile::IsGoodName(a_shot.name) || REL::Module::IsVR() || !std::isfinite(a_shot.seconds) || !std::isfinite(a_shot.zoom)) return false;
		Pending pending{ std::move(a_shot) };
		pending.seconds = std::clamp(pending.seconds, 0.2, pending.ahead ? 30.0 : kSpan);
		pending.frames = std::clamp(pending.frames, 1u, 12u);
		pending.zoom = pending.ahead ? std::clamp(pending.zoom, 1.0f, 6.0f) : 1.0f;
		const auto now = Now();
		pending.from = pending.ahead ? now : now - pending.seconds;
		pending.to = pending.from + pending.seconds;
		std::scoped_lock lk(g_lock);
		if (g_shots.size() >= 4) return false;
		g_shots.push_back(std::move(pending));
		g_wanted.store(true, std::memory_order_release);
		return true;
	}

	bool Wanted() noexcept { return g_wanted.load(std::memory_order_acquire); }

	void OnFrameReady(ID3D11Device* a_device, ID3D11DeviceContext* a_context, IDXGISwapChain* a_chain)
	{
		const auto           now = Now();
		double               span = kSpan, rate = kRate;
		float                zoom = 1.0f;
		std::vector<Pending> ready;
		bool                 record;
		{
			std::scoped_lock lk(g_lock);
			record = now < g_until;
			for (const auto& shot : g_shots) {
				if (!shot.ahead) continue;
				record = true;
				zoom = shot.zoom;
				span = std::max(span, shot.seconds + 1.0);
				// Twice as many as will be shown; a long one must fit into the memory.
				rate = std::min(std::clamp(2.0 * shot.frames / shot.seconds, kRate, kMaxRate), (kMaxFrames - 5) / span);
			}
			// The last frame of a shot is still on its way from the video card when its time is over.
			std::erase_if(g_shots, [&](const Pending& a_shot) {
				if (now < a_shot.to + 0.1) return false;
				ready.push_back(a_shot);
				return true;
			});
			if (!record && ready.empty() && g_shots.empty()) g_wanted.store(false, std::memory_order_release);
		}
		if (g_camera.mini) Collect(a_context, span);
		if (!ready.empty()) {
			const std::vector<FramePtr> frames(g_camera.frames.begin(), g_camera.frames.end());
			for (auto& shot : ready) {
				if (frames.empty()) {
					PictureFile::Report(shot.name, { .error = g_camera.error.empty() ? "nothing was recorded" : g_camera.error });
				} else {
					std::thread([shot = std::move(shot), frames] { Develop(shot, frames); }).detach();
				}
			}
		}
		if (!record) {
			if (!Wanted()) g_camera = {};
			return;
		}
		if (now < g_camera.next) return;
		ComPtr<ID3D11Texture2D> back;
		if (!a_device || !a_chain || FAILED(a_chain->GetBuffer(0, IID_PPV_ARGS(&back)))) return;
		D3D11_TEXTURE2D_DESC desc{};
		back->GetDesc(&desc);
		if (!Build(a_device, desc, zoom)) return;
		Take(a_context, back.Get(), now);
		g_camera.next = std::max(g_camera.next + 1.0 / rate, now);
	}

	void Drop() noexcept
	{
		g_camera = {};
		std::scoped_lock lk(g_lock);
		g_until = 0.0;
		g_shots.clear();
		g_wanted.store(false, std::memory_order_release);
	}
}
