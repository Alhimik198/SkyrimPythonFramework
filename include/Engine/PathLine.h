#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

/// Pulls a way through the edges of a navmesh tight, like a string. No engine types: see the tests.
namespace SPF::Engine::PathLine
{
	/// The edge crossed between two triangles; left and right as seen when walking.
	template <class P>
	struct Gate
	{
		P left, right;
	};

	/// Twice the area; positive when c lies to the left of the line a-b.
	template <class P>
	float Side(const P& a_a, const P& a_b, const P& a_c)
	{
		return (a_b.x - a_a.x) * (a_c.y - a_a.y) - (a_b.y - a_a.y) * (a_c.x - a_a.x);
	}

	template <class P>
	P Between(const P& a_a, const P& a_b, float a_part)
	{
		P out = a_a;
		out.x += (a_b.x - a_a.x) * a_part;
		out.y += (a_b.y - a_a.y) * a_part;
		out.z += (a_b.z - a_a.z) * a_part;
		return out;
	}

	/// Turns an edge into a gate for somebody coming from a_from, a body's width off its ends.
	template <class P>
	Gate<P> MakeGate(const P& a_1, const P& a_2, const P& a_from, float a_margin)
	{
		const float width = std::hypot(a_2.x - a_1.x, a_2.y - a_1.y);
		const float part = width > 1.0f ? std::min(a_margin / width, 0.45f) : 0.45f;
		const P     one = Between(a_1, a_2, part), two = Between(a_2, a_1, part);
		return Side(a_from, a_1, a_2) > 0.0f ? Gate<P>{ two, one } : Gate<P>{ one, two };
	}

	/// The shortest line from a_from through all gates to a_to. A point is kept at every bend and
	/// at every gate in between, so that the heights stay true.
	template <class P>
	std::vector<P> Pull(const P& a_from, const std::vector<Gate<P>>& a_gates, const P& a_to)
	{
		std::vector<Gate<P>> gates = a_gates;
		gates.push_back({ a_to, a_to });
		struct Bend
		{
			P           pos;
			std::size_t gate;  // it lies in this one
		};
		std::vector<Bend> bends;
		P                 apex = a_from, left = a_from, right = a_from;
		std::size_t       leftAt = 0, rightAt = 0;
		const auto        same = [](const P& a, const P& b) { return std::hypot(a.x - b.x, a.y - b.y) < 0.01f; };
		const auto        restart = [&](const P& a_pos, std::size_t a_gate) {
			bends.push_back({ a_pos, a_gate });
			apex = left = right = a_pos;
			leftAt = rightAt = a_gate;
			return a_gate;
		};
		for (std::size_t i = 0; i < gates.size(); ++i) {
			const auto& gate = gates[i];
			if (Side(apex, right, gate.right) >= 0.0f) {
				if (same(apex, right) || Side(apex, left, gate.right) < 0.0f) {
					right = gate.right;
					rightAt = i;
				} else {
					i = restart(left, leftAt);
					continue;
				}
			}
			if (Side(apex, left, gate.left) <= 0.0f) {
				if (same(apex, left) || Side(apex, right, gate.left) > 0.0f) {
					left = gate.left;
					leftAt = i;
				} else {
					i = restart(right, rightAt);
					continue;
				}
			}
		}
		if (bends.empty() || bends.back().gate + 1 < gates.size() || !same(bends.back().pos, a_to)) bends.push_back({ a_to, gates.size() - 1 });

		std::vector<P> out{ a_from };
		std::size_t    next = 0;
		for (const auto& bend : bends) {
			const P from = out.back();
			for (; next < bend.gate; ++next) {
				const auto& gate = gates[next];
				const float l = Side(from, bend.pos, gate.left), r = Side(from, bend.pos, gate.right);
				const float part = std::abs(l - r) > 0.01f ? std::clamp(l / (l - r), 0.0f, 1.0f) : 0.5f;
				const P     cross = Between(gate.left, gate.right, part);
				if (!same(out.back(), cross) && !same(bend.pos, cross)) out.push_back(cross);
			}
			next = std::max(next, bend.gate + 1);
			if (!same(out.back(), bend.pos)) out.push_back(bend.pos);
		}
		return out;
	}
}
