#pragma once

#include <algorithm>
#include <chrono>

namespace SPF::Engine
{
	/// Holds a thread that others put questions to: it goes on answering them until a_done() or the
	/// deadline. What was put before a_done() came true is answered too. False: the time ran out.
	/// a_run() answers all that waits; a_wait(ms) sleeps until something new comes.
	template <class Run, class Wait, class Done>
	bool PumpUntil(std::chrono::steady_clock::time_point a_deadline, Run&& a_run, Wait&& a_wait, Done&& a_done)
	{
		using namespace std::chrono;
		while (true) {
			const bool done = a_done();
			a_run();
			if (done) return true;
			const auto left = duration_cast<milliseconds>(a_deadline - steady_clock::now());
			if (left.count() <= 0) {
				if (!a_done()) return false;
				a_run();
				return true;
			}
			a_wait(std::min(left, milliseconds(5)));
		}
	}
}
