#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace SPF::Core
{
	// Validates a 5-byte relative CALL (E8 rel32) whose target lies in committed executable memory.
	inline bool IsRelCallSite(std::uintptr_t a_addr) noexcept
	{
		if (a_addr == 0) {
			return false;
		}
		MEMORY_BASIC_INFORMATION mbiSite{};
		if (::VirtualQuery(reinterpret_cast<LPCVOID>(a_addr), &mbiSite, sizeof(mbiSite)) == 0 ||
			mbiSite.State != MEM_COMMIT) {
			return false;
		}
		const auto* p = reinterpret_cast<const std::uint8_t*>(a_addr);
		if (p[0] != 0xE8) {
			return false;
		}
		std::int32_t rel = 0;
		std::memcpy(&rel, p + 1, sizeof(rel));
		const auto target = static_cast<std::uintptr_t>(
			static_cast<std::intptr_t>(a_addr) + 5 + static_cast<std::intptr_t>(rel));

		MEMORY_BASIC_INFORMATION mbiTarget{};
		if (::VirtualQuery(reinterpret_cast<LPCVOID>(target), &mbiTarget, sizeof(mbiTarget)) == 0 ||
			mbiTarget.State != MEM_COMMIT) {
			return false;
		}
		constexpr DWORD kExecMask =
			PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
		return (mbiTarget.Protect & kExecMask) != 0;
	}
}
