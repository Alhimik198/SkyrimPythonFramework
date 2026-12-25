#pragma once

#include <algorithm>
#include <cmath>

/// Where a body must lean and an arm must bend for the hand to be at a point.
/// No engine types: see the tests.
namespace SPF::Engine::ArmIk
{
	struct Vec
	{
		float x{ 0 }, y{ 0 }, z{ 0 };

		Vec operator+(const Vec& a_o) const { return { x + a_o.x, y + a_o.y, z + a_o.z }; }
		Vec operator-(const Vec& a_o) const { return { x - a_o.x, y - a_o.y, z - a_o.z }; }
		Vec operator*(float a_k) const { return { x * a_k, y * a_k, z * a_k }; }
	};

	inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline Vec   Cross(const Vec& a, const Vec& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	inline float Length(const Vec& a) { return std::sqrt(Dot(a, a)); }
	inline Vec   Unit(const Vec& a)
	{
		const float n = Length(a);
		return n > 1e-5f ? a * (1.0f / n) : Vec{};
	}

	/// A rotation; rows and columns as in NiMatrix3.
	struct Turn
	{
		float m[3][3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

		Vec operator*(const Vec& a) const
		{
			return { m[0][0] * a.x + m[0][1] * a.y + m[0][2] * a.z,
				m[1][0] * a.x + m[1][1] * a.y + m[1][2] * a.z,
				m[2][0] * a.x + m[2][1] * a.y + m[2][2] * a.z };
		}

		Turn operator*(const Turn& a_o) const
		{
			Turn out;
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) out.m[r][c] = m[r][0] * a_o.m[0][c] + m[r][1] * a_o.m[1][c] + m[r][2] * a_o.m[2][c];
			}
			return out;
		}

		Turn Back() const
		{
			Turn out;
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) out.m[r][c] = m[c][r];
			}
			return out;
		}
	};

	/// Around a unit axis, counterclockwise when the axis points at the viewer.
	inline Turn About(const Vec& a_axis, float a_angle)
	{
		Turn out;
		if (Dot(a_axis, a_axis) < 0.5f) return out;
		const float c = std::cos(a_angle), s = std::sin(a_angle), t = 1.0f - c;
		const auto& [x, y, z] = a_axis;
		const float rows[3][3]{ { t * x * x + c, t * x * y - s * z, t * x * z + s * y },
			{ t * x * y + s * z, t * y * y + c, t * y * z - s * x },
			{ t * x * z - s * y, t * y * z + s * x, t * z * z + c } };
		for (int r = 0; r < 3; ++r) {
			for (int k = 0; k < 3; ++k) out.m[r][k] = rows[r][k];
		}
		return out;
	}

	inline float Angle(const Vec& a, const Vec& b) { return std::acos(std::clamp(Dot(Unit(a), Unit(b)), -1.0f, 1.0f)); }

	/// World positions of the joints.
	struct Pose
	{
		Vec spine, shoulder, elbow, hand;
	};

	/// Turns in the world: the body about the spine, then the forearm about the elbow, then the whole
	/// arm about the shoulder.
	struct Bend
	{
		Turn lean, fore, upper;
		Pose pose;  // afterwards
	};

	/// `a_weight` 0..1 is how far the movement has come. The body leans only when the arm is too short.
	inline Bend Reach(const Pose& a_from, const Vec& a_to, float a_weight, float a_maxLean = 0.65f)
	{
		Bend        out;
		const float a = Length(a_from.elbow - a_from.shoulder), b = Length(a_from.hand - a_from.elbow);
		out.pose = a_from;
		if (!(a > 1.0f && b > 1.0f)) return out;  // no arm to speak of
		const float arm = (a + b) * 0.985f;

		Vec  ahead = a_to - a_from.spine;
		ahead.z = 0.0f;
		const Vec axis = Unit(Cross({ 0, 0, 1 }, Unit(ahead)));
		float     lean = 0.0f;
		constexpr int kSteps = 24;
		for (int i = 0; i <= kSteps; ++i) {
			lean = a_maxLean * static_cast<float>(i) / kSteps;
			const Vec shoulder = a_from.spine + About(axis, lean) * (a_from.shoulder - a_from.spine);
			if (Length(a_to - shoulder) <= arm) break;
		}
		out.lean = About(axis, lean * a_weight);
		const auto moved = [&](const Vec& a_joint) { return a_from.spine + out.lean * (a_joint - a_from.spine); };
		Pose       at{ a_from.spine, moved(a_from.shoulder), moved(a_from.elbow), moved(a_from.hand) };

		const float gap = std::clamp(Length(a_to - at.shoulder), std::min(std::abs(a - b) + 1.0f, arm), arm);
		const Vec   up = at.shoulder - at.elbow, down = at.hand - at.elbow;
		const float now = Angle(up, down);
		const float want = std::acos(std::clamp((a * a + b * b - gap * gap) / (2.0f * a * b), -1.0f, 1.0f));
		Vec         hinge = Unit(Cross(up, down));
		if (Dot(hinge, hinge) < 0.5f) hinge = axis;  // a straight arm
		out.fore = About(hinge, (want - now) * a_weight);
		at.hand = at.elbow + out.fore * down;

		const Vec from = at.hand - at.shoulder, to = a_to - at.shoulder;
		out.upper = About(Unit(Cross(from, to)), Angle(from, to) * a_weight);
		at.elbow = at.shoulder + out.upper * (at.elbow - at.shoulder);
		at.hand = at.shoulder + out.upper * from;
		out.pose = at;
		return out;
	}
}
