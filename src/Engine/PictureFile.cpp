#include "Engine/PictureFile.h"

#include "Engine/EventBridge.h"

#include <wincodec.h>
#include <wrl/client.h>

namespace SPF::Engine::PictureFile
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		std::string Encode(const Picture& a_picture, const std::filesystem::path& a_file, std::uint32_t a_width, std::uint32_t a_height)
		{
			ComPtr<IWICImagingFactory>    factory;
			ComPtr<IWICBitmap>            bitmap;
			ComPtr<IWICBitmapScaler>      scaler;
			ComPtr<IWICStream>            stream;
			ComPtr<IWICBitmapEncoder>     encoder;
			ComPtr<IWICBitmapFrameEncode> frame;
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
	}

	namespace
	{
		Picture Read(const std::filesystem::path& a_file)
		{
			ComPtr<IWICImagingFactory>    factory;
			ComPtr<IWICBitmapDecoder>     decoder;
			ComPtr<IWICBitmapFrameDecode> frame;
			ComPtr<IWICFormatConverter>   plain;
			UINT                          w = 0, h = 0;
			if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
				FAILED(factory->CreateDecoderFromFilename(a_file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
				FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&plain)) ||
				FAILED(plain->Initialize(frame.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) ||
				FAILED(plain->GetSize(&w, &h))) {
				return {};
			}
			Picture out(w, h);
			return SUCCEEDED(plain->CopyPixels(nullptr, w * 3, static_cast<UINT>(out.bgr.size()), out.bgr.data())) ? std::move(out) : Picture{};
		}
	}

	Saved Join(const std::vector<std::string>& a_names, const std::string& a_name, std::uint32_t a_maxWidth)
	{
		const auto logs = SKSE::log::log_directory();
		if (!logs || !IsGoodName(a_name) || !std::ranges::all_of(a_names, IsGoodName)) return { .error = "a bad name" };
		const auto               init = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		std::vector<Picture>     frames;
		std::vector<std::string> numbers;
		for (const auto& name : a_names) {
			auto picture = Read(*logs / "SPF_Screenshots" / (name + ".jpg"));
			if (!picture.width) continue;
			frames.push_back(std::move(picture));
			numbers.push_back(std::to_string(numbers.size() + 1));
		}
		auto out = Save(Sheet(frames, numbers), a_name, a_maxWidth);
		if (SUCCEEDED(init)) ::CoUninitialize();
		return out;
	}

	Pixels KindOf(DXGI_FORMAT a_format)
	{
		switch (a_format) {
		case DXGI_FORMAT_R8G8B8A8_UNORM:
		case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
			return Pixels::kRgba;
		case DXGI_FORMAT_B8G8R8A8_UNORM:
		case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
		case DXGI_FORMAT_B8G8R8X8_UNORM:
			return Pixels::kBgra;
		case DXGI_FORMAT_R10G10B10A2_UNORM:
			return Pixels::kTen;
		default:
			return Pixels::kUnknown;
		}
	}

	bool IsGoodName(std::string_view a_name)
	{
		return !a_name.empty() && a_name.size() <= 64 && std::ranges::all_of(a_name, [](char c) {
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		});
	}

	Saved Save(const Picture& a_picture, const std::string& a_name, std::uint32_t a_maxWidth)
	{
		Saved      out;
		const auto init = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		try {
			const auto logs = SKSE::log::log_directory();
			if (!logs) {
				out.error = "no log folder";
			} else if (!a_picture.width || !a_picture.height) {
				out.error = "an empty picture";
			} else {
				out.width = a_maxWidth ? std::min(a_maxWidth, a_picture.width) : a_picture.width;
				out.height = std::max(1u, static_cast<std::uint32_t>(static_cast<std::uint64_t>(a_picture.height) * out.width / a_picture.width));
				const auto folder = *logs / "SPF_Screenshots";
				std::filesystem::create_directories(folder);
				const auto file = folder / (a_name + ".jpg");
				const auto part = folder / (a_name + ".part");
				out.error = Encode(a_picture, part, out.width, out.height);
				if (out.error.empty()) {
					std::filesystem::rename(part, file);  // a reader never sees half a picture
					const auto text = file.u8string();
					out.path.assign(text.begin(), text.end());
				} else {
					std::error_code ec;
					std::filesystem::remove(part, ec);
				}
			}
		} catch (const std::exception& e) {
			out.error = "cannot write the file";
			logger::warn("[Observe] {}", e.what());
		}
		if (SUCCEEDED(init)) ::CoUninitialize();
		return out;
	}

	void Report(const std::string& a_name, const Saved& a_saved, nlohmann::json a_more)
	{
		if (!a_saved.error.empty()) logger::warn("[Observe] Picture '{}' failed: {}", a_name, a_saved.error);
		a_more.update({ { "name", a_name }, { "ok", a_saved.error.empty() }, { "path", a_saved.path },
			{ "width", a_saved.width }, { "height", a_saved.height }, { "error", a_saved.error } });
		EventBridge::GetSingleton()->EmitSyntheticEvent("screenshot_saved", "native", std::move(a_more));
	}
}
