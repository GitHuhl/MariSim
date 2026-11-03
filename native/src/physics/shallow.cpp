#include "shallow.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

MmgCoefficients mmg_estimate(double L, double B, double T, double cb) {
	MmgCoefficients c; // KVLCC2 defaults for what isn't estimated (nonlinear terms, propeller, rudder)
	const double k = M_PI * (T / L) * (T / L);
	const double s = L / T; // Clarke's L^2 scaling -> MMG's L T
	c.Yv = -k * (1.0 + 0.40 * cb * B / T) * s;
	c.Yr = -k * (-0.5 + 2.2 * B / L - 0.080 * B / T) * s;
	c.Nv = -k * (0.5 + 2.4 * T / L) * s;
	c.Nr = -k * (0.25 + 0.039 * B / T - 0.56 * B / L) * s;
	c.my = k * (1.0 + 0.16 * cb * B / T - 5.1 * (B / L) * (B / L)) * s;
	c.Jz = k * (1.0 / 12.0 + 0.017 * cb * B / T - 0.33 * B / L) * s;
	const double m = 2.0 * cb * B / L; // ship mass / (1/2 rho L^2 T)
	c.mx = 0.075 * m; // KVLCC2's ratio
	// Wake and thrust deduction from fullness (single screw, Holtrop-like trend).
	c.wP0 = std::clamp(0.5 * cb - 0.05, 0.1, 0.45);
	c.tP = 0.6 * c.wP0;
	return c;
}

ShallowFactors shallow_factors(double h, double T, double B, double cb) {
	ShallowFactors f;
	if (!(h > 0.0) || h > 50.0 * T) {
		return f;
	}
	const double t = std::min(T / h, 1.0 / 1.05); // keep a little water under the keel
	const double n = 0.40 * cb * B / T;
	f.sway = 1.0 / std::pow(1.0 - t, n) - t;
	f.yaw = f.sway; // yaw damping rises with the sway forces: a shallow-water turn is wider
	f.resistance = 1.0 + t * t; // the water has to squeeze past: more drag, lower speed
	return f;
}

double squat(double volume, double L, double U, double h, double g) {
	if (!(h > 0.0) || U <= 0.0) {
		return 0.0;
	}
	const double fnh = std::min(std::abs(U) / std::sqrt(g * h), 0.7); // formula's range
	return 2.4 * volume / (L * L) * fnh * fnh / std::sqrt(1.0 - fnh * fnh);
}

namespace {

// Distance to shore and the direction toward it (unit, horizontal) at a point.
bool shore(const ocean::ObstacleField &f, double x, double z, double &dist, double &dx, double &dz) {
	const double e = std::max(0.5, f.cell_size());
	const ocean::ObstacleSample s = f.sample(x, z);
	if (s.distance > 1e3) {
		return false;
	}
	const double gx = f.sample(x + e, z).distance - f.sample(x - e, z).distance;
	const double gz = f.sample(x, z + e).distance - f.sample(x, z - e).distance;
	const double g = std::hypot(gx, gz);
	if (g < 1e-9) {
		return false;
	}
	dist = s.distance;
	dx = -gx / g; // distance grows away from shore: shore is down the gradient
	dz = -gz / g;
	return true;
}

} // namespace

void bank_forces(const ocean::ObstacleField &field, const BankInput &in, Vec3 &force, double &yaw_moment) {
	if (std::abs(in.speed) < 0.05) {
		return;
	}
	const double shallow = 1.0 + 3.0 * std::pow(std::min(in.draft / std::max(in.depth, in.draft), 1.0), 2.0);
	const double q = 0.5 * in.rho * in.speed * in.speed * in.length * in.draft * shallow;
	constexpr double KY = 0.02; // at a clearance of half a beam
	// Stations: bow (cushion, pushes off), midship and stern (suction, pull in).
	const double stations[3] = { 0.4, 0.0, -0.4 };
	const double weight[3] = { -0.5, 0.5, 1.0 };
	for (int i = 0; i < 3; ++i) {
		const Vec3 p = in.mid + in.fwd * (stations[i] * in.length);
		double d, sx, sz;
		if (!shore(field, p.x, p.z, d, sx, sz)) {
			continue;
		}
		const double side = sx * in.stbd.x + sz * in.stbd.z; // +1: shore to starboard
		if (std::abs(side) < 0.3) {
			continue; // shore ahead or astern, not a bank alongside
		}
		const double clearance = std::max(d - 0.5 * in.beam, 0.25 * in.beam);
		if (clearance > 4.0 * in.beam) {
			continue;
		}
		const double r = 0.5 * in.beam / clearance;
		const double y = KY * q * r * r * weight[i] / 3.0 * (side > 0.0 ? 1.0 : -1.0); // + toward a starboard bank
		force += in.stbd * y;
		yaw_moment += y * stations[i] * in.length; // starboard force ahead of midship: bow to starboard
	}
}

} // namespace marisim::physics
