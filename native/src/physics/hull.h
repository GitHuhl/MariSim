#pragma once
// Low-poly physics hull: a closed triangle mesh in the hull frame (see math.h for axes),
// counter-clockwise seen from outside, so (b - a) x (c - a) points out of the hull.

#include "math.h"

#include <vector>

namespace marisim::physics {

struct HullMesh {
	std::vector<Vec3> vertices;
	std::vector<int> indices; // 3 per triangle

	int triangle_count() const { return int(indices.size() / 3); }
	double volume() const; // enclosed volume (divergence theorem); > 0 for correct winding
	Vec3 centroid() const; // of the enclosed volume
	double surface_area() const;
	// |sum of outward area vectors| / total area: 0 for a closed (watertight) surface.
	double closure_error() const;
	void bounds(Vec3 &lo, Vec3 &hi) const;
	void flip_winding();
};

// Box: x in [-beam/2, beam/2], y in [0, depth] (keel at y = 0), z in [-length/2, length/2].
HullMesh make_box_hull(double length, double beam, double depth);

// Simple ship-like hull, keel at y = 0, bow at z = -length/2, transom stern at +length/2.
// Sections are superellipses (U-shaped amidships, V-shaped toward the bow).
struct ShipHullShape {
	double length = 60.0;
	double beam = 12.0;
	double depth = 7.0;
	int sections = 24;
	int points_per_side = 6; // keel to deck edge
	double bow_exponent = 2.0; // waterline half-breadth falls off as 1 - |s|^p toward the bow
	double stern_exponent = 4.0;
	double transom_fraction = 0.6; // transom half-breadth / max half-breadth
	double midship_fullness = 4.0; // section superellipse exponent amidships (U)
	double bow_fullness = 1.4; // ... at the bow (V)
};
HullMesh make_ship_hull(const ShipHullShape &shape);

} // namespace marisim::physics
