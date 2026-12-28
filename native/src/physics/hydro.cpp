#include "hydro.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

namespace {

struct ClipVertex {
	Vec3 p; // relative to the centre of mass
	double d; // depth below the surface
};

// Exact pressure force and moment of one submerged (sub)triangle. The depth d is linear over
// the triangle, so with r measured from the centre of mass:
//   integral(d dA)     = A (d0 + d1 + d2) / 3
//   integral(r d dA)   = A/12 * (sum r_i d_i + (sum r_i)(sum d_i))
void add_pressure(const ClipVertex &a, const ClipVertex &b, const ClipVertex &c, const Vec3 &n, double rho_g,
		Vec3 &force, Vec3 &torque, double &area_sum, Vec3 &centroid_sum) {
	const double area = 0.5 * length(cross(b.p - a.p, c.p - a.p));
	if (area <= 0.0) {
		return;
	}
	const double sum_d = a.d + b.d + c.d;
	const Vec3 sum_r = a.p + b.p + c.p;
	const Vec3 first_moment = (a.p * a.d + b.p * b.d + c.p * c.d + sum_r * sum_d) * (area / 12.0);
	force += n * (-rho_g * area * sum_d / 3.0);
	torque += cross(first_moment, n) * (-rho_g);
	area_sum += area;
	centroid_sum += sum_r * (area / 3.0);
}

// ITTC-57 friction line, Reynolds number clamped away from its singularity at low speed.
double friction_coefficient(double reynolds) {
	const double lg = std::log10(std::max(reynolds, 1e5));
	return 0.075 / ((lg - 2.0) * (lg - 2.0));
}

} // namespace

void compute_hydro_forces(const HullMesh &hull, const BodyKinematics &body, const WaterSurface &water,
		const HydroParams &params, double dt, HydroWorkspace &ws, HydroResult &out) {
	const size_t nv = hull.vertices.size();
	const int nt = hull.triangle_count();
	ws.world_vertices.resize(nv);
	const bool rates = ws.has_previous && ws.depth.size() == nv && dt > 0.0;
	ws.previous_depth.swap(ws.depth);
	ws.depth.resize(nv);
	ws.pressure.assign(nv, 0.0);
	ws.rise.assign(nv, 0.0);
	if (ws.surface_cache.size() != 2 * nv) {
		ws.surface_cache.assign(2 * nv, 0.0);
	}
	if (ws.swept_rate.size() != size_t(nt)) {
		ws.swept_rate.assign(nt, 0.0);
		ws.has_previous = false;
	}

	for (size_t i = 0; i < nv; ++i) {
		const Vec3 w = body.hull_origin + body.rotation * hull.vertices[i];
		ws.world_vertices[i] = w;
		const double height = water.height(w.x, w.z, &ws.surface_cache[2 * i]);
		ws.depth[i] = height - w.y;
		if (ws.depth[i] > 0.0) {
			const ocean::WaterMotion m = water.below(w.x, w.z, ws.depth[i], height, &ws.surface_cache[2 * i]);
			ws.pressure[i] = m.head - w.y;
			ws.rise[i] = m.rise;
		}
	}

	out = HydroResult();
	const double rho = params.water_density;
	const double rho_g = rho * params.gravity;
	const double speed_cog = length(body.velocity);
	const double cf = friction_coefficient(speed_cog * body.hull_length / params.kinematic_viscosity);

	for (int t = 0; t < nt; ++t) {
		const int i0 = hull.indices[3 * t], i1 = hull.indices[3 * t + 1], i2 = hull.indices[3 * t + 2];
		const double d[3] = { ws.depth[i0], ws.depth[i1], ws.depth[i2] };
		const int submerged = (d[0] > 0.0) + (d[1] > 0.0) + (d[2] > 0.0);
		if (submerged == 0) {
			ws.swept_rate[t] = 0.0;
			continue;
		}
		const Vec3 p[3] = { ws.world_vertices[i0] - body.centre_of_mass, ws.world_vertices[i1] - body.centre_of_mass,
			ws.world_vertices[i2] - body.centre_of_mass };
		const Vec3 n2 = cross(p[1] - p[0], p[2] - p[0]);
		const double full_area = 0.5 * length(n2);
		if (full_area <= 0.0) {
			continue;
		}
		const Vec3 n = n2 / (2.0 * full_area);

		// Clip the triangle to its submerged part (d >= 0): a polygon of up to 4 vertices.
		ClipVertex poly[4];
		int count = 0;
		Vec3 wl[2];
		int wl_count = 0;
		for (int k = 0; k < 3; ++k) {
			const int k1 = (k + 1) % 3;
			if (d[k] > 0.0) {
				poly[count++] = { p[k], ws.pressure[hull.indices[3 * t + k]] };
			}
			if ((d[k] > 0.0) != (d[k1] > 0.0)) {
				const double s = d[k] / (d[k] - d[k1]);
				const Vec3 q = p[k] + (p[k1] - p[k]) * s;
				poly[count++] = { q, 0.0 };
				if (wl_count < 2) {
					wl[wl_count++] = q;
				}
			}
		}

		Vec3 f_h, tau_h, centroid_sum;
		double area = 0.0;
		for (int k = 1; k + 1 < count; ++k) {
			add_pressure(poly[0], poly[k], poly[k + 1], n, rho_g, f_h, tau_h, area, centroid_sum);
		}
		out.hydrostatic_force += f_h;
		out.hydrostatic_torque += tau_h;
		if (wl_count == 2) {
			const double rate = rates ? ((d[0] - ws.previous_depth[i0]) + (d[1] - ws.previous_depth[i1]) + (d[2] - ws.previous_depth[i2])) / (3.0 * dt) : 0.0;
			out.waterline.push_back({ wl[0] + body.centre_of_mass, wl[1] + body.centre_of_mass, n, rate });
		}
		if (area <= 0.0) {
			ws.swept_rate[t] = 0.0;
			continue;
		}
		out.wetted_area += area;

		// Velocity-dependent forces act at the centroid of the submerged part.
		const Vec3 r = centroid_sum / area;
		Vec3 v = body.velocity + cross(body.angular_velocity, r);
		if (!params.planar_motion_drag) {
			v -= Vec3{ body.velocity.x, 0.0, body.velocity.z } + cross(Vec3{ 0.0, body.angular_velocity.y, 0.0 }, r);
		}
		v.y -= (ws.rise[i0] + ws.rise[i1] + ws.rise[i2]) / submerged; // mean over the wet corners
		const double speed = length(v);
		Vec3 f;
		if (speed > 1e-9) {
			const double cos_theta = dot(v, n) / speed;
			const double s = speed / params.reference_speed;
			if (cos_theta > 0.0) {
				const double c = params.pressure_drag_linear * s + params.pressure_drag_quadratic * s * s;
				f += n * (-c * area * std::pow(cos_theta, params.pressure_drag_falloff));
			} else {
				const double c = params.suction_drag_linear * s + params.suction_drag_quadratic * s * s;
				f += n * (c * area * std::pow(-cos_theta, params.suction_drag_falloff));
			}

			if (params.viscous_drag) {
				const Vec3 v_t = v - n * dot(v, n);
				const double vt = length(v_t);
				if (vt > 1e-9) {
					f += v_t * (-0.5 * rho * cf * area * speed * speed / vt);
				}
			}
		}

		// Slamming: growth rate of the swept submerged volume (area * normal speed into water).
		const double vn = std::max(0.0, dot(v, n));
		const double swept = area * vn;
		if (params.slamming && ws.has_previous && dt > 0.0 && vn > 0.0) {
			const double gamma = (swept - ws.swept_rate[t]) / (full_area * dt);
			if (gamma > 0.0) {
				const double k = std::pow(std::min(1.0, gamma / params.slam_reference_accel), params.slam_power);
				// Force that would stop this face's share of the hull's momentum in one step.
				const double stop = body.mass * vn * (area / body.hull_area) / dt;
				f += n * (-k * stop);
			}
		}
		ws.swept_rate[t] = swept;

		out.force += f;
		out.torque += cross(r, f);
	}
	ws.has_previous = true;
	out.force += out.hydrostatic_force;
	out.torque += out.hydrostatic_torque;
}

} // namespace marisim::physics
