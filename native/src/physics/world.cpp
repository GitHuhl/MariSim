#include "world.h"

#include "shallow.h"
#include "wave_drift.h"

#include <chrono>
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
	ocean::WaveField::Settings s = waves.get_settings();
	s.below_surface = true; // hulls feel the waves at depth
	waves.set_settings(s);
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

void World::clear_ocean_cascades() {
	waves.clear();
	time_offsets.clear();
	cascade_times.clear();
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
	b.hull_depth = std::max(hi.y - lo.y, 1e-3);
	b.hull_beam = std::max(hi.x - lo.x, 1e-3);
	b.bow_point_hull = { 0.5 * (lo.x + hi.x), lo.y, lo.z };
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

// Horizontal hull axes (unit, world): forward (bow, hull -z) and starboard (hull +x).
static void horizontal_axes(const Mat3 &r, Vec3 &fwd, Vec3 &stbd) {
	const Vec3 f = r * Vec3{ 0.0, 0.0, -1.0 };
	const double fh = std::hypot(f.x, f.z);
	fwd = fh > 1e-12 ? Vec3{ f.x / fh, 0.0, f.z / fh } : Vec3{ 0.0, 0.0, -1.0 };
	stbd = Vec3{ -fwd.z, 0.0, fwd.x };
}

void World::integrate(HullBody &b, const Vec3 &force, const Vec3 &torque) const {
	// Semi-implicit (symplectic) Euler: velocities first, then positions with the new ones.
	BodyState &s = b.state;
	const Propulsion &p = b.propulsion;
	Vec3 momentum_h; // with added mass (MMG): horizontal momentum, kept across the rotation
	if (p.enabled) {
		Vec3 f, st;
		horizontal_axes(b.rotation(), f, st);
		momentum_h = f * ((b.mass + p.added_surge) * dot(s.velocity, f)) + st * ((b.mass + p.added_sway) * dot(s.velocity, st));
		momentum_h += Vec3{ force.x, 0.0, force.z } * dt;
		s.velocity.y += force.y * (dt / (b.mass + p.added_heave));
	} else {
		s.velocity += force * (dt / b.mass);
	}
	s.angular_momentum += torque * dt;
	const Vec3 w = b.angular_velocity();
	const Quat dq{ 0.0, w.x, w.y, w.z };
	const Quat q = s.orientation;
	const Quat qdot = dq * q;
	s.orientation = Quat{ q.w + 0.5 * dt * qdot.w, q.x + 0.5 * dt * qdot.x, q.y + 0.5 * dt * qdot.y, q.z + 0.5 * dt * qdot.z }.normalized();
	if (p.enabled) {
		// Velocity from the momentum on the new axes: this is where the MMG coupling terms
		// (m + m_y) v r and (m + m_x) u r come from.
		Vec3 f, st;
		horizontal_axes(b.rotation(), f, st);
		const Vec3 vh = f * (dot(momentum_h, f) / (b.mass + p.added_surge)) + st * (dot(momentum_h, st) / (b.mass + p.added_sway));
		s.velocity.x = vh.x;
		s.velocity.z = vh.z;
	}
	s.centre_of_mass += s.velocity * dt;
}

void World::weather_forces(HullBody &b, const BodyKinematics &k, Vec3 &force, Vec3 &torque) {
	Vec3 fwd, stbd;
	horizontal_axes(k.rotation, fwd, stbd);
	// Wind: drag on the windage from the wind relative to the moving ship, at the centre of the
	// lateral area (so she heels, and weathervanes when the superstructure is aft). Isherwood-
	// level coefficients: 0.7 head-on, 0.9 abeam.
	b.wind_force = {};
	const Vec3 air = wind_at(k.centre_of_mass, time());
	const Vec3 rel{ air.x - k.velocity.x, 0.0, air.z - k.velocity.z };
	const double vr = std::hypot(rel.x, rel.z);
	if (vr > 1e-3 && b.wind_lateral_area > 0.0) {
		const double q = 0.5 * air_density * vr;
		const double along = dot(rel, fwd), across = dot(rel, stbd);
		b.wind_force = fwd * (q * 0.7 * b.wind_frontal_area * along) + stbd * (q * 0.9 * b.wind_lateral_area * across);
		const Vec3 at = k.hull_origin + k.rotation * b.wind_centre_hull;
		force += b.wind_force;
		torque += cross(at - k.centre_of_mass, b.wind_force);
	}
	// Mean push of the waves her side throws back.
	WaveDriftInput in;
	in.hs = wave_hs;
	in.direction = wave_direction;
	in.bands = &waves.bands();
	in.waterline = &b.last.waterline;
	in.forward = fwd;
	in.length = b.hull_length;
	in.beam = b.hull_beam;
	in.draft = b.propulsion.draft;
	in.rho_g = b.hydro.water_density * b.hydro.gravity;
	in.centre_of_mass = k.centre_of_mass;
	Vec3 drift_torque;
	wave_drift_force(in, b.drift_force, drift_torque);
	force += b.drift_force;
	torque += drift_torque;
}

void World::harbour_forces(int index, const BodyKinematics &k, Vec3 &force, Vec3 &torque) {
	HullBody &b = bodies[index];
	auto point_velocity = [&](const Vec3 &p) { return k.velocity + cross(k.angular_velocity, p - k.centre_of_mass); };
	for (MooringLine &l : lines) {
		if (l.body != index || l.parted) {
			continue;
		}
		if (l.winch_target >= 0.0) {
			l.rest_length += std::clamp(l.winch_target - l.rest_length, -l.winch_rate * dt, l.winch_rate * dt);
		}
		const Vec3 f = k.hull_origin + k.rotation * l.fairlead_hull;
		const Vec3 d = l.bollard - f;
		l.length = length(d);
		l.tension = 0.0;
		if (l.length > l.rest_length && l.length > 1e-9) {
			const Vec3 u = d / l.length;
			const double stretch_rate = -dot(point_velocity(f), u); // dL/dt with the bollard fixed
			l.tension = std::max(0.0, l.stiffness * (l.length - l.rest_length) + l.damping * stretch_rate);
			if (l.tension > l.breaking_load) {
				l.parted = true;
				l.tension = 0.0;
				continue;
			}
			force += u * l.tension;
			torque += cross(f - k.centre_of_mass, u * l.tension);
		}
	}
	for (Tug &t : tugs) {
		if (t.body != index) {
			continue;
		}
		const double target = std::clamp(t.command, 0.0, 1.0) * t.max_force;
		if (t.force < 0.02 * t.max_force) {
			// Not pushing yet: the tug takes up position for the ordered direction first.
			t.direction = t.command_direction;
		}
		t.force += std::clamp(target - t.force, -t.force_rate * dt, t.force_rate * dt);
		const double turn = std::remainder(t.command_direction - t.direction, 2.0 * M_PI);
		t.direction += std::clamp(turn, -t.turn_rate * dt, t.turn_rate * dt);
		const Vec3 f{ std::cos(t.direction) * t.force, 0.0, std::sin(t.direction) * t.force };
		const Vec3 p = k.hull_origin + k.rotation * t.point_hull;
		force += f;
		torque += cross(p - k.centre_of_mass, f);
	}
	if (contacts && obstacles != nullptr && obstacles->finalized()) {
		const std::vector<Vec3> &verts = b.workspace.world_vertices;
		std::vector<Vec3> vel(verts.size());
		for (size_t i = 0; i < verts.size(); ++i) {
			vel[i] = point_velocity(verts[i]);
		}
		last_penetration = std::max(last_penetration,
				contact_forces(*obstacles, contact, verts, vel, k.centre_of_mass, b.mass, force, torque));
	}
}

namespace {

// Bow thrusters, pods and outboards give about 150 N of thrust per kW at full power.
constexpr double THRUSTER_WATTS_PER_NEWTON = 6.5;

// Sum over the propellers, each of its own diameter, of the power it takes at the revolutions
// `rpm_of` gives for it (null: the one unplaced propeller) and the ship's speed `u`.
template <typename F>
double propeller_power(const HullBody &b, double u, F rpm_of) {
	const Propulsion &p = b.propulsion;
	if (!p.enabled) {
		return 0.0;
	}
	if (p.shafts.empty()) {
		return shaft_power(p.coefficients, u, rpm_of(nullptr), b.hull_length, b.hydro.water_density);
	}
	double power = 0.0;
	MmgCoefficients own = p.coefficients;
	for (const Shaft &s : p.shafts) {
		own.prop_diameter = s.diameter > 0.0 ? s.diameter / b.hull_length : p.coefficients.prop_diameter;
		power += shaft_power(own, u, rpm_of(&s), b.hull_length, b.hydro.water_density);
	}
	return power;
}

} // namespace

double engine_power(const HullBody &b) {
	double power = propeller_power(b, b.propulsion.u, [&](const Shaft *s) { return s != nullptr ? s->rpm : b.propulsion.rpm; });
	for (const Thruster &t : b.thrusters) {
		power += THRUSTER_WATTS_PER_NEWTON * t.max_thrust * std::pow(std::abs(t.level), 1.5);
	}
	return power;
}

double full_engine_power(const HullBody &b) {
	double power = propeller_power(b, 0.0, [&](const Shaft *) { return b.propulsion.max_rpm; });
	for (const Thruster &t : b.thrusters) {
		power += THRUSTER_WATTS_PER_NEWTON * t.max_thrust;
	}
	return power;
}

// Froude scaling of KVLCC2's service rpm (1.78 rps at L = 320 m): n ~ 1 / sqrt(L).
static double default_max_rpm(double length) {
	return 1.1 * 1.78 * 60.0 * std::sqrt(320.0 / length);
}

Vec3 propeller_point_hull(const HullBody &b) {
	const double mid = b.bow_point_hull.z + 0.5 * b.hull_length;
	const double diameter = b.propulsion.coefficients.prop_diameter * b.hull_length;
	return { b.bow_point_hull.x, b.bow_point_hull.y + 0.6 * diameter, mid - b.propulsion.coefficients.xP * b.hull_length };
}

double matching_max_rpm(const HullBody &b, const std::vector<double> &diameters) {
	const double L = b.hull_length, rho = b.hydro.water_density;
	MmgCoefficients one = b.propulsion.coefficients;
	one.prop_diameter = MmgCoefficients().prop_diameter;
	const double rpm_one = default_max_rpm(L);
	const double drag = 0.5 * rho * L * b.propulsion.draft * one.R0;
	// Her speed with the one propeller: where its thrust meets the hull's resistance.
	double lo = 0.0, hi = 50.0;
	for (int k = 0; k < 60; ++k) {
		const double u = 0.5 * (lo + hi);
		((1.0 - one.tP) * shaft_thrust(one, u, rpm_one, L, rho) > drag * u * u ? lo : hi) = u;
	}
	const double u = 0.5 * (lo + hi), wanted = shaft_thrust(one, u, rpm_one, L, rho);
	lo = 0.0;
	hi = 20000.0;
	for (int k = 0; k < 60; ++k) {
		const double rpm = 0.5 * (lo + hi);
		double total = 0.0;
		for (double d : diameters) {
			MmgCoefficients own = one;
			own.prop_diameter = d / L;
			total += shaft_thrust(own, u, rpm, L, rho);
		}
		(total < wanted ? lo : hi) = rpm;
	}
	return 0.5 * (lo + hi);
}

std::vector<RudderFlow> rudder_flows(const HullBody &b) {
	const Propulsion &p = b.propulsion;
	std::vector<RudderFlow> out;
	const double diameter = p.coefficients.prop_diameter * b.hull_length;
	if (p.rudders.empty()) {
		for (const Shaft &s : p.shafts) {
			out.push_back({ 1.0 / double(p.shafts.size()), s.rpm, s.diameter > 0.0 ? s.diameter : diameter });
		}
		return out;
	}
	std::vector<Shaft> shafts = p.shafts;
	if (shafts.empty() && p.max_rpm > 0.0) {
		Shaft one;
		one.position_hull = propeller_point_hull(b);
		one.position_hull.z = b.bow_point_hull.z; // wherever it is, it's ahead of the rudders
		one.rpm = p.rpm;
		shafts.push_back(one);
	}
	double total = 0.0;
	for (const Rudder &r : p.rudders) {
		total += r.area;
	}
	for (const Rudder &r : p.rudders) {
		RudderFlow flow;
		flow.share = r.area / total;
		double nearest = 1e9;
		for (const Shaft &s : shafts) {
			const double d = s.diameter > 0.0 ? s.diameter : diameter;
			const double aside = std::abs(s.position_hull.x - r.position_hull.x);
			if (s.position_hull.z < r.position_hull.z && aside < 0.5 * d && aside < nearest) {
				nearest = aside;
				flow.rpm = s.rpm;
				flow.diameter = d;
			}
		}
		out.push_back(flow);
	}
	return out;
}

double outboard_thrust(const HullBody &b) {
	const double L = b.hull_length;
	const double u = 0.4 * std::sqrt(b.hydro.gravity * L);
	const double resistance = 0.5 * b.hydro.water_density * L * b.propulsion.draft * b.propulsion.coefficients.R0 * u * u;
	Thruster t; // what's left of a drive's thrust at that speed
	t.type = Thruster::AZIMUTH;
	t.max_thrust = t.level = t.command = 1.0;
	return resistance / length(thruster_force(t, 0.0, { 0, 0, -1 }, { 1, 0, 0 }, u));
}

void World::estimate_mmg(int i, double draft) {
	HullBody &b = bodies[i];
	const double volume = b.mass / b.hydro.water_density;
	const double cb = std::clamp(volume / (b.hull_length * b.hull_beam * draft), 0.35, 0.9);
	const MmgCoefficients keep = b.propulsion.coefficients;
	b.propulsion.coefficients = mmg_estimate(b.hull_length, b.hull_beam, draft, cb);
	// Propeller and rudder geometry stay as set.
	b.propulsion.coefficients.prop_diameter = keep.prop_diameter;
	b.propulsion.coefficients.rudder_area = keep.rudder_area;
}

void World::enable_mmg(int i, double draft, double max_rpm) {
	HullBody &b = bodies[i];
	Propulsion &p = b.propulsion;
	p.enabled = true;
	p.draft = draft;
	p.max_rpm = max_rpm > 0.0 ? max_rpm : default_max_rpm(b.hull_length);
	p.rpm_rate = p.max_rpm / 15.0;
	mmg_added_mass(p.coefficients, b.hull_length, draft, b.hydro.water_density, p.added_surge, p.added_sway, p.added_yaw);
	b.inertia_hull.m[1][1] += p.added_yaw;
	p.added_heave = b.mass;
	p.added_pitch = b.inertia_hull.m[0][0];
	p.added_roll = 0.2 * b.inertia_hull.m[2][2];
	b.inertia_hull.m[0][0] += p.added_pitch;
	b.inertia_hull.m[2][2] += p.added_roll;
	// Windage, unless set: hull side above the design waterline plus a superstructure aft.
	if (b.wind_lateral_area <= 0.0) {
		const double freeboard = std::max(0.5, b.hull_depth - draft);
		b.wind_lateral_area = b.hull_length * freeboard * 1.4;
		b.wind_frontal_area = b.hull_beam * freeboard * 1.8;
		b.wind_centre_hull = { b.bow_point_hull.x, b.bow_point_hull.y + draft + 0.7 * freeboard, b.bow_point_hull.z + 0.6 * b.hull_length };
	}
	b.inverse_inertia_hull = inverse_diagonal(b.inertia_hull);
	b.hydro.planar_motion_drag = false;
}

void World::step() {
	alpha = 1.0;
	waves.set_shore(obstacles);
	if (waves.cascade_count() > 0) {
		for (size_t i = 0; i < time_offsets.size(); ++i) {
			cascade_times[i] = time_offsets[i] + time();
		}
		waves.evaluate(cascade_times);
	}
	last_penetration = 0.0;
	const FlatWater flat(0.0);
	const OceanSurface ocean_surface(waves);
	const WaterSurface &water = waves.cascade_count() > 0 ? static_cast<const WaterSurface &>(ocean_surface) : flat;

	int outlets = 0;
	for (const HullBody &b : bodies) {
		outlets += int(b.smoke_outlets.size());
	}
	for (HullBody &b : bodies) {
		b.previous = b.state;
		apply_orders(b);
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
		Vec3 force = b.last.force + gravity + f_ext;
		Vec3 torque = b.last.torque + cross(r_ext, f_ext);
		if (b.propulsion.enabled) {
			Propulsion &p = b.propulsion;
			if (!p.shafts.empty()) {
				double sum = 0.0;
				for (Shaft &s : p.shafts) {
					s.rpm += std::clamp(s.rpm_target - s.rpm, -p.rpm_rate * dt, p.rpm_rate * dt);
					sum += s.rpm;
				}
				p.rpm = sum / double(p.shafts.size()); // the hull sees the mean slipstream
			} else {
				p.rpm += std::clamp(p.rpm_target - p.rpm, -p.rpm_rate * dt, p.rpm_rate * dt);
			}
			p.rudder += std::clamp(p.rudder_target - p.rudder, -p.rudder_rate * dt, p.rudder_rate * dt);
			Vec3 fwd, stbd;
			horizontal_axes(k.rotation, fwd, stbd);
			// Midship, at half draft: where the hull's lateral force acts (with the centre of
			// gravity above it, ships heel outward in a turn).
			const Vec3 mid_hull{ b.bow_point_hull.x, b.bow_point_hull.y + 0.5 * p.draft, b.bow_point_hull.z + 0.5 * b.hull_length };
			const Vec3 mid = k.hull_origin + k.rotation * mid_hull;
			const Vec3 vm = k.velocity + cross(k.angular_velocity, mid - k.centre_of_mass);
			// Restricted water: depth under the ship, then hull forces, squat and banks.
			const double volume = b.mass / b.hydro.water_density;
			const double cb = std::clamp(volume / (b.hull_length * b.hull_beam * p.draft), 0.35, 0.9);
			p.depth = 1e4;
			if (obstacles != nullptr && obstacles->finalized()) {
				const double h = obstacles->sample(mid.x, mid.z).depth;
				p.depth = h > 0.0 ? h : 0.01;
			}
			MmgCoefficients cs = p.coefficients;
			const ShallowFactors sf = shallow_factors(p.depth, p.draft, b.hull_beam, cb);
			cs.Yv *= sf.sway;
			cs.Nv *= sf.sway;
			cs.Yvvv *= sf.sway;
			cs.Nvvv *= sf.sway;
			cs.Yr *= sf.yaw;
			cs.Nr *= sf.yaw;
			cs.Yrrr *= sf.yaw;
			cs.Nrrr *= sf.yaw;
			cs.R0 *= sf.resistance;
			MmgInput in;
			in.u = dot(vm, fwd);
			in.v = dot(vm, stbd);
			in.r = -k.angular_velocity.y; // bow to starboard
			in.rpm = p.rpm;
			in.rudder = p.rudder;
			in.rudders = rudder_flows(b);
			in.length = b.hull_length;
			in.draft = p.draft;
			in.rho = b.hydro.water_density;
			p.last = mmg_forces(cs, in);
			p.u = in.u;
			p.v = in.v;
			p.r = in.r;
			const Vec3 f_mmg = fwd * p.last.X + stbd * p.last.Y;
			force += f_mmg;
			torque += cross(mid - k.centre_of_mass, f_mmg) + Vec3{ 0.0, -p.last.N, 0.0 };
			if (!p.shafts.empty()) {
				// Replace the mean propeller's thrust by each shaft's, at the shaft.
				const double tp = cs.tP;
				force -= fwd * ((1.0 - tp) * p.last.thrust);
				torque -= cross(mid - k.centre_of_mass, fwd * ((1.0 - tp) * p.last.thrust));
				double total = 0.0;
				for (Shaft &s : p.shafts) {
					MmgCoefficients own = cs;
					if (s.diameter > 0.0) {
						own.prop_diameter = s.diameter / b.hull_length;
					}
					s.thrust = shaft_thrust(own, in.u, s.rpm, b.hull_length, in.rho);
					const Vec3 f = fwd * ((1.0 - tp) * s.thrust);
					const Vec3 at = mid + stbd * (s.position_hull.x - b.bow_point_hull.x);
					force += f;
					torque += cross(at - k.centre_of_mass, f);
					total += s.thrust;
				}
				p.last.thrust = total;
			}

			// Squat: the hull is drawn down by the pressure drop under it (ICORELS mean
			// sinkage, as a force the hydrostatics balance at that sinkage), trimming by the
			// stern for fine hulls and by the bow for full ones.
			p.squat = squat(volume, b.hull_length, std::abs(in.u), p.depth, b.hydro.gravity);
			if (p.squat > 0.0) {
				const double awp = b.hull_length * b.hull_beam * (1.0 + 2.0 * cb) / 3.0;
				const Vec3 f_sq{ 0.0, -b.hydro.water_density * b.hydro.gravity * awp * p.squat, 0.0 };
				const Vec3 at = mid + fwd * ((cb < 0.7 ? -0.1 : 0.1) * b.hull_length);
				force += f_sq;
				torque += cross(at - k.centre_of_mass, f_sq);
			}
			// Banks: suction toward a quay or channel edge, bow pushed off.
			p.bank_force = 0.0;
			if (obstacles != nullptr && obstacles->finalized()) {
				BankInput bi;
				bi.mid = mid;
				bi.fwd = fwd;
				bi.stbd = stbd;
				bi.length = b.hull_length;
				bi.beam = b.hull_beam;
				bi.draft = p.draft;
				bi.speed = in.u;
				bi.depth = p.depth;
				bi.rho = b.hydro.water_density;
				Vec3 fb;
				double nb = 0.0;
				bank_forces(*obstacles, bi, fb, nb);
				force += fb;
				torque += cross(mid - k.centre_of_mass, fb) + Vec3{ 0.0, -nb, 0.0 };
				p.bank_force = dot(fb, stbd);
			}
		}
		if (!b.thrusters.empty()) {
			Vec3 fwd, stbd;
			horizontal_axes(k.rotation, fwd, stbd);
			const double u = dot(k.velocity, fwd);
			for (Thruster &t : b.thrusters) {
				const Vec3 f = thruster_force(t, dt, fwd, stbd, u);
				const Vec3 at = k.hull_origin + k.rotation * t.position_hull;
				force += f;
				torque += cross(at - k.centre_of_mass, f);
			}
		}
		if (b.propulsion.enabled) {
			weather_forces(b, k, force, torque);
		}
		harbour_forces(int(&b - bodies.data()), k, force, torque);
		integrate(b, force, torque);

		const Vec3 stern = b.hull_origin() + b.rotation() * b.wake.settings.stern_point_hull;
		b.wake.record(time() + dt, stern.x, stern.z, std::hypot(b.state.velocity.x, b.state.velocity.z));
		spray_field.wind = wind_at(k.centre_of_mass, time());
		spray_field.emit(b.spray, b.last.waterline, k.centre_of_mass, k.velocity, k.angular_velocity, time() + dt, dt, b.spray_accumulator);
		if (!b.smoke_outlets.empty()) {
			smoke_field.emit(b.smoke, b.smoke_outlets, engine_power(b), full_engine_power(b), b.hull_origin(), b.rotation(), b.state.centre_of_mass,
					b.state.velocity, b.angular_velocity(), wind_at(b.state.centre_of_mass, time()), time() + dt, dt, outlets, b.smoke_accumulator);
		}
	}
	spray_field.expire(time() + dt);
	smoke_field.expire(time() + dt);

	// Far-field wave particles, on their own fixed interval (whole steps).
	const int64_t every = std::max<int64_t>(1, int64_t(std::llround(far_wave_interval / dt)));
	if ((steps + 1) % every == 0) {
		const double t = time() + dt;
		for (const HullBody &b : bodies) {
			if (b.far_waves) {
				particles.emit_kelvin(kelvin_source(b), t, double(every) * dt);
			}
		}
		particles.update(t, obstacles);
	}
	++steps;
}

ocean::KelvinSource World::kelvin_source(const HullBody &b) const {
	ocean::KelvinSource s;
	const Mat3 r = b.rotation();
	const Vec3 bow = b.hull_origin() + r * b.bow_point_hull;
	s.x = bow.x;
	s.z = bow.z;
	const Vec3 fwd = r * Vec3{ 0.0, 0.0, -1.0 };
	const double fh = std::hypot(fwd.x, fwd.z);
	s.heading_x = fh > 0.0 ? fwd.x / fh : 0.0;
	s.heading_z = fh > 0.0 ? fwd.z / fh : -1.0;
	// Speed through the water along the heading (sideways drift doesn't make a Kelvin wake).
	s.speed = std::max(0.0, b.state.velocity.x * s.heading_x + b.state.velocity.z * s.heading_z);
	s.length = b.hull_length;
	s.beam = b.hull_beam;
	double draft = 0.0;
	for (double d : b.workspace.depth) {
		draft = std::max(draft, d);
	}
	s.draft = draft;
	s.amplitude_scale = b.wave_amplitude;
	return s;
}

int World::advance(double elapsed, int max_steps, const StepCallback &before, const StepCallback &after) {
	accumulator += std::max(0.0, elapsed);
	int n = 0;
	alpha = 1.0; // callbacks see the current state, whatever the frame rate
	while (accumulator >= dt && (max_steps <= 0 || n < max_steps)) {
		if (before) {
			before(dt);
		}
		step();
		accumulator -= dt;
		++n;
		if (after) {
			after(dt);
		}
	}
	if (accumulator >= dt) {
		accumulator = std::fmod(accumulator, dt);
	}
	alpha = accumulator / dt;
	return n;
}

int World::run_frame(double real, const StepCallback &before, const StepCallback &after) {
	const double elapsed = pace.frame(real, dt);
	const auto start = std::chrono::steady_clock::now();
	const int n = advance(elapsed, 0, before, after);
	pace.ran(n, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
	return n;
}

void World::render_pose(int i, Vec3 &hull_origin, Quat &orientation) const {
	const HullBody &b = bodies[i];
	auto origin_of = [&](const BodyState &s) { return s.centre_of_mass - s.orientation.to_mat3() * b.centre_of_mass_hull; };
	const Vec3 p0 = origin_of(b.previous), p1 = origin_of(b.state);
	hull_origin = p0 + (p1 - p0) * alpha;
	// Normalised lerp along the shorter arc; steps turn by a tiny angle, so it equals slerp.
	const Quat &q0 = b.previous.orientation, &q1 = b.state.orientation;
	const double s = q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w < 0.0 ? -alpha : alpha;
	Quat q = q1;
	q.x = q0.x * (1.0 - alpha) + q1.x * s;
	q.y = q0.y * (1.0 - alpha) + q1.y * s;
	q.z = q0.z * (1.0 - alpha) + q1.z * s;
	q.w = q0.w * (1.0 - alpha) + q1.w * s;
	const double len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	q.x /= len;
	q.y /= len;
	q.z /= len;
	q.w /= len;
	orientation = q;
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

	// Immersion is measured against a plane fitted (least squares) to the ambient surface at
	// the hull's vertices, not against the local surface: otherwise ambient waves passing
	// under the hull would enter the source and be re-radiated as a halo of scattered waves.
	// Everything the hull does relative to the sea (forward speed, heave, pitch, roll) remains.
	const size_t nv = ws.world_vertices.size();
	double cx = 0.0, cz = 0.0;
	for (size_t i = 0; i < nv; ++i) {
		cx += ws.world_vertices[i].x;
		cz += ws.world_vertices[i].z;
	}
	cx /= nv;
	cz /= nv;
	double sxx = 0, sxz = 0, szz = 0, se = 0, sxe = 0, sze = 0;
	for (size_t i = 0; i < nv; ++i) {
		const double x = ws.world_vertices[i].x - cx, z = ws.world_vertices[i].z - cz;
		const double eta = ws.depth[i] + ws.world_vertices[i].y; // ambient surface height there
		sxx += x * x;
		sxz += x * z;
		szz += z * z;
		se += eta;
		sxe += x * eta;
		sze += z * eta;
	}
	const double det2 = sxx * szz - sxz * sxz;
	const double pa = se / nv;
	const double pb = det2 > 1e-12 ? (sxe * szz - sze * sxz) / det2 : 0.0;
	const double pc = det2 > 1e-12 ? (sze * sxx - sxe * sxz) / det2 : 0.0;
	std::vector<double> plane_depth(nv);
	for (size_t i = 0; i < nv; ++i) {
		const Vec3 &v = ws.world_vertices[i];
		plane_depth[i] = pa + pb * (v.x - cx) + pc * (v.z - cz) - v.y;
	}

	// Rasterise at SS x SS samples per cell (deepest point per sample, i.e. the hull bottom),
	// then average: a hull edge moving across the grid changes the source smoothly instead of
	// switching whole cells on and off, which would radiate grid-scale noise.
	constexpr int SS = 4;
	const double sub = cell / SS;
	const int sw = p.width * SS, sh = p.height * SS;
	std::vector<float> fine(size_t(sw) * sh, 0.0f);
	const std::vector<int> &idx = b.hull.indices;
	for (size_t t = 0; t + 2 < idx.size(); t += 3) {
		const Vec3 &a = ws.world_vertices[idx[t]], &bb = ws.world_vertices[idx[t + 1]], &c = ws.world_vertices[idx[t + 2]];
		const double da = plane_depth[idx[t]], db = plane_depth[idx[t + 1]], dc = plane_depth[idx[t + 2]];
		if (da <= 0.0 && db <= 0.0 && dc <= 0.0) {
			continue;
		}
		// Barycentric rasterisation in the horizontal plane; near-vertical faces project to
		// slivers and are covered by the bottom anyway.
		const double det = (bb.x - a.x) * (c.z - a.z) - (c.x - a.x) * (bb.z - a.z);
		if (std::abs(det) < 1e-9) {
			continue;
		}
		const double ox = p.x0 * cell, oz = p.z0 * cell;
		const int si0 = std::max(0, int(std::floor((std::min({ a.x, bb.x, c.x }) - ox) / sub)));
		const int si1 = std::min(sw - 1, int(std::floor((std::max({ a.x, bb.x, c.x }) - ox) / sub)));
		const int sj0 = std::max(0, int(std::floor((std::min({ a.z, bb.z, c.z }) - oz) / sub)));
		const int sj1 = std::min(sh - 1, int(std::floor((std::max({ a.z, bb.z, c.z }) - oz) / sub)));
		for (int sj = sj0; sj <= sj1; ++sj) {
			for (int si = si0; si <= si1; ++si) {
				const double px = ox + (si + 0.5) * sub, pz = oz + (sj + 0.5) * sub;
				const double u = ((px - a.x) * (c.z - a.z) - (c.x - a.x) * (pz - a.z)) / det;
				const double v = ((bb.x - a.x) * (pz - a.z) - (px - a.x) * (bb.z - a.z)) / det;
				if (u < 0.0 || v < 0.0 || u + v > 1.0) {
					continue;
				}
				const double d = da + u * (db - da) + v * (dc - da);
				if (d > 0.0) {
					float &f = fine[size_t(sj) * sw + si];
					f = std::max(f, float(d));
				}
			}
		}
	}
	p.depth.assign(size_t(p.width) * p.height, 0.0f);
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < p.width; ++i) {
			double sum = 0.0;
			for (int q = 0; q < SS; ++q) {
				for (int r = 0; r < SS; ++r) {
					sum += fine[size_t(j * SS + q) * sw + (i * SS + r)];
				}
			}
			p.depth[size_t(j) * p.width + i] = float(sum / (SS * SS));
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
