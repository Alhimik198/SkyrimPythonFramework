// Text of the game on its way to Python, in a real interpreter.
#ifndef WIN32_LEAN_AND_MEAN
#	define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "Runtime/PyText.h"

#include <iostream>
#include <vector>

namespace py = pybind11;

int main()
{
	const py::scoped_interpreter python;
	const auto                   check = [](bool a_good, const char* a_what) {
		if (a_good) return;
		std::cerr << "[FAIL] " << a_what << "\n";
		std::exit(1);
	};
	py::dict d;
	d["name"] = std::string("\xD0\x9C\xD0\xB5\xD1\x87");  // UTF-8
	check(py::object(d["name"]).equal(py::str("\xD0\x9C\xD0\xB5\xD1\x87")), "UTF-8 goes through as it is");

	const std::string old("\xCC\xE5\xF7");  // the same word in the code page of Russian Windows
	d["old"] = old;
	check(py::len(d["old"]) == 3, "a name in a code page does not throw");
	if (::GetACP() == 1251) check(py::object(d["old"]).equal(py::object(d["name"])), "and can be read");

	d["list"] = std::vector<std::string>{ old, "a" };
	check(py::len(d["list"]) == 2, "in a list too");
	check(py::cast<std::string>(d["name"]) == "\xD0\x9C\xD0\xB5\xD1\x87", "the way back");
	std::cout << "[SPF] Text tests passed.\n";
	return 0;
}
