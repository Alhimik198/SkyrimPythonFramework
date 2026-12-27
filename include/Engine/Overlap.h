#pragma once

#include <array>
#include <vector>

namespace SPF::Engine::Overlap
{
	// How deep one convex body is in another. Knows nothing of the game, so it is tested without it.

	struct Vec
	{
		double x{ 0.0 }, y{ 0.0 }, z{ 0.0 };
	};
	struct Box
	{
		Vec  low{ 1e30, 1e30, 1e30 }, high{ -1e30, -1e30, -1e30 };
		void Add(const Vec& a_point, double a_radius = 0.0);
		bool Empty() const { return low.x > high.x; }
		bool Meets(const Box& a_other) const;
	};

	/// The hull of a few points, thickened by a radius: a ball has one, a capsule two, a triangle three.
	struct Piece
	{
		std::vector<Vec> points;
		std::vector<Vec> normals;  // of its sides, may be empty
		std::vector<Vec> edges;    // directions of its edges, may be empty
		double           radius{ 0.0 };
		Box              box;
	};
	Piece MakeCapsule(const Vec& a_from, const Vec& a_to, double a_radius);
	Piece MakeTriangle(const Vec& a_a, const Vec& a_b, const Vec& a_c);
	/// a_axes are unit vectors, a_half the half sizes along them.
	Piece MakeBox(const Vec& a_center, const std::array<Vec, 3>& a_axes, const Vec& a_half, double a_radius = 0.0);
	Piece MakeHull(std::vector<Vec> a_points, std::vector<Vec> a_normals, double a_radius = 0.0);

	struct Contact
	{
		double depth{ 0.0 };  // the shortest way to pull the two apart; 0 = they do not meet
		Vec    pos;           // a point that belongs to both
	};
	Contact Touch(const Piece& a_one, const Piece& a_two);

	struct Meeting
	{
		double depth{ 0.0 };  // of the deepest contact
		Vec    pos;           // of the deepest contact
		Box    where;         // around all contacts
		int    count{ 0 };
	};
	/// All pieces against all; contacts shallower than a_min do not count.
	Meeting Meet(const std::vector<Piece>& a_one, const std::vector<Piece>& a_two, double a_min);
}
