#include "turbulence_source.h"

#include "world.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

namespace {

// A source shape: capsule a-b in the horizontal plane with a weight falling to 0 at `radius`.
struct Capsule {
	double ax, az, bx, bz, radius;
	float foam, bubbles, relax, ux, uz;
};

void merge(float *d, float w, float foam, float bubbles, float relax, float ux, float uz) {
	d[0] = std::max(d[0], w * foam);
	d[1] = std::max(d[1], w * bubbles);
	if (w * relax > d[2]) {
		d[2] = w * relax;
		d[3] = ux;
		d[4] = uz;
	}
}

} // namespace

double propeller_jet_speed(double thrust, double diameter, double va, double rho) {
	if (thrust <= 0.0 || diameter <= 0.0) {
		return 0.0;
	}
	const double area = M_PI * diameter * diameter / 4.0;
	return std::sqrt(va * va + 2.0 * thrust / (rho * area)) - va;
}

ocean::TurbulencePatch hull_turbulence_patch(const HullBody &b, double cell, const ocean::PressurePatch &footprint) {
	ocean::TurbulencePatch out;
	const TurbulenceSourceSettings &st = b.turbulence;
	const Vec3 com = b.state.centre_of_mass;
	const Vec3 vel = b.state.velocity;
	const Vec3 omega = b.angular_velocity();
	auto point_velocity = [&](const Vec3 &p) { return vel + cross(omega, p - com); };
	const double ref2 = st.reference_speed * st.reference_speed;

	std::vector<Capsule> caps;
	double surface_y = 0.0;
	for (const WaterlineSegment &s : b.last.waterline) {
		surface_y += 0.5 * (s.a.y + s.b.y);
		const Vec3 m = (s.a + s.b) * 0.5;
		const Vec3 v = point_velocity(m);
		const double vn = dot(v, s.normal);
		const Vec3 vt = v - s.normal * vn;
		const double vt2 = vt.x * vt.x + vt.z * vt.z;
		const double foam = (st.bow_foam * std::max(0.0, vn) * std::max(0.0, vn) + st.stern_foam * std::min(0.0, vn) * std::min(0.0, vn) +
									st.side_foam * vt2) /
				ref2;
		if (foam <= 1e-6) {
			continue;
		}
		caps.push_back({ s.a.x, s.a.z, s.b.x, s.b.z, st.waterline_radius, float(foam), float(foam), 0.0f, 0.0f, 0.0f });
	}
	if (!b.last.waterline.empty()) {
		surface_y /= double(b.last.waterline.size());
	}

	// Propeller: MMG thrust when the body has propulsion, else the external force (a test
	// thruster) stands in for it.
	const Mat3 r = b.rotation();
	const bool mmg = b.propulsion.enabled;
	const auto wash = [&](const Vec3 &f, const Vec3 &point_hull, double diameter) {
		const double fh = std::hypot(f.x, f.z);
		if (fh <= 1.0 || b.last.waterline.empty()) {
			return;
		}
		if (st.prop_diameter > 0.0) {
			diameter = st.prop_diameter;
		}
		const Vec3 p = b.hull_origin() + r * point_hull;
		const double jx = -f.x / fh, jz = -f.z / fh; // the jet goes against the thrust
		const double va = std::max(0.0, -(vel.x * jx + vel.z * jz)) * (1.0 - st.wake_fraction);
		const double jet = propeller_jet_speed(fh, diameter, va, st.water_density);
		// A deep propeller churns the surface less.
		const double submergence = std::max(0.0, surface_y - p.y - diameter);
		const double foam = st.prop_foam * std::min(2.0, jet / st.reference_speed) * std::exp(-submergence / diameter);
		caps.push_back({ p.x, p.z, p.x + jx * 4.0 * diameter, p.z + jz * 4.0 * diameter, 0.6 * diameter, float(foam), float(1.5 * foam),
				float(st.prop_relax), float(0.6 * jet * jx), float(0.6 * jet * jz) });
	};
	const double mmg_diameter = b.propulsion.coefficients.prop_diameter * b.hull_length;
	if (!mmg) {
		wash(r * b.external_force_hull, b.external_point_hull, 0.35 * b.hull_depth);
	} else if (b.propulsion.shafts.empty()) {
		wash(r * Vec3{ 0.0, 0.0, -b.propulsion.last.thrust }, propeller_point_hull(b), mmg_diameter);
	} else {
		for (const Shaft &s : b.propulsion.shafts) {
			wash(r * Vec3{ 0.0, 0.0, -s.thrust }, s.position_hull, s.diameter > 0.0 ? s.diameter : mmg_diameter);
		}
	}

	// Patch bounds: capsules and the footprint.
	double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
	for (const Capsule &c : caps) {
		x0 = std::min({ x0, c.ax - c.radius, c.bx - c.radius });
		x1 = std::max({ x1, c.ax + c.radius, c.bx + c.radius });
		z0 = std::min({ z0, c.az - c.radius, c.bz - c.radius });
		z1 = std::max({ z1, c.az + c.radius, c.bz + c.radius });
	}
	const bool has_footprint = footprint.width > 0 && footprint.height > 0;
	if (has_footprint) {
		x0 = std::min(x0, footprint.x0 * cell);
		z0 = std::min(z0, footprint.z0 * cell);
		x1 = std::max(x1, (footprint.x0 + footprint.width) * cell);
		z1 = std::max(z1, (footprint.z0 + footprint.height) * cell);
	}
	if (x0 > x1) {
		return out;
	}
	out.x0 = int64_t(std::floor(x0 / cell));
	out.z0 = int64_t(std::floor(z0 / cell));
	out.width = int(std::floor(x1 / cell) - out.x0) + 1;
	out.height = int(std::floor(z1 / cell) - out.z0) + 1;
	constexpr int S = ocean::TurbulencePatch::STRIDE;
	out.data.assign(size_t(out.width) * out.height * S, 0.0f);

	if (has_footprint) {
		for (int j = 0; j < footprint.height; ++j) {
			for (int i = 0; i < footprint.width; ++i) {
				const float d = footprint.depth[size_t(j) * footprint.width + i];
				if (d <= 0.0f) {
					continue;
				}
				const int64_t gi = footprint.x0 + i - out.x0, gj = footprint.z0 + j - out.z0;
				const Vec3 c{ (footprint.x0 + i + 0.5) * cell, com.y, (footprint.z0 + j + 0.5) * cell };
				const Vec3 v = point_velocity(c) * st.wake_fraction;
				merge(&out.data[(size_t(gj) * out.width + size_t(gi)) * S], std::min(1.0f, d / 0.5f), 0.0f, 0.0f, float(st.footprint_relax),
						float(v.x), float(v.z));
			}
		}
	}
	for (const Capsule &c : caps) {
		const int i0 = std::max(0, int(std::floor((std::min(c.ax, c.bx) - c.radius) / cell) - out.x0));
		const int i1 = std::min(out.width - 1, int(std::floor((std::max(c.ax, c.bx) + c.radius) / cell) - out.x0));
		const int j0 = std::max(0, int(std::floor((std::min(c.az, c.bz) - c.radius) / cell) - out.z0));
		const int j1 = std::min(out.height - 1, int(std::floor((std::max(c.az, c.bz) + c.radius) / cell) - out.z0));
		const double ex = c.bx - c.ax, ez = c.bz - c.az, len2 = ex * ex + ez * ez;
		for (int j = j0; j <= j1; ++j) {
			for (int i = i0; i <= i1; ++i) {
				const double px = (out.x0 + i + 0.5) * cell - c.ax, pz = (out.z0 + j + 0.5) * cell - c.az;
				const double t = len2 > 0.0 ? std::clamp((px * ex + pz * ez) / len2, 0.0, 1.0) : 0.0;
				const double d = std::hypot(px - t * ex, pz - t * ez);
				if (d >= c.radius) {
					continue;
				}
				const double w = (1.0 - d / c.radius) * (1.0 - d / c.radius);
				merge(&out.data[(size_t(j) * out.width + size_t(i)) * S], float(w), c.foam, c.bubbles, c.relax, c.ux, c.uz);
			}
		}
	}
	return out;
}

} // namespace marisim::physics
