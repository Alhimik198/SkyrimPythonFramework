#pragma once

namespace SPF::Engine
{
	/// The loaded world goes away: another save, a new game. Whatever still points into it is
	/// forgotten, since the game gives the same ids and handles to other things. On the main thread.
	void EndSession();
}
