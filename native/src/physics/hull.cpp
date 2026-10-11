#include "hull.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

double HullMesh::volume() const {
	double v = 0.0;
	for (size_t t = 0; t + 2 < indices.size(); t += 3) {
		const Vec3 &a = vertices[indices[t]], &b = vertices[indices[t + 1]], &c = vertices[indices[t + 2]];
		v += dot(a, cross(b, c)) / 6.0;
	}
	return v;
}

Vec3 HullMesh::centroid() const {
	double v = 0.0;
	Vec3 c;
	for (size_t t = 0; t + 2 < indices.size(); t += 3) {
		const Vec3 &p = vertices[indices[t]], &q = vertices[indices[t + 1]], &r = vertices[indices[t + 2]];
		const double tet = dot(p, cross(q, r)) / 6.0; // tetrahedron with the origin
		v += tet;
		c += (p + q + r) * (tet / 4.0);
	}
	return v != 0.0 ? c / v : Vec3();
}

double HullMesh::surface_area() const {
	double a = 0.0;
	for (size_t t = 0; t + 2 < indices.size(); t += 3) {
		const Vec3 &p = vertices[indices[t]], &q = vertices[indices[t + 1]], &r = vertices[indices[t + 2]];
		a += 0.5 * length(cross(q - p, r - p));
	}
	return a;
}

double HullMesh::closure_error() const {
	Vec3 sum;
	double area = 0.0;
	for (size_t t = 0; t + 2 < indices.size(); t += 3) {
		const Vec3 &p = vertices[indices[t]], &q = vertices[indices[t + 1]], &r = vertices[indices[t + 2]];
		const Vec3 n2 = cross(q - p, r - p);
		sum += n2 * 0.5;
		area += 0.5 * length(n2);
	}
	return area > 0.0 ? length(sum) / area : 0.0;
}

void HullMesh::bounds(Vec3 &lo, Vec3 &hi) const {
	lo = hi = vertices.empty() ? Vec3() : vertices[0];
	for (const Vec3 &v : vertices) {
		lo = { std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z) };
		hi = { std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z) };
	}
}

void HullMesh::flip_winding() {
	for (size_t t = 0; t + 2 < indices.size(); t += 3) {
		std::swap(indices[t + 1], indices[t + 2]);
	}
}

HullMesh make_box_hull(double length, double beam, double depth) {
	HullMesh h;
	const double x = beam * 0.5, z = length * 0.5;
	h.vertices = {
		{ -x, 0, -z }, { x, 0, -z }, { x, 0, z }, { -x, 0, z }, // bottom
		{ -x, depth, -z }, { x, depth, -z }, { x, depth, z }, { -x, depth, z }, // top
	};
	h.indices = {
		0, 1, 2, 0, 2, 3, // bottom (-y)
		4, 6, 5, 4, 7, 6, // top (+y)
		0, 4, 5, 0, 5, 1, // bow (-z)
		3, 2, 6, 3, 6, 7, // stern (+z)
		0, 3, 7, 0, 7, 4, // port (-x)
		1, 5, 6, 1, 6, 2, // starboard (+x)
	};
	if (h.volume() < 0.0) {
		h.flip_winding();
	}
	return h;
}

HullMesh make_ship_hull(const ShipHullShape &s) {
	HullMesh h;
	const int n_sec = std::max(3, s.sections);
	const int k = std::max(2, s.points_per_side);
	const int ring = 2 * k + 1; // deck-port ... keel ... deck-starboard

	for (int i = 0; i < n_sec; ++i) {
		const double u = double(i) / (n_sec - 1); // 0 = bow, 1 = stern
		const double sp = 2.0 * u - 1.0; // -1 .. 1
		const double z = sp * s.length * 0.5;
		double half;
		if (sp < 0.0) {
			half = 1.0 - std::pow(-sp, s.bow_exponent);
		} else {
			half = 1.0 - (1.0 - s.transom_fraction) * std::pow(sp, s.stern_exponent);
		}
		half *= s.beam * 0.5;
		const double q = s.midship_fullness + (s.bow_fullness - s.midship_fullness) * std::max(0.0, -sp);
		for (int j = 0; j < ring; ++j) {
			// eta: height fraction, 1 at the deck edges, 0 at the keel.
			const double eta = double(std::abs(j - k)) / k;
			const double width = half * std::pow(1.0 - std::pow(1.0 - eta, q), 1.0 / q);
			const double side = j < k ? -1.0 : 1.0;
			h.vertices.push_back({ side * width, eta * s.depth, z });
		}
	}
	auto idx = [&](int sec, int j) { return sec * ring + j; };

	for (int i = 0; i + 1 < n_sec; ++i) {
		for (int j = 0; j + 1 < ring; ++j) {
			const int a = idx(i, j), b = idx(i, j + 1), c = idx(i + 1, j + 1), d = idx(i + 1, j);
			h.indices.insert(h.indices.end(), { a, b, c, a, c, d });
		}
		// Deck.
		const int a = idx(i, 0), b = idx(i + 1, 0), c = idx(i + 1, ring - 1), d = idx(i, ring - 1);
		h.indices.insert(h.indices.end(), { a, b, c, a, c, d });
	}

	// Transom: fan from a point inside the last section, around its ring and back along the deck.
	const int centre = int(h.vertices.size());
	h.vertices.push_back({ 0.0, 0.6 * s.depth, s.length * 0.5 });
	for (int j = 0; j < ring; ++j) {
		const int next = (j + 1) % ring;
		h.indices.insert(h.indices.end(), { centre, idx(n_sec - 1, j), idx(n_sec - 1, next) });
	}
	// The bow section has zero width, so it needs no cap.

	// Drop degenerate (zero-area) triangles at the bow.
	std::vector<int> kept;
	for (size_t t = 0; t + 2 < h.indices.size(); t += 3) {
		const Vec3 &p = h.vertices[h.indices[t]], &q2 = h.vertices[h.indices[t + 1]], &r = h.vertices[h.indices[t + 2]];
		if (length(cross(q2 - p, r - p)) > 1e-12) {
			kept.insert(kept.end(), { h.indices[t], h.indices[t + 1], h.indices[t + 2] });
		}
	}
	h.indices = kept;
	if (h.volume() < 0.0) {
		h.flip_winding();
	}
	return h;
}

} // namespace marisim::physics
