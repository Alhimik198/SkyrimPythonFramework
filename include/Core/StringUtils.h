#pragma once

#include <string>
#include <string_view>

namespace SPF::Core
{
	inline std::string TrimAscii(std::string_view a_sv)
	{
		while (!a_sv.empty() &&
			   (a_sv.front() == ' ' || a_sv.front() == '\t' || a_sv.front() == '\r' || a_sv.front() == '\n')) {
			a_sv.remove_prefix(1);
		}
		while (!a_sv.empty() &&
			   (a_sv.back() == ' ' || a_sv.back() == '\t' || a_sv.back() == '\r' || a_sv.back() == '\n')) {
			a_sv.remove_suffix(1);
		}
		return std::string(a_sv);
	}

	inline std::string ToLowerAscii(std::string_view a_sv)
	{
		std::string out(a_sv);
		for (char& ch : out) {
			if (ch >= 'A' && ch <= 'Z') {
				ch = static_cast<char>(ch - 'A' + 'a');
			}
		}
		return out;
	}
}
