#pragma once

#include "Engine/Picture.h"

#include <dxgiformat.h>

namespace SPF::Engine::PictureFile
{
	Pixels KindOf(DXGI_FORMAT a_format);

	/// Letters, digits, "_" and "-": the name becomes a file name.
	bool IsGoodName(std::string_view a_name);

	struct Saved
	{
		std::string   path;   // UTF-8, empty when it failed
		std::string   error;
		std::uint32_t width{ 0 };
		std::uint32_t height{ 0 };
	};
	/// Writes SPF_Screenshots/<name>.jpg beside the SKSE logs, at most a_maxWidth wide (0: as it is).
	/// Takes tens of milliseconds: not in a thread of the game.
	Saved Save(const Picture& a_picture, const std::string& a_name, std::uint32_t a_maxWidth);

	/// Several saved pictures of one size side by side with numbers from 1, saved under a new name.
	/// Not in a thread of the game either.
	Saved Join(const std::vector<std::string>& a_names, const std::string& a_name, std::uint32_t a_maxWidth);

	/// The event `screenshot_saved` for whoever waits for the picture.
	void Report(const std::string& a_name, const Saved& a_saved, nlohmann::json a_more = nlohmann::json::object());
}
