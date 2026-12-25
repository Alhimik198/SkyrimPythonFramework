#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace SPF::Engine::PlayerControl
{
	// What the player sees and presses: open menus, message boxes, talks, item lists, the view.
	// Queries run on the game thread, which also works while a menu pauses the game.

	struct Topic
	{
		std::string text;
		RE::FormID  topicId{ 0 };
		RE::FormID  infoId{ 0 };
		bool        neverSaid{ false };
	};

	struct Subtitle
	{
		RE::FormID  speakerId{ 0 };
		std::string text;
	};

	struct State
	{
		bool                     paused{ false };
		std::vector<std::string> menus;  // bottom to top
		bool                     hasMessage{ false };
		std::string              message;
		std::vector<std::string> buttons;
		RE::FormID               talkingTo{ 0 };
		bool                     speaking{ false };  // the NPC says something now
		std::vector<Topic>       topics;
		std::vector<Subtitle>    subtitles;
	};

	struct MenuItem
	{
		std::int32_t  index{ 0 };
		RE::FormID    formId{ 0 };
		std::string   name;
		std::uint32_t count{ 0 };
		bool          equipped{ false };
		RE::FormID    ownerId{ 0 };  // whose item it is: tells the two sides of a trade apart
	};

	using Arg = std::variant<double, std::string, bool>;
	using Value = std::variant<std::monostate, double, std::string, bool>;

	std::optional<State> GetState();

	/// Shows or hides a menu by name.
	bool ShowMenu(std::string a_menu, bool a_show);
	bool OpenContainer(RE::FormID a_refId);  // of an actor: everything it carries
	bool OpenBarter(RE::FormID a_actorId);

	/// Items of the inventory, container, barter or gift menu; nullopt when it is not open.
	std::optional<std::vector<MenuItem>> GetMenuItems(std::string a_menu);
	bool                                 SelectMenuItem(std::string a_menu, std::int32_t a_index);

	/// What a button of the menu calls in the game, e.g. "ItemSelect". The first argument is the
	/// number of the answer (0 = nobody waits for one); the real ones follow.
	bool  CallMenu(std::string a_menu, std::string a_method, std::vector<Arg> a_args);
	Value InvokeMenu(std::string a_menu, std::string a_path, std::vector<Arg> a_args);
	Value GetMenuValue(std::string a_menu, std::string a_path);
	bool  SetMenuValue(std::string a_menu, std::string a_path, Arg a_value);

	/// Turns the player and the camera behind; radians, pitch down is positive. With a_glide the
	/// view gets there smoothly, frame by frame, in about three times that many seconds.
	bool Look(float a_yaw, float a_pitch, float a_glide);
	void GlideOnFrame();  // on the main thread, once a frame
	bool SetFirstPerson(bool a_first);
	bool SetGameSpeed(float a_multiplier);

	/// Load doors to pass, in order, to get from one reference to another; empty when both are in
	/// one place, nullopt when there is no way. Locked doors are not used.
	std::optional<std::vector<RE::FormID>> FindDoorRoute(RE::FormID a_from, RE::FormID a_to);

	/// Code of the key bound to a control, as Papyrus `Input` takes it, or 0.
	std::uint32_t GetControlKey(std::string a_control);

	/// Presses or releases a key (scan code) or a mouse button (256 left, 257 right...) for the game
	/// only. Unlike SKSE's Papyrus `Input` it also has buttons and works while another window is
	/// active. Let go by itself after a minute.
	bool HoldKey(std::uint32_t a_key, bool a_down);

	/// From the hook on the game's input queue: adds the pressed keys to the events of this frame.
	RE::InputEvent* AddKeys(RE::InputEvent* a_first);
	void            ForgetKeys();
}
