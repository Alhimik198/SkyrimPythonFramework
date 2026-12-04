#pragma once

#include <cstdint>

namespace SPF::UI
{
	struct ModifierState
	{
		bool shift{ false };
		bool ctrl{ false };
		bool alt{ false };

		bool operator==(const ModifierState&) const noexcept = default;
	};

	/// Maps a DirectInput keyboard scan code (DIK_*) to a Win32 virtual-key code (VK_*),
	/// or returns 0 if the scan code should fall back to MapVirtualKeyW.
	inline constexpr std::uint32_t ScanCodeToVkPure(std::uint32_t a_scanCode) noexcept
	{
		// Function keys F1-F12
		if (a_scanCode >= 0x3B && a_scanCode <= 0x44) {
			return 0x70u + (a_scanCode - 0x3Bu);  // VK_F1..VK_F10
		}
		if (a_scanCode == 0x57u) return 0x7Au;  // VK_F11
		if (a_scanCode == 0x58u) return 0x7Bu;  // VK_F12

		// Top number row ('1'..'0')
		if (a_scanCode >= 0x02u && a_scanCode <= 0x0Au) {
			return '1' + (a_scanCode - 0x02u);
		}
		if (a_scanCode == 0x0Bu) return '0';

		switch (a_scanCode) {
		case 0x01u: return 0x1Bu;  // VK_ESCAPE
		case 0x0Eu: return 0x08u;  // VK_BACK
		case 0x0Fu: return 0x09u;  // VK_TAB
		case 0x1Cu:                // DIK_RETURN
		case 0x9Cu: return 0x0Du;  // DIK_NUMPADENTER -> VK_RETURN
		case 0x39u: return 0x20u;  // VK_SPACE
		case 0x3Au: return 0x14u;  // VK_CAPITAL

		// Letters Q..P
		case 0x10u: return 'Q';
		case 0x11u: return 'W';
		case 0x12u: return 'E';
		case 0x13u: return 'R';
		case 0x14u: return 'T';
		case 0x15u: return 'Y';
		case 0x16u: return 'U';
		case 0x17u: return 'I';
		case 0x18u: return 'O';
		case 0x19u: return 'P';

		// Letters A..L
		case 0x1Eu: return 'A';
		case 0x1Fu: return 'S';
		case 0x20u: return 'D';
		case 0x21u: return 'F';
		case 0x22u: return 'G';
		case 0x23u: return 'H';
		case 0x24u: return 'J';
		case 0x25u: return 'K';
		case 0x26u: return 'L';

		// Letters Z..M
		case 0x2Cu: return 'Z';
		case 0x2Du: return 'X';
		case 0x2Eu: return 'C';
		case 0x2Fu: return 'V';
		case 0x30u: return 'B';
		case 0x31u: return 'N';
		case 0x32u: return 'M';

		// Numpad
		case 0x37u: return 0x6Au;  // VK_MULTIPLY
		case 0x47u: return 0x67u;  // VK_NUMPAD7
		case 0x48u: return 0x68u;  // VK_NUMPAD8
		case 0x49u: return 0x69u;  // VK_NUMPAD9
		case 0x4Au: return 0x6Du;  // VK_SUBTRACT
		case 0x4Bu: return 0x64u;  // VK_NUMPAD4
		case 0x4Cu: return 0x65u;  // VK_NUMPAD5
		case 0x4Du: return 0x66u;  // VK_NUMPAD6
		case 0x4Eu: return 0x6Bu;  // VK_ADD
		case 0x4Fu: return 0x61u;  // VK_NUMPAD1
		case 0x50u: return 0x62u;  // VK_NUMPAD2
		case 0x51u: return 0x63u;  // VK_NUMPAD3
		case 0x52u: return 0x60u;  // VK_NUMPAD0
		case 0x53u: return 0x6Eu;  // VK_DECIMAL
		case 0xB5u: return 0x6Fu;  // VK_DIVIDE

		// System & Navigation / Extended DirectInput scan codes (0x80+ cannot use raw MapVirtualKeyW)
		case 0xB7u: return 0x2Cu;  // VK_SNAPSHOT (PrintScreen)
		case 0xC5u: return 0x13u;  // VK_PAUSE
		case 0xC7u: return 0x24u;  // VK_HOME
		case 0xC8u: return 0x26u;  // VK_UP
		case 0xC9u: return 0x21u;  // VK_PRIOR (PageUp)
		case 0xCBu: return 0x25u;  // VK_LEFT
		case 0xCDu: return 0x27u;  // VK_RIGHT
		case 0xCFu: return 0x23u;  // VK_END
		case 0xD0u: return 0x28u;  // VK_DOWN
		case 0xD1u: return 0x22u;  // VK_NEXT (PageDown)
		case 0xD2u: return 0x2Du;  // VK_INSERT
		case 0xD3u: return 0x2Eu;  // VK_DELETE

		default: return 0u;
		}
	}

	/// Resolves effective modifier state using DirectInput (authoritative in Skyrim) plus same-frame batch state,
	/// while tolerating software/macro Win32 Shift and preventing stuck Win32 Alt/Ctrl after Alt+Tab from poisoning combos.
	inline constexpr ModifierState ResolveEffectiveModifiers(
		bool          a_diAvailable,
		ModifierState a_diMods,
		ModifierState a_batchMods,
		ModifierState a_winMods) noexcept
	{
		if (!a_diAvailable) {
			return a_winMods;
		}

		ModifierState out{
			a_diMods.shift || a_batchMods.shift,
			a_diMods.ctrl || a_batchMods.ctrl,
			a_diMods.alt || a_batchMods.alt
		};

		// Allow software/macro Win32-only Shift without letting stuck Win32 Alt/Ctrl taint DirectInput combos.
		if (!out.shift && !out.ctrl && !out.alt &&
			a_winMods.shift && !a_winMods.ctrl && !a_winMods.alt) {
			out.shift = true;
		}

		return out;
	}

	inline constexpr bool ModifiersDisagree(ModifierState a_a, ModifierState a_b) noexcept
	{
		return a_a != a_b;
	}
}
