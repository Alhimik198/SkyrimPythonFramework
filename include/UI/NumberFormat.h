#pragma once

#include <string>
#include <string_view>

namespace SPF::UI
{
	/// The format of a slider comes from a script and goes to printf: exactly one number may be in it,
	/// or the game would read memory that is not there. Anything else becomes a_default.
	inline std::string SafeNumberFormat(std::string_view a_format, const char* a_default = "%.2f")
	{
		int numbers = 0;
		for (std::size_t i = 0; i < a_format.size(); ++i) {
			if (a_format[i] == '\0') return a_default;
			if (a_format[i] != '%') continue;
			if (i + 1 < a_format.size() && a_format[i + 1] == '%') {
				++i;
				continue;
			}
			const auto digits = [&] {
				const auto from = i;
				while (i + 1 < a_format.size() && a_format[i + 1] >= '0' && a_format[i + 1] <= '9') ++i;
				return i - from <= 2;
			};
			while (i + 1 < a_format.size() && std::string_view("-+ #0").find(a_format[i + 1]) != std::string_view::npos) ++i;
			if (!digits()) return a_default;
			if (i + 1 < a_format.size() && a_format[i + 1] == '.') {
				++i;
				if (!digits()) return a_default;
			}
			if (++i >= a_format.size() || std::string_view("fFeEgG").find(a_format[i]) == std::string_view::npos || ++numbers > 1) return a_default;
		}
		return numbers == 1 ? std::string(a_format) : a_default;
	}
}
