#include "world.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

namespace {

Mat3 inverse_diagonal(const Mat3 &m) {
	return Mat3::diagonal(1.0 / m.m[0][0], 1.0 / m.m[1][1], 1.0 / m.m[2][2]);
}

} // namespace

Vec3 HullBody::angular_velocity() const {
	const Mat3 r = rotation();
	return r * (inverse_inertia_hull * (r.transposed() * state.angular_momentum));
}

World::World() = default;

void World::set_fixed_dt(double new_dt) {
	if (new_dt > 0.0) {
		dt = new_dt;
	}
}

int World::add_ocean_cascade(const ocean::CascadeParams &params, double time_offset) {
	const int index = waves.add_cascade(params);
	if (index >= 0) {
		time_offsets.push_back(time_offset);
		cascade_times.assign(time_offsets.size(), 0.0);
		for (size_t i = 0; i < time_offsets.size(); ++i) {
			cascade_times[i] = time_offsets[i] + time();
		}
		waves.evaluate(cascade_times);
	}
	return index;
}

double World::ocean_height(double x, double z) const {
	return waves.cascade_count() > 0 ? waves.height(x, z) : 0.0;
}

int World::add_hull_body(const HullMesh &hull, double mass, const Vec3 &com, const Vec3 &gyration, const Vec3 &position,
		double yaw) {
	HullBody b;
	b.hull = hull;
	b.mass = mass;
	b.centre_of_mass_hull = com;
	b.inertia_hull = Mat3::diagonal(mass * gyration.x * gyration.x, mass * gyration.y * gyration.y, mass * gyration.z * gyration.z);
	b.inverse_inertia_hull = inverse_diagonal(b.inertia_hull);
	Vec3 lo, hi;
	hull.bounds(lo, hi);
	b.hull_length = std::max(hi.z - lo.z, 1e-3);
	b.hull_area = std::max(hull.surface_area(), 1e-6);
	const double beam = std::max(hi.x - lo.x, 1e-3);
	b.wake.settings.stern_point_hull = { 0.5 * (lo.x + hi.x), lo.y, hi.z };
	b.wake.settings.start_width = 0.7 * beam;
	b.wake.settings.spread = 0.3 * beam;

	b.state.orientation = Quat::from_axis_angle({ 0, 1, 0 }, yaw);
	b.state.centre_of_mass = position + b.state.orientation.to_mat3() * com;
	b.previous = b.state;
	bodies.push_back(std::move(b));
	return int(bodies.size()) - 1;
}

void World::integrate(HullBody &b, const Vec3 &force, const Vec3 &torque) const {
	// Semi-implicit (symplectic) Euler: velocities first, then positions with the new ones.
	BodyState &s = b.state;
	s.velocity += force * (dt / b.mass);
	s.angular_momentum += torque * dt;
	s.centre_of_mass += s.velocity * dt;
	const Vec3 w = b.angular_velocity();
	const Quat dq{ 0.0, w.x, w.y, w.z };
	const Quat q = s.orientation;
	const Quat qdot = dq * q;
	s.orientation = Quat{ q.w + 0.5 * dt * qdot.w, q.x + 0.5 * dt * qdot.x, q.y + 0.5 * dt * qdot.y, q.z + 0.5 * dt * qdot.z }.normalized();
}

void World::step() {
	if (waves.cascade_count() > 0) {
		for (size_t i = 0; i < time_offsets.size(); ++i) {
			cascade_times[i] = time_offsets[i] + time();
		}
		waves.evaluate(cascade_times);
	}
	const FlatWater flat(0.0);
	const OceanSurface ocean_surface(waves);
	const WaterSurface &water = waves.cascade_count() > 0 ? static_cast<const WaterSurface &>(ocean_surface) : flat;

	for (HullBody &b : bodies) {
		b.previous = b.state;
		BodyKinematics k;
		k.centre_of_mass = b.state.centre_of_mass;
		k.rotation = b.rotation();
		k.hull_origin = b.hull_origin();
		k.velocity = b.state.velocity;
		k.angular_velocity = b.angular_velocity();
		k.mass = b.mass;
		k.hull_length = b.hull_length;
		k.hull_area = b.hull_area;
		compute_hydro_forces(b.hull, k, water, b.hydro, dt, b.workspace, b.last);

		const Vec3 gravity{ 0.0, -b.hydro.gravity * b.mass, 0.0 };
		const Vec3 f_ext = k.rotation * b.external_force_hull;
		const Vec3 r_ext = k.rotation * (b.external_point_hull - b.centre_of_mass_hull);
		integrate(b, b.last.force + gravity + f_ext, b.last.torque + cross(r_ext, f_ext));

		const Vec3 stern = b.hull_origin() + b.rotation() * b.wake.settings.stern_point_hull;
		b.wake.record(time() + dt, stern.x, stern.z, std::hypot(b.state.velocity.x, b.state.velocity.z));
	}
	++steps;
}

int World::advance(double elapsed, int max_steps) {
	accumulator += std::max(0.0, elapsed);
	int n = 0;
	while (accumulator >= dt && n < max_steps) {
		step();
		accumulator -= dt;
		++n;
	}
	if (n == max_steps && accumulator >= dt) {
		accumulator = std::fmod(accumulator, dt);
	}
	return n;
}

ocean::PressurePatch hull_pressure_patch(const HullBody &b, double cell) {
	ocean::PressurePatch p;
	const HydroWorkspace &ws = b.workspace;
	if (ws.world_vertices.empty() || ws.depth.size() != ws.world_vertices.size()) {
		return p;
	}
	// Cell bounds of the submerged part.
	double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
	for (size_t i = 0; i < ws.world_vertices.size(); ++i) {
		if (ws.depth[i] > 0.0) {
			x0 = std::min(x0, ws.world_vertices[i].x);
			x1 = std::max(x1, ws.world_vertices[i].x);
			z0 = std::min(z0, ws.world_vertices[i].z);
			z1 = std::max(z1, ws.world_vertices[i].z);
		}
	}
	if (x0 > x1) {
		return p; // out of the water
	}
	p.x0 = int64_t(std::floor(x0 / cell)) - 1;
	p.z0 = int64_t(std::floor(z0 / cell)) - 1;
	p.width = int(std::floor(x1 / cell) - p.x0) + 2;
	p.height = int(std::floor(z1 / cell) - p.z0) + 2;
	p.depth.assign(size_t(p.width) * p.height, 0.0f);

	const std::vector<int> &idx = b.hull.indices;
	for (size_t t = 0; t + 2 < idx.size(); t += 3) {
		const Vec3 &a = ws.world_vertices[idx[t]], &bb = ws.world_vertices[idx[t + 1]], &c = ws.world_vertices[idx[t + 2]];
		const double da = ws.depth[idx[t]], db = ws.depth[idx[t + 1]], dc = ws.depth[idx[t + 2]];
		if (da <= 0.0 && db <= 0.0 && dc <= 0.0) {
			continue;
		}
		// Barycentric rasterisation in the horizontal plane; near-vertical faces project to
		// slivers and are covered by the bottom anyway.
		const double det = (bb.x - a.x) * (c.z - a.z) - (c.x - a.x) * (bb.z - a.z);
		if (std::abs(det) < 1e-9) {
			continue;
		}
		const int64_t ci0 = int64_t(std::floor(std::min({ a.x, bb.x, c.x }) / cell)), ci1 = int64_t(std::floor(std::max({ a.x, bb.x, c.x }) / cell));
		const int64_t cj0 = int64_t(std::floor(std::min({ a.z, bb.z, c.z }) / cell)), cj1 = int64_t(std::floor(std::max({ a.z, bb.z, c.z }) / cell));
		for (int64_t cj = cj0; cj <= cj1; ++cj) {
			for (int64_t ci = ci0; ci <= ci1; ++ci) {
				const double px = (ci + 0.5) * cell, pz = (cj + 0.5) * cell;
				const double u = ((px - a.x) * (c.z - a.z) - (c.x - a.x) * (pz - a.z)) / det;
				const double v = ((bb.x - a.x) * (pz - a.z) - (px - a.x) * (bb.z - a.z)) / det;
				if (u < 0.0 || v < 0.0 || u + v > 1.0) {
					continue;
				}
				const double d = da + u * (db - da) + v * (dc - da);
				const int64_t i = ci - p.x0, j = cj - p.z0;
				if (d > 0.0 && i >= 0 && j >= 0 && i < p.width && j < p.height) {
					float &cellv = p.depth[size_t(j) * p.width + size_t(i)];
					cellv = std::max(cellv, float(d));
				}
			}
		}
	}
	return p;
}

double displaced_volume_at_draft(const HullMesh &hull, double draft, const HydroParams &params) {
	BodyKinematics k;
	k.rotation = Mat3();
	k.hull_origin = { 0.0, -draft, 0.0 };
	k.centre_of_mass = k.hull_origin;
	k.mass = 1.0;
	HydroParams p = params;
	p.slamming = false;
	HydroWorkspace ws;
	HydroResult r;
	compute_hydro_forces(hull, k, FlatWater(0.0), p, 0.0, ws, r);
	return r.hydrostatic_force.y / (p.water_density * p.gravity);
}

} // namespace marisim::physics
