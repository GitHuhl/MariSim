#include "thrusters.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

Vec3 thruster_force(Thruster &t, double dt, const Vec3 &forward, const Vec3 &stbd, double u) {
	t.level += std::clamp(std::clamp(t.command, -1.0, 1.0) - t.level, -t.rate * dt, t.rate * dt);
	if (t.type == Thruster::AZIMUTH) {
		const double d = std::remainder(t.angle_target - t.angle, 2.0 * M_PI);
		t.angle += std::clamp(d, -t.turn_rate * dt, t.turn_rate * dt);
	}
	double f = t.max_thrust * t.level;
	if (t.type == Thruster::TUNNEL) {
		f /= 1.0 + u * u; // u in m/s: 1/2 at 1 m/s, 1/5 at 2 m/s
		t.force = f;
		return stbd * f;
	}
	// Azimuth: thrust falls a little with the inflow along the drive's axis.
	const Vec3 dir = forward * std::cos(t.angle) + stbd * std::sin(t.angle);
	const double inflow = std::max(0.0, u * std::cos(t.angle)) * (f >= 0.0 ? 1.0 : -1.0);
	f *= std::clamp(1.0 - 0.06 * inflow, 0.5, 1.0);
	t.force = f;
	return dir * f;
}

} // namespace marisim::physics
