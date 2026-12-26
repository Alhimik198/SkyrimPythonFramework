#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

// Pictures in memory: numbers in boxes, several frames on one sheet. No game and no Windows here.
namespace SPF::Engine
{
	struct Picture
	{
		std::uint32_t             width{ 0 };
		std::uint32_t             height{ 0 };
		std::vector<std::uint8_t> bgr;

		Picture() = default;
		Picture(std::uint32_t a_width, std::uint32_t a_height, std::uint8_t a_grey = 0) :
			width(a_width), height(a_height), bgr(static_cast<std::size_t>(a_width) * a_height * 3, a_grey)
		{}
	};

	enum class Pixels
	{
		kUnknown,
		kRgba,
		kBgra,
		kTen  // ten bits a colour
	};

	inline Picture ToBgr(const std::uint8_t* a_data, std::size_t a_pitch, std::uint32_t a_width, std::uint32_t a_height, Pixels a_kind)
	{
		Picture    out(a_width, a_height);
		const bool rgba = a_kind == Pixels::kRgba;
		auto*      to = out.bgr.data();
		for (std::uint32_t y = 0; y < a_height; ++y) {
			const auto* from = a_data + y * a_pitch;
			for (std::uint32_t x = 0; x < a_width; ++x, from += 4, to += 3) {
				if (a_kind == Pixels::kTen) {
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
		return out;
	}

	inline void Fill(Picture& a_to, int a_x, int a_y, int a_w, int a_h, std::uint32_t a_color)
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

	/// Three by five dots, the top left one is the highest bit. Digits, a point and a minus.
	inline std::uint16_t Glyph(char a_sign)
	{
		constexpr std::uint16_t digits[10] = {
			0b111101101101111, 0b010110010010111, 0b111001111100111, 0b111001111001111, 0b101101111001001,
			0b111100111001111, 0b111100111101111, 0b111001010010010, 0b111101111101111, 0b111101111001111
		};
		if (a_sign >= '0' && a_sign <= '9') return digits[a_sign - '0'];
		return a_sign == '-' ? 0b000000111000000 : a_sign == '.' ? 0b000000000000010 : 0;
	}

	struct Box
	{
		int w, h;
	};
	inline Box BoxOf(std::string_view a_text, int a_dot) { return { (static_cast<int>(a_text.size()) * 4 + 3) * a_dot, 9 * a_dot }; }

	/// A number in a small black box with its top left corner at (a_x, a_y).
	inline void DrawNumber(Picture& a_to, int a_x, int a_y, int a_dot, std::string_view a_text, std::uint32_t a_color)
	{
		const auto [w, h] = BoxOf(a_text, a_dot);
		Fill(a_to, a_x, a_y, w, h, a_color);
		Fill(a_to, a_x + a_dot / 2 + 1, a_y + a_dot / 2 + 1, w - a_dot - 2, h - a_dot - 2, 0);
		for (int i = 0; i < static_cast<int>(a_text.size()); ++i) {
			const auto glyph = Glyph(a_text[i]);
			for (int bit = 0; bit < 15; ++bit) {
				if (glyph >> (14 - bit) & 1) Fill(a_to, a_x + (2 + i * 4 + bit % 3) * a_dot, a_y + (2 + bit / 3) * a_dot, a_dot, a_dot, a_color);
			}
		}
	}

	/// Which frames to show: the ones nearest to a_count even steps from a_from to a_to, each once.
	/// a_times go up.
	inline std::vector<std::size_t> PickFrames(const std::vector<double>& a_times, double a_from, double a_to, std::size_t a_count)
	{
		std::vector<std::size_t> out;
		constexpr double         slack = 1e-6;
		const auto first = static_cast<std::size_t>(std::ranges::lower_bound(a_times, a_from - slack) - a_times.begin());
		const auto end = static_cast<std::size_t>(std::ranges::upper_bound(a_times, a_to + slack) - a_times.begin());
		if (first >= end || a_count == 0) return out;
		// What is there may be shorter than what was asked for: spread over what is there.
		const double from = a_times[first], to = a_times[end - 1];
		std::size_t  at = first;
		for (std::size_t i = 0; i < a_count && at < end; ++i) {
			const double want = a_count == 1 ? to : from + (to - from) * static_cast<double>(i) / static_cast<double>(a_count - 1);
			while (at + 1 < end && std::abs(a_times[at + 1] - want) <= std::abs(a_times[at] - want)) ++at;
			if (out.empty() || out.back() != at) out.push_back(at);
		}
		return out;
	}

	inline std::uint32_t ColumnsFor(std::size_t a_count)
	{
		if (a_count <= 3) return static_cast<std::uint32_t>(std::max<std::size_t>(a_count, 1));
		return a_count == 4 ? 2u : a_count <= 6 || a_count == 9 ? 3u : 4u;
	}

	/// How often to halve a frame so that it stays at least a_least wide.
	inline std::uint32_t HalvesFor(std::uint32_t a_width, std::uint32_t a_least)
	{
		std::uint32_t halves = 0;
		while (halves < 6 && (a_width >> (halves + 1)) >= a_least) ++halves;
		return halves;
	}

	/// Frames of one size, left to right and down, each with its text in the corner.
	inline Picture Sheet(const std::vector<Picture>& a_frames, const std::vector<std::string>& a_texts)
	{
		if (a_frames.empty()) return {};
		constexpr std::uint32_t gap = 4;
		const auto w = a_frames[0].width, h = a_frames[0].height;
		const auto columns = ColumnsFor(a_frames.size());
		const auto rows = static_cast<std::uint32_t>((a_frames.size() + columns - 1) / columns);
		Picture    out(columns * (w + gap) - gap, rows * (h + gap) - gap, 40);
		for (std::size_t i = 0; i < a_frames.size(); ++i) {
			const auto& frame = a_frames[i];
			const auto  x = static_cast<std::uint32_t>(i % columns) * (w + gap), y = static_cast<std::uint32_t>(i / columns) * (h + gap);
			if (frame.width != w || frame.height != h) continue;
			for (std::uint32_t row = 0; row < h; ++row) {
				std::memcpy(&out.bgr[(static_cast<std::size_t>(y + row) * out.width + x) * 3], &frame.bgr[static_cast<std::size_t>(row) * w * 3], static_cast<std::size_t>(w) * 3);
			}
			if (i < a_texts.size()) DrawNumber(out, static_cast<int>(x) + 4, static_cast<int>(y) + 4, std::max(2, static_cast<int>(w) / 160), a_texts[i], 0xFFFFFF);
		}
		return out;
	}
}
