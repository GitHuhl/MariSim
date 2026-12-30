#pragma once
// What a modelled propeller says about itself: how wide it is and which way it must turn to push
// the ship ahead, from the slant of its blades. Pure C++, deterministic.

#include "math.h"

#include <vector>

namespace marisim::physics {

struct PropellerShape {
	double diameter = 0.0; // m, about the shaft line; 0: no triangles
	// +1: turns clockwise seen from astern when going ahead (right-handed), -1 the other way,
	// 0: can't tell (no slanted blades).
	int turn = 0;
	// How far the middle of the surface lies from the shaft line, / the radius: near 0 when the
	// propeller is modelled around its shaft.
	double off_centre = 0.0;
};

// `triangles`: three points each. `origin`: a point on the shaft line; `forward`: the shaft line,
// toward the bow.
PropellerShape measure_propeller(const std::vector<Vec3> &triangles, const Vec3 &origin, const Vec3 &forward);

} // namespace marisim::physics
