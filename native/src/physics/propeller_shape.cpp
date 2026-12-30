#include "propeller_shape.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

PropellerShape measure_propeller(const std::vector<Vec3> &triangles, const Vec3 &origin, const Vec3 &forward) {
	PropellerShape out;
	const Vec3 axis = forward * (1.0 / length(forward));
	const auto from_axis = [&](const Vec3 &p) {
		const Vec3 r = p - origin;
		return r - axis * dot(r, axis);
	};
	double radius = 0.0, area_sum = 0.0, slant = 0.0;
	Vec3 middle;
	for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
		const Vec3 &a = triangles[i], &b = triangles[i + 1], &c = triangles[i + 2];
		radius = std::max({ radius, length(from_axis(a)), length(from_axis(b)), length(from_axis(c)) });
		const Vec3 n = cross(b - a, c - a);
		const double area = 0.5 * length(n);
		const Vec3 r = from_axis((a + b + c) * (1.0 / 3.0));
		const double rl = length(r);
		if (area <= 0.0) {
			continue;
		}
		area_sum += area;
		middle += r * area;
		if (rl > 0.0) {
			// Turning clockwise about `axis`, the surface moves along `t`. Water resists along its
			// normal, which pushes ahead when n.t and n.axis have opposite signs. Both faces of a
			// blade agree, whichever way they are wound.
			const Vec3 t = cross(axis, r) * (1.0 / rl);
			slant -= dot(n, t) * dot(n, axis) / (4.0 * area);
		}
	}
	if (area_sum <= 0.0 || radius <= 0.0) {
		return out;
	}
	out.diameter = 2.0 * radius;
	out.turn = std::abs(slant) < 0.02 * area_sum ? 0 : (slant > 0.0 ? 1 : -1);
	out.off_centre = length(middle) / area_sum / radius;
	return out;
}

} // namespace marisim::physics
