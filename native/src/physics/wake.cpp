#include "wake.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

void WakeTrail::record(double time, double x, double z, double speed) {
	while (!samples.empty() && time - samples.front().time > settings.max_age) {
		samples.pop_front();
	}
	const double intensity = std::clamp(speed / settings.full_intensity_speed, 0.0, 1.0);
	if (samples.empty()) {
		samples.push_back({ x, z, time, 0.0, intensity });
		return;
	}
	const WakeSample &last = samples.back();
	const double d = std::hypot(x - last.x, z - last.z);
	// A ship at rest leaves no new ribbon (no zero-length segments).
	if (d >= settings.spacing || (d > 0.05 && time - last.time >= settings.max_interval)) {
		samples.push_back({ x, z, time, last.along + d, intensity });
	}
}

double WakeTrail::width_at(double age) const {
	return settings.start_width + settings.spread * std::sqrt(std::max(0.0, age));
}

void WakeTrail::build_mesh(double time, double head_x, double head_z, double head_intensity, const Vec3 &origin,
		WakeMesh &out) const {
	out = WakeMesh();
	std::vector<WakeSample> pts(samples.begin(), samples.end());
	if (!pts.empty()) {
		const WakeSample &last = pts.back();
		const double d = std::hypot(head_x - last.x, head_z - last.z);
		if (d > 0.05) {
			pts.push_back({ head_x, head_z, time, last.along + d, head_intensity });
		}
	}
	const size_t n = pts.size();
	if (n < 2) {
		return;
	}
	for (size_t i = 0; i < n; ++i) {
		// Track direction by central difference; across = horizontal perpendicular.
		const WakeSample &a = pts[i == 0 ? 0 : i - 1];
		const WakeSample &b = pts[i + 1 < n ? i + 1 : n - 1];
		double dx = b.x - a.x, dz = b.z - a.z;
		const double len = std::hypot(dx, dz);
		if (len > 0.0) {
			dx /= len;
			dz /= len;
		}
		const double age = std::max(0.0, time - pts[i].time);
		const double half = 0.5 * width_at(age);
		// Starboard of the track (+X when heading -Z).
		const double px = -dz, pz = dx;
		for (int side = -1; side <= 1; side += 2) {
			out.positions.push_back({ pts[i].x + side * px * half - origin.x, 0.0, pts[i].z + side * pz * half - origin.z });
			out.age.push_back(age);
			out.intensity.push_back(pts[i].intensity);
			out.across.push_back(side);
			out.along.push_back(pts[i].along);
		}
	}
	for (size_t i = 0; i + 1 < n; ++i) {
		const int l0 = int(2 * i), r0 = l0 + 1, l1 = l0 + 2, r1 = l0 + 3;
		out.indices.insert(out.indices.end(), { l0, l1, r1, l0, r1, r0 });
	}
}

} // namespace marisim::physics
