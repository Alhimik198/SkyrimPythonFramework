#include "Engine/Overlap.h"

#include <algorithm>
#include <cmath>

namespace SPF::Engine::Overlap
{
	namespace
	{
		Vec    operator+(const Vec& a, const Vec& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
		Vec    operator-(const Vec& a, const Vec& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
		Vec    operator*(const Vec& a, double k) { return { a.x * k, a.y * k, a.z * k }; }
		double Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
		Vec    Cross(const Vec& a, const Vec& b)
		{
			return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
		}
		double Length(const Vec& a) { return std::sqrt(Dot(a, a)); }

		const Vec& Farthest(const Piece& a_piece, const Vec& a_way)
		{
			return *std::ranges::max_element(a_piece.points, {}, [&](const Vec& p) { return Dot(p, a_way); });
		}

		struct Corner  // of the difference of two pieces
		{
			Vec at, one;  // one: the point of the first piece it comes from
		};
		struct Nearest
		{
			std::vector<Corner> corners;
			std::vector<double> parts;
			Vec                 at;
		};

		/// The point of a hull of up to four corners that is nearest to zero.
		Nearest NearestToZero(const std::vector<Corner>& a_corners)
		{
			Nearest    best;
			double     bestLength = 1e300;
			const auto count = static_cast<unsigned>(a_corners.size());
			for (unsigned mask = 1; mask < (1u << count); ++mask) {
				std::vector<Corner> in;
				for (unsigned i = 0; i < count; ++i) {
					if (mask & (1u << i)) in.push_back(a_corners[i]);
				}
				const auto n = in.size() - 1;
				double     m[3][4]{};  // in[0] + sum t_i * e_i with the shortest length
				Vec        e[3];
				for (std::size_t i = 0; i < n; ++i) e[i] = in[i + 1].at - in[0].at;
				double size = 1.0;
				for (std::size_t i = 0; i < n; ++i) {
					for (std::size_t j = 0; j < n; ++j) m[i][j] = Dot(e[i], e[j]);
					m[i][3] = -Dot(e[i], in[0].at);
					size = std::max(size, m[i][i]);
				}
				bool good = true;
				for (std::size_t i = 0; i < n && good; ++i) {
					std::size_t top = i;
					for (std::size_t r = i + 1; r < n; ++r) {
						if (std::abs(m[r][i]) > std::abs(m[top][i])) top = r;
					}
					std::swap(m[i], m[top]);
					if (std::abs(m[i][i]) < 1e-10 * size) {
						good = false;  // flat: a smaller set of corners says the same
						break;
					}
					for (std::size_t r = 0; r < n; ++r) {
						if (r == i) continue;
						const double k = m[r][i] / m[i][i];
						for (std::size_t c = i; c < 4; ++c) m[r][c] -= k * m[i][c];
					}
				}
				if (!good) continue;
				std::vector<double> parts(in.size(), 1.0);
				Vec                 at = in[0].at;
				for (std::size_t i = 0; i < n; ++i) {
					parts[i + 1] = m[i][3] / m[i][i];
					parts[0] -= parts[i + 1];
					at = at + e[i] * parts[i + 1];
				}
				if (std::ranges::any_of(parts, [](double t) { return t < -1e-9; })) continue;
				if (const double length = Dot(at, at); length < bestLength - 1e-12) {
					bestLength = length;
					best = { std::move(in), std::move(parts), at };
				}
			}
			return best;
		}

		struct Gap
		{
			double distance{ 0.0 };
			Vec    pos;
			bool   apart{ false };  // farther than asked: no need to know how much
		};

		/// The distance between the hulls without their radii (the method of Gilbert, Johnson and Keerthi).
		Gap FindGap(const Piece& a_one, const Piece& a_two, double a_reach)
		{
			const auto corner = [&](const Vec& a_way) {
				const auto& one = Farthest(a_one, a_way);
				return Corner{ one - Farthest(a_two, a_way * -1.0), one };
			};
			Nearest closest;
			closest.corners = { corner(a_two.points.front() - a_one.points.front()) };
			closest.parts = { 1.0 };
			closest.at = closest.corners.front().at;
			for (int step = 0; step < 48; ++step) {
				const double square = Dot(closest.at, closest.at);
				if (square < 1e-8 || closest.corners.size() == 4) {
					closest.at = {};
					break;
				}
				const auto   next = corner(closest.at * -1.0);
				const double bound = Dot(closest.at, next.at);
				if (bound > 0.0 && bound * bound > square * a_reach * a_reach) return { 0.0, {}, true };
				if (square - bound < 1e-7 * square + 1e-9) break;
				auto corners = closest.corners;
				corners.push_back(next);
				auto found = NearestToZero(corners);
				if (Dot(found.at, found.at) >= square) break;  // no nearer: numbers are at their end
				closest = std::move(found);
			}
			Vec pos;
			for (std::size_t i = 0; i < closest.corners.size(); ++i) pos = pos + closest.corners[i].one * closest.parts[i];
			return { Length(closest.at), pos - closest.at * 0.5, false };
		}

		/// How far the hulls reach into each other, over the best of all directions.
		double CoreDepth(const Piece& a_one, const Piece& a_two)
		{
			const auto along = [&](const Vec& a_way) {
				return Dot(Farthest(a_one, a_way) - Farthest(a_two, a_way * -1.0), a_way);
			};
			std::vector<std::pair<double, Vec>> ways;
			const auto                          add = [&](const Vec& a_way) {
                const double length = Length(a_way);
                if (length < 1e-9) return;
                const Vec way = a_way * (1.0 / length);
                ways.emplace_back(along(way), way);
                ways.emplace_back(along(way * -1.0), way * -1.0);
			};
			for (const auto* piece : { &a_one, &a_two }) {
				for (const auto& normal : piece->normals) add(normal);
			}
			for (const auto& one : a_one.edges) {
				for (const auto& two : a_two.edges) add(Cross(one, two));
			}
			// These are all there is for boxes and triangles; what has no list of edges is searched.
			const auto whole = [](const Piece& p) { return !p.edges.empty(); };
			const bool search = !whole(a_one) || !whole(a_two);
			if (search || ways.empty()) {
				for (int x = -1; x <= 1; ++x) {
					for (int y = -1; y <= 1; ++y) {
						for (int z = 0; z <= 1; ++z) add({ double(x), double(y), double(z) });
					}
				}
			}
			std::ranges::sort(ways, {}, &std::pair<double, Vec>::first);
			double best = ways.front().first;
			if (search) {
				for (std::size_t i = 0; i < std::min<std::size_t>(ways.size(), 4); ++i) {
					auto [depth, way] = ways[i];
					for (double step = 0.4; step > 0.01;) {
						const Vec side = Cross(way, std::abs(way.z) < 0.8 ? Vec{ 0, 0, 1 } : Vec{ 1, 0, 0 });
						const Vec other = Cross(way, side);
						bool      better = false;
						for (const auto& turn : { side, side * -1.0, other, other * -1.0 }) {
							Vec tried = way + turn * step;
							tried = tried * (1.0 / Length(tried));
							if (const double found = along(tried); found < depth) {
								depth = found;
								way = tried;
								better = true;
								break;
							}
						}
						if (!better) step *= 0.5;
					}
					best = std::min(best, depth);
				}
			}
			return std::max(best, 0.0);
		}

		void Wrap(Piece& a_piece)
		{
			for (const auto& p : a_piece.points) a_piece.box.Add(p, a_piece.radius);
		}
	}

	void Box::Add(const Vec& a_point, double a_radius)
	{
		low = { std::min(low.x, a_point.x - a_radius), std::min(low.y, a_point.y - a_radius), std::min(low.z, a_point.z - a_radius) };
		high = { std::max(high.x, a_point.x + a_radius), std::max(high.y, a_point.y + a_radius), std::max(high.z, a_point.z + a_radius) };
	}

	bool Box::Meets(const Box& a_other) const
	{
		return low.x <= a_other.high.x && high.x >= a_other.low.x && low.y <= a_other.high.y &&
		       high.y >= a_other.low.y && low.z <= a_other.high.z && high.z >= a_other.low.z;
	}

	Piece MakeCapsule(const Vec& a_from, const Vec& a_to, double a_radius)
	{
		Piece out;
		out.points = { a_from, a_to };
		if (Length(a_to - a_from) < 1e-6) {
			out.points.pop_back();
		} else {
			out.edges = { a_to - a_from };
		}
		out.radius = a_radius;
		Wrap(out);
		return out;
	}

	Piece MakeTriangle(const Vec& a_a, const Vec& a_b, const Vec& a_c)
	{
		Piece out;
		out.points = { a_a, a_b, a_c };
		out.edges = { a_b - a_a, a_c - a_b, a_a - a_c };
		const auto up = Cross(out.edges[0], out.edges[1]);
		out.normals = { up };
		for (const auto& edge : out.edges) out.normals.push_back(Cross(up, edge));
		Wrap(out);
		return out;
	}

	Piece MakeBox(const Vec& a_center, const std::array<Vec, 3>& a_axes, const Vec& a_half, double a_radius)
	{
		Piece out;
		for (int i = 0; i < 8; ++i) {
			out.points.push_back(a_center + a_axes[0] * (i & 1 ? a_half.x : -a_half.x) +
								 a_axes[1] * (i & 2 ? a_half.y : -a_half.y) + a_axes[2] * (i & 4 ? a_half.z : -a_half.z));
		}
		out.normals.assign(a_axes.begin(), a_axes.end());
		out.edges = out.normals;
		out.radius = a_radius;
		Wrap(out);
		return out;
	}

	Piece MakeHull(std::vector<Vec> a_points, std::vector<Vec> a_normals, double a_radius)
	{
		Piece out;
		out.points = std::move(a_points);
		out.normals = std::move(a_normals);
		out.radius = a_radius;
		Wrap(out);
		return out;
	}

	Contact Touch(const Piece& a_one, const Piece& a_two)
	{
		if (a_one.points.empty() || a_two.points.empty() || !a_one.box.Meets(a_two.box)) return {};
		const double reach = a_one.radius + a_two.radius;
		const auto   gap = FindGap(a_one, a_two, reach);
		if (gap.apart || gap.distance > reach) return {};
		if (gap.distance > 1e-3) return { reach - gap.distance, gap.pos };
		return { reach + CoreDepth(a_one, a_two), gap.pos };
	}

	Meeting Meet(const std::vector<Piece>& a_one, const std::vector<Piece>& a_two, double a_min)
	{
		Meeting out;
		Box     around;
		for (const auto& piece : a_two) {
			around.Add(piece.box.low);
			around.Add(piece.box.high);
		}
		for (const auto& one : a_one) {
			if (!one.box.Meets(around)) continue;
			for (const auto& two : a_two) {
				if (!one.box.Meets(two.box)) continue;
				const auto contact = Touch(one, two);
				if (contact.depth < a_min || contact.depth <= 0.0) continue;
				out.where.Add(contact.pos);
				++out.count;
				if (contact.depth > out.depth) {
					out.depth = contact.depth;
					out.pos = contact.pos;
				}
			}
		}
		return out;
	}
}
