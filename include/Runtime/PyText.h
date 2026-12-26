#pragma once

#include <pybind11/pybind11.h>

#include <string>

namespace SPF::Runtime
{
	/// Text of the game for Python. Old translations of mods keep names in the code page of their
	/// language, not in UTF-8: those are read in the code page of this Windows. Never throws for bad
	/// letters, which would otherwise make whole functions fail for one name.
	inline PyObject* TextToPython(const char* a_text, std::size_t a_size) noexcept
	{
		const auto size = static_cast<Py_ssize_t>(a_size);
		if (auto* text = PyUnicode_DecodeUTF8(a_text, size, nullptr)) return text;
		PyErr_Clear();
		if (auto* text = PyUnicode_DecodeMBCS(a_text, size, nullptr)) return text;
		PyErr_Clear();
		return PyUnicode_DecodeUTF8(a_text, size, "replace");
	}
}

// Every std::string that goes to Python takes this way. Include this header wherever pybind11 is.
namespace pybind11::detail
{
	template <>
	struct type_caster<std::string> : string_caster<std::string>
	{
		static handle cast(const std::string& a_text, return_value_policy, handle)
		{
			auto* text = SPF::Runtime::TextToPython(a_text.data(), a_text.size());
			if (!text) throw error_already_set();
			return text;
		}
	};
}
