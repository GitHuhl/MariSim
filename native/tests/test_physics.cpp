// Unit tests for the hull physics (native/src/physics), against closed-form naval
// architecture results. Built and run by `nix flake check`.
#include "physics/hull.h"
#include "physics/hydro.h"
#include "physics/mesh_hull.h"
#include "physics/wake.h"
#include "physics/world.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace marisim;
using namespace marisim::physics;

namespace {

int failures = 0;

void check(bool ok, const char *what, double value = 0.0, double limit = 0.0) {
	std::printf("%s %-62s value=%.4g limit=%.4g\n", ok ? "PASS" : "FAIL", what, value, limit);
	if (!ok) {
		++failures;
	}
}

constexpr double RHO = 1025.0, G = 9.81;
constexpr double L = 40.0, B = 10.0, D = 6.0, T = 3.0; // box barge

HydroParams no_damping() {
	HydroParams p;
	p.pressure_drag_linear = p.pressure_drag_quadratic = 0.0;
	p.suction_drag_linear = p.suction_drag_quadratic = 0.0;
	p.viscous_drag = false;
	p.slamming = false;
	return p;
}

// Box barge floating at draft T with its centre of gravity `kg` above the keel.
World box_world(double kg, double initial_draft, double heel_deg, const HydroParams &hydro) {
	World w;
	const double mass = RHO * L * B * T;
	const int id = w.add_hull_body(make_box_hull(L, B, D), mass, { 0, kg, 0 }, { 0.25 * L, 0.25 * L, 0.4 * B }, { 0, -initial_draft, 0 }, 0.0);
	HullBody &b = w.body(id);
	b.hydro = hydro;
	// Heel about the centre of mass (rotate around the longitudinal z axis).
	const Quat q = Quat::from_axis_angle({ 0, 0, 1 }, heel_deg * M_PI / 180.0);
	const Vec3 origin = b.hull_origin();
	b.state.orientation = q;
	b.state.centre_of_mass = origin + q.to_mat3() * b.centre_of_mass_hull;
	b.previous = b.state;
	return w;
}

double heel_deg(const HullBody &b) {
	return std::asin(std::clamp((b.rotation() * Vec3{ 1, 0, 0 }).y, -1.0, 1.0)) * 180.0 / M_PI;
}

// Mean period from upward zero crossings of a sampled signal (about its mean).
double measure_period(const std::vector<double> &s, double dt) {
	double mean = 0.0;
	for (double v : s) {
		mean += v;
	}
	mean /= s.size();
	std::vector<double> crossings;
	for (size_t i = 1; i < s.size(); ++i) {
		const double a = s[i - 1] - mean, b = s[i] - mean;
		if (a < 0.0 && b >= 0.0) {
			crossings.push_back((i - 1 + a / (a - b)) * dt);
		}
	}
	if (crossings.size() < 3) {
		return 0.0;
	}
	return (crossings.back() - crossings.front()) / (crossings.size() - 1);
}

void test_hull_meshes() {
	const HullMesh box = make_box_hull(L, B, D);
	check(std::abs(box.volume() - L * B * D) < 1e-9, "box hull volume", box.volume(), L * B * D);
	check(box.closure_error() < 1e-12, "box hull is closed", box.closure_error(), 1e-12);

	const HullMesh ship = make_ship_hull(ShipHullShape());
	check(ship.closure_error() < 1e-12, "ship hull is closed", ship.closure_error(), 1e-12);
	check(ship.volume() > 0.0, "ship hull winding is outward (volume > 0)", ship.volume(), 0.0);
	check(ship.triangle_count() >= 200 && ship.triangle_count() <= 1000, "ship hull has 200-1000 triangles", ship.triangle_count(), 1000);
	const double cb = ship.volume() / (60.0 * 12.0 * 7.0);
	check(cb > 0.5 && cb < 0.85, "ship hull block coefficient is ship-like", cb, 0.85);
}

// Hydrostatic force and moment against a voxel integration of the submerged volume of a
// heeled, trimmed box (independent of the triangle clipping).
void test_hydrostatics_vs_voxels() {
	const HullMesh box = make_box_hull(L, B, D);
	const Quat q = Quat::from_axis_angle({ 0, 0, 1 }, 0.25) * Quat::from_axis_angle({ 1, 0, 0 }, 0.05);
	BodyKinematics k;
	k.rotation = q.to_mat3();
	k.hull_origin = { 3.0, -3.2, -2.0 };
	k.centre_of_mass = k.hull_origin + k.rotation * Vec3{ 0, 2.5, 0 };
	k.mass = 1.0;
	HydroWorkspace ws;
	HydroResult r;
	compute_hydro_forces(box, k, FlatWater(0.0), no_damping(), 0.0, ws, r);

	const int nx = 100, ny = 60, nz = 400;
	double vol = 0.0;
	Vec3 c;
	const double dv = (B / nx) * (D / ny) * (L / nz);
	for (int i = 0; i < nx; ++i) {
		for (int j = 0; j < ny; ++j) {
			for (int l = 0; l < nz; ++l) {
				const Vec3 p{ -B / 2 + (i + 0.5) * B / nx, (j + 0.5) * D / ny, -L / 2 + (l + 0.5) * L / nz };
				const Vec3 w = k.hull_origin + k.rotation * p;
				if (w.y < 0.0) {
					vol += dv;
					c += w * dv;
				}
			}
		}
	}
	c = c / vol;
	const Vec3 f_ref{ 0, RHO * G * vol, 0 };
	const Vec3 tau_ref = cross(c - k.centre_of_mass, f_ref);
	const double f_err = length(r.hydrostatic_force - f_ref) / length(f_ref);
	const double tau_err = length(r.hydrostatic_torque - tau_ref) / (length(f_ref) * B);
	check(f_err < 2e-3, "buoyancy = rho g V_submerged (heeled box, vs voxels)", f_err, 2e-3);
	check(tau_err < 2e-3, "buoyancy moment = (B - G) x F (vs voxels)", tau_err, 2e-3);

	// Upright: exactly rho g L B T and no moment about the centre of buoyancy.
	k.rotation = Mat3();
	k.hull_origin = { 0, -T, 0 };
	k.centre_of_mass = { 0, -T / 2, 0 };
	compute_hydro_forces(box, k, FlatWater(0.0), no_damping(), 0.0, ws, r);
	const double exact = RHO * G * L * B * T;
	check(std::abs(r.hydrostatic_force.y - exact) < 1e-9 * exact, "upright box: buoyancy exact", r.hydrostatic_force.y, exact);
	check(length(r.hydrostatic_torque) < 1e-6 * exact, "upright box: no moment about centre of buoyancy", length(r.hydrostatic_torque), 1e-6 * exact);
	check(std::abs(displaced_volume_at_draft(box, T) - L * B * T) < 1e-9, "displaced_volume_at_draft (box)", displaced_volume_at_draft(box, T), L * B * T);
}

void test_equilibrium_draft() {
	World w = box_world(2.0, 2.0, 0.0, HydroParams());
	w.body(0).state.velocity = { 0, -1.0, 0 };
	for (int i = 0; i < 120 * 60; ++i) {
		w.step();
	}
	const double draft = -w.body(0).hull_origin().y;
	check(std::abs(draft - T) < 0.005 * T, "box settles at draft m / (rho L B) (m)", draft, T);
}

void test_heave_period() {
	World w = box_world(2.0, T + 0.1, 0.0, no_damping());
	std::vector<double> heave;
	for (int i = 0; i < 120 * 40; ++i) {
		w.step();
		heave.push_back(w.body(0).state.centre_of_mass.y);
	}
	const double expected = 2.0 * M_PI * std::sqrt(T / G); // no added mass in the model
	const double period = measure_period(heave, w.fixed_dt());
	check(std::abs(period - expected) < 0.01 * expected, "heave period 2 pi sqrt(T / g) (s)", period, expected);
}

void test_roll() {
	const double kb = T / 2, bm = B * B / (12 * T);
	{
		const double kg = 3.5, gm = kb + bm - kg;
		World w = box_world(kg, T, 2.0, no_damping());
		std::vector<double> roll;
		for (int i = 0; i < 120 * 90; ++i) {
			w.step();
			roll.push_back(heel_deg(w.body(0)));
		}
		const double expected = 2.0 * M_PI * 0.4 * B / std::sqrt(G * gm);
		const double period = measure_period(roll, w.fixed_dt());
		check(std::abs(period - expected) < 0.02 * expected, "roll period 2 pi k / sqrt(g GM), GM > 0 (s)", period, expected);
		const double peak = *std::max_element(roll.begin(), roll.end());
		check(peak < 2.2, "GM > 0: undamped roll stays bounded (deg)", peak, 2.2);
	}
	{
		// Negative GM: the box lolls to the wall-sided angle tan(phi) = sqrt(-2 GM / BM).
		const double kg = 4.6, gm = kb + bm - kg;
		World w = box_world(kg, T, 1.0, HydroParams());
		for (int i = 0; i < 120 * 240; ++i) {
			w.step();
		}
		const double expected = std::atan(std::sqrt(-2.0 * gm / bm)) * 180.0 / M_PI;
		const double heel = std::abs(heel_deg(w.body(0)));
		check(std::abs(heel - expected) < 1.5, "GM < 0: settles at the angle of loll (deg)", heel, expected);
	}
}

void test_damping() {
	World w = box_world(2.0, T + 0.5, 0.0, HydroParams());
	std::vector<double> heave;
	for (int i = 0; i < 120 * 20; ++i) {
		w.step();
		heave.push_back(w.body(0).state.centre_of_mass.y - (2.0 - T));
	}
	// Logarithmic decrement between the first two downward peaks (heave below equilibrium).
	std::vector<double> peaks;
	for (size_t i = 1; i + 1 < heave.size(); ++i) {
		if (heave[i] < heave[i - 1] && heave[i] <= heave[i + 1] && heave[i] < 0.0) {
			peaks.push_back(-heave[i]);
		}
	}
	double zeta = 0.0;
	if (peaks.size() >= 2) {
		const double delta = std::log(peaks[0] / peaks[1]);
		zeta = delta / std::sqrt(4 * M_PI * M_PI + delta * delta);
	}
	check(zeta > 0.05 && zeta < 0.4, "default drag gives ship-like heave damping ratio", zeta, 0.4);
}

World wave_world(const Vec3 &position) {
	World w;
	ocean::CascadeParams c1;
	c1.tile_length_x = c1.tile_length_y = 88.0;
	c1.wind_speed = 10.0;
	c1.wind_direction_deg = 20.0;
	c1.fetch_length_km = 150.0;
	c1.seed_x = 1234;
	c1.seed_y = -4321;
	ocean::CascadeParams c2 = c1;
	c2.tile_length_x = c2.tile_length_y = 57.0;
	c2.displacement_scale = 0.75;
	c2.wind_speed = 5.0;
	c2.spread = 0.4;
	c2.seed_x = -77;
	c2.seed_y = 905;
	w.add_ocean_cascade(c1, 120.0);
	w.add_ocean_cascade(c2, 120.0 + M_PI);

	const HullMesh hull = make_ship_hull(ShipHullShape());
	const double draft = 3.5;
	const double mass = RHO * displaced_volume_at_draft(hull, draft);
	w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 0.25 * 60, 0.26 * 60, 0.38 * 12 }, position + Vec3{ 0, -draft, 0 }, 0.3);
	return w;
}

bool same_state(const BodyState &a, const BodyState &b) {
	return std::memcmp(&a, &b, sizeof(BodyState)) == 0;
}

void test_waves_determinism_and_translation() {
	World a = wave_world({ 0, 0, 0 });
	World b = wave_world({ 0, 0, 0 });
	// Common period of the 88 m and 57 m tiles is 5016 m; move 100 km away along both axes.
	const Vec3 shift{ 5016.0 * 20, 0, -5016.0 * 10 };
	World c = wave_world(shift);

	double max_roll = 0.0, min_y = 1e9, max_y = -1e9;
	bool finite = true;
	const auto t0 = std::chrono::steady_clock::now();
	const int steps = 120 * 60;
	for (int i = 0; i < steps; ++i) {
		a.step();
		b.step();
		c.step();
		const HullBody &h = a.body(0);
		finite = finite && std::isfinite(h.state.centre_of_mass.y) && std::isfinite(h.state.orientation.w);
		max_roll = std::max(max_roll, std::abs(heel_deg(h)));
		min_y = std::min(min_y, h.state.centre_of_mass.y);
		max_y = std::max(max_y, h.state.centre_of_mass.y);
	}
	const double ms_per_step = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / (3.0 * steps);

	check(finite, "60 s in waves: state stays finite");
	check(min_y > -6.0 && max_y < 6.0, "60 s in waves: stays afloat (CoG height range, m)", max_y - min_y, 12.0);
	check(max_roll < 45.0, "60 s in waves (GM 1 m, Hs ~6 m): no capsize (max roll, deg)", max_roll, 45.0);
	check(same_state(a.body(0).state, b.body(0).state), "two identical worlds are bit-identical after 60 s");
	const double drift = length((c.body(0).state.centre_of_mass - shift) - a.body(0).state.centre_of_mass);
	check(drift < 1e-6, "same motion 100 km from the origin (m)", drift, 1e-6);
	std::printf("INFO 60 m ship (%d triangles) in waves: %.3f ms per 1/120 s step incl. ocean, roll max %.1f deg, heave range %.2f m\n",
			a.body(0).hull.triangle_count(), ms_per_step, max_roll, max_y - min_y);
}

void test_advance_clock() {
	World w;
	int total = 0;
	for (int i = 0; i < 100; ++i) {
		total += w.advance(1.0 / 60.0);
	}
	check(total == 200 && w.step_count() == 200, "advance(): 100 frames of 1/60 s = 200 steps of 1/120 s", total, 200);
	check(w.time() == 200.0 * w.fixed_dt(), "time is step_count * dt exactly", w.time(), 200.0 * w.fixed_dt());
}

void test_wake_trail() {
	WakeTrail w;
	w.settings.start_width = 8.0;
	w.settings.spread = 3.0;
	const double dt = 1.0 / 120.0, speed = 5.0;
	double t = 0.0, z = 0.0;
	for (int i = 0; i < 120 * 100; ++i) { // 100 s at 5 m/s heading -Z
		t += dt;
		z -= speed * dt;
		w.record(t, 1000.0, z, speed);
	}
	const auto &s = w.get_samples();
	const double mean_spacing = (s.back().along - s.front().along) / (s.size() - 1);
	check(std::abs(mean_spacing - 2.0) < 0.05, "wake samples every ~2 m along the track (m)", mean_spacing, 2.0);
	check(std::abs(s.back().along - 500.0) < 2.5, "wake along-track length = distance sailed (m)", s.back().along, 500.0);
	check(std::abs(w.width_at(100.0) - (8.0 + 3.0 * 10.0)) < 1e-12, "wake width = w0 + spread * sqrt(age)", w.width_at(100.0), 38.0);

	// Stop: one more sample may close the gap to the stop point, then the trail stops growing.
	for (int i = 0; i < 120 * 2; ++i) {
		t += dt;
		w.record(t, 1000.0, z, 0.0);
	}
	const size_t before = s.size();
	for (int i = 0; i < 120 * 10; ++i) { // at rest for 10 s
		t += dt;
		w.record(t, 1000.0, z, 0.0);
	}
	check(w.get_samples().size() == before, "ship at rest emits no wake samples", double(w.get_samples().size()), double(before));
	check(std::abs(w.get_samples().back().z - z) < 1e-9, "trail ends at the stop point", std::abs(w.get_samples().back().z - z), 1e-9);

	for (int i = 0; i < 120 * 200; ++i) { // sail on, 300 s total: oldest samples expire
		t += dt;
		z -= speed * dt;
		w.record(t, 1000.0, z, speed);
	}
	const double oldest = t - w.get_samples().front().time;
	check(oldest <= w.settings.max_age, "wake samples older than max_age are dropped (s)", oldest, w.settings.max_age);

	// Mesh far from the origin: small render-space coordinates, correct width and topology.
	const Vec3 origin{ 1e6, 0.0, -7e6 };
	WakeTrail far;
	far.settings = w.settings;
	double tf = 0.0;
	for (int i = 0; i < 120 * 30; ++i) {
		tf += dt;
		far.record(tf, origin.x + 3.0, origin.z - speed * tf, speed);
	}
	WakeMesh m;
	far.build_mesh(tf, origin.x + 3.0, origin.z - speed * tf - 1.0, 1.0, origin, m);
	const size_t n = far.get_samples().size() + 1;
	bool ok = m.positions.size() == 2 * n && m.indices.size() == 6 * (n - 1);
	double worst = 0.0;
	for (size_t i = 0; i + 1 < m.positions.size(); i += 2) {
		const Vec3 l = m.positions[i], r = m.positions[i + 1];
		worst = std::max(worst, std::abs(length(r - l) - far.width_at(m.age[i])));
		worst = std::max(worst, std::abs(0.5 * (l.x + r.x) - 3.0)); // centred on the track
		ok = ok && r.x > l.x; // heading -Z: starboard (+1) is +X
	}
	check(ok, "wake mesh topology and side order");
	check(worst < 1e-6, "wake mesh width and centring, 7000 km from the origin (m)", worst, 1e-6);
}

void test_thrust_and_wake_in_world() {
	auto run = [](double thrust) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.body(0).external_force_hull = { 0, 0, -thrust }; // push toward the bow
		w.body(0).external_point_hull = { 0, 2.0, 25.0 };
		for (int i = 0; i < 120 * 90; ++i) {
			w.step();
		}
		return w;
	};
	for (double thrust : { 2e5, 5e5, 1e6 }) {
		World w = run(thrust);
		std::printf("INFO thrust %.0f kN -> speed after 90 s %.2f m/s, %zu wake samples\n", thrust / 1e3,
				length(w.body(0).state.velocity), w.body(0).wake.get_samples().size());
	}
	World a = run(5e5), b = run(5e5);
	const auto &sa = a.body(0).wake.get_samples(), &sb = b.body(0).wake.get_samples();
	bool same = sa.size() == sb.size();
	for (size_t i = 0; same && i < sa.size(); ++i) {
		same = sa[i].x == sb[i].x && sa[i].z == sb[i].z && sa[i].time == sb[i].time;
	}
	check(same && sa.size() > 10, "wake recorded by physics is bit-identical between runs");
}

// Triangle soup of a hull mesh, optionally without its deck (open top, like many game models),
// transformed into a "model" frame, plus a superstructure box and a thin mast on top.
std::vector<Vec3> game_model(const HullMesh &h, double deck_y, double yaw, const Vec3 &shift, bool open_top, bool extras) {
	std::vector<Vec3> out;
	auto put = [&](const Vec3 &p) {
		const double c = std::cos(yaw), s = std::sin(yaw);
		out.push_back(Vec3{ p.x * c + p.z * s, p.y, -p.x * s + p.z * c } + shift);
	};
	for (size_t t = 0; t + 2 < h.indices.size(); t += 3) {
		const Vec3 &a = h.vertices[h.indices[t]], &b = h.vertices[h.indices[t + 1]], &c = h.vertices[h.indices[t + 2]];
		if (open_top && a.y > deck_y - 1e-9 && b.y > deck_y - 1e-9 && c.y > deck_y - 1e-9) {
			continue;
		}
		put(a);
		put(b);
		put(c);
	}
	if (extras) {
		const HullMesh house = make_box_hull(12.0, 8.0, 6.0); // bridge house, aft
		for (int i : house.indices) {
			put(house.vertices[i] + Vec3{ 0, deck_y, 15.0 });
		}
		const HullMesh mast = make_box_hull(0.4, 0.4, 14.0);
		for (int i : mast.indices) {
			put(mast.vertices[i] + Vec3{ 0, deck_y, -8.0 });
		}
	}
	return out;
}

void test_hull_from_mesh() {
	// Ship model: bow along +X (as many exporters do), open deck, bridge house and mast, offset.
	ShipHullShape shape;
	const HullMesh ship = make_ship_hull(shape);
	const auto tris = game_model(ship, shape.depth, -0.5 * M_PI, { 5.0, 2.0, -3.0 }, true, true);
	MeshHullOptions opt;
	const MeshHullResult r = hull_from_triangles(tris, opt);
	check(r.ok, "hull_from_triangles: open-deck ship with superstructure");
	check(r.bow == BowAxis::PlusX && !r.bow_guessed, "bow detected at model +X (the finer end)");
	check(std::abs(r.depth - shape.depth) < 0.3, "deck found under the superstructure (depth, m)", r.depth, shape.depth);
	check(std::abs(r.length - shape.length) < 0.01 * shape.length, "hull length (m)", r.length, shape.length);
	check(r.hull.closure_error() < 1e-9, "lofted hull is closed", r.hull.closure_error(), 1e-9);
	check(r.hull.triangle_count() <= 1000, "lofted hull <= 1000 triangles", r.hull.triangle_count(), 1000);
	const double v_ref = displaced_volume_at_draft(ship, 3.5), v = displaced_volume_at_draft(r.hull, 3.5);
	check(std::abs(v - v_ref) < 0.03 * v_ref, "lofted hull displacement at 3.5 m draft (m3)", v, v_ref);

	// A closed physics_hull mesh is kept exactly (only re-framed); an open one is lofted.
	MeshHullOptions keep = opt;
	keep.keep_if_closed = true;
	const MeshHullResult rk = hull_from_triangles(game_model(ship, shape.depth, -0.5 * M_PI, { 5.0, 2.0, -3.0 }, false, false), keep);
	check(rk.ok && !rk.lofted && rk.hull.triangle_count() == ship.triangle_count(), "closed physics_hull kept as modelled",
			rk.hull.triangle_count(), ship.triangle_count());
	check(std::abs(rk.hull.volume() - ship.volume()) < 1e-6 * ship.volume(), "kept hull volume unchanged (m3)", rk.hull.volume(), ship.volume());
	const MeshHullResult ro = hull_from_triangles(tris, keep);
	check(ro.ok && ro.lofted, "open physics_hull falls back to lofting");

	// Symmetric box along X: ends can't be told apart -> + end kept, flagged as a guess.
	const HullMesh box = make_box_hull(L, B, D);
	const MeshHullResult rb = hull_from_triangles(game_model(box, D, 0.5 * M_PI, {}, true, false), opt);
	check(rb.ok && rb.bow_guessed && rb.bow == BowAxis::PlusX, "symmetric hull: bow guessed on the long (+X) axis");
	const double vb = displaced_volume_at_draft(rb.hull, T);
	check(std::abs(vb - L * B * T) < 0.01 * L * B * T, "lofted box displacement (m3)", vb, L * B * T);
}

void test_estimate_loading() {
	const HullMesh box = make_box_hull(L, B, D);
	const double kb = T / 2, bm = B * B / (12 * T);
	const LoadingEstimate e = estimate_loading(box, T, 0.9);
	check(std::abs(e.km - (kb + bm)) < 0.01 * (kb + bm), "KM = KB + BM (box, m)", e.km, kb + bm);
	check(std::abs(e.gm - 0.9) < 0.01, "estimated loading hits the GM target (m)", e.gm, 0.9);
	check(std::abs(e.mass - RHO * L * B * T) < 1e-6 * e.mass, "mass from draft (kg)", e.mass, RHO * L * B * T);
	const LoadingEstimate g = evaluate_loading(box, T, { 0, 3.5, 0 });
	check(std::abs(g.gm - (kb + bm - 3.5)) < 0.02, "evaluate_loading GM for a given KG (m)", g.gm, kb + bm - 3.5);

	// A lofted game model with estimated loading floats level at the estimated draft.
	ShipHullShape shape;
	const MeshHullResult r = hull_from_triangles(game_model(make_ship_hull(shape), shape.depth, 0.0, {}, true, true), MeshHullOptions());
	const double draft = 0.55 * r.depth;
	const LoadingEstimate s = estimate_loading(r.hull, draft);
	World w;
	const int id = w.add_hull_body(r.hull, s.mass, s.centre_of_gravity, s.gyration, { 0, -draft, 0 }, 0.0);
	for (int i = 0; i < 120 * 60; ++i) {
		w.step();
	}
	const HullBody &b = w.body(id);
	const double sim_draft = -b.hull_origin().y;
	const double trim = std::asin((b.rotation() * Vec3{ 0, 0, -1 }).y) * 180.0 / M_PI;
	check(std::abs(sim_draft - draft) < 0.02 * draft, "estimated loading floats at the estimated draft (m)", sim_draft, draft);
	check(std::abs(trim) < 0.3, "estimated loading floats without trim (deg)", trim, 0.3);
	check(s.gm > 0.3 && s.roll_period > 4.0 && s.roll_period < 20.0, "estimated GM and roll period are ship-like (s)", s.roll_period, 20.0);
	std::printf("INFO lofted 60 m model: draft %.2f m, mass %.0f t, KG %.2f m, GM %.2f m, roll period %.1f s, %d triangles\n",
			draft, s.mass / 1000, s.centre_of_gravity.y, s.gm, s.roll_period, r.hull.triangle_count());
}

void test_hull_pressure_patch() {
	// Box at draft T in flat water: immersion depth T over its footprint, 0 outside.
	World w = box_world(2.0, T, 0.0, no_damping());
	w.step();
	const double cell = 0.5;
	const marisim::ocean::PressurePatch p = hull_pressure_patch(w.body(0), cell);
	double area = 0.0, max_err = 0.0;
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < p.width; ++i) {
			const double d = p.depth[size_t(j) * p.width + i];
			if (d > 0.0) {
				area += cell * cell;
				max_err = std::max(max_err, std::abs(d - T));
			}
		}
	}
	check(std::abs(area - L * B) < 0.02 * L * B, "pressure patch covers the hull footprint (m2)", area, L * B);
	check(max_err < 0.01, "pressure patch depth = draft under a flat-bottomed hull (m)", max_err, 0.01);

	// In waves, the source follows the hull relative to the sea, not the waves passing under it.
	// Pin a ship in the scene's seas (Hs ~6 m) and let the waves move for 1.5 s: the change of
	// its source between the two moments must be a plane (the fitted surface moving), with no
	// wave pattern left in it. A source taken against the local surface would keep the swell.
	World ww = wave_world({ 0, 0, 0 });
	HullBody &bw = ww.body(0);
	const BodyState pinned = bw.state;
	auto pinned_patch = [&]() {
		bw.state = pinned;
		bw.previous = pinned;
		ww.step();
		bw.state = pinned;
		return hull_pressure_patch(bw, cell);
	};
	const marisim::ocean::PressurePatch p1 = pinned_patch();
	for (int i = 0; i < 180; ++i) {
		pinned_patch();
	}
	const marisim::ocean::PressurePatch p2 = pinned_patch();
	// Difference on cells deep under both, then remove its best-fit plane.
	std::vector<double> xs, zs, ds;
	for (int j = 0; j < p1.height; ++j) {
		for (int i = 0; i < p1.width; ++i) {
			const int64_t wi = p1.x0 + i, wj = p1.z0 + j;
			const int64_t i2 = wi - p2.x0, j2 = wj - p2.z0;
			if (i2 < 0 || j2 < 0 || i2 >= p2.width || j2 >= p2.height) {
				continue;
			}
			const double d1 = p1.depth[size_t(j) * p1.width + i], d2 = p2.depth[size_t(j2) * p2.width + i2];
			if (d1 > 1.0 && d2 > 1.0) {
				xs.push_back(double(wi));
				zs.push_back(double(wj));
				ds.push_back(d2 - d1);
			}
		}
	}
	double mx = 0, mz = 0, md = 0;
	for (size_t k = 0; k < ds.size(); ++k) {
		mx += xs[k];
		mz += zs[k];
		md += ds[k];
	}
	mx /= ds.size();
	mz /= ds.size();
	md /= ds.size();
	double sxx = 0, sxz = 0, szz = 0, sxd = 0, szd = 0;
	for (size_t k = 0; k < ds.size(); ++k) {
		const double x = xs[k] - mx, z = zs[k] - mz, d = ds[k] - md;
		sxx += x * x;
		sxz += x * z;
		szz += z * z;
		sxd += x * d;
		szd += z * d;
	}
	const double det = sxx * szz - sxz * sxz;
	const double b = (sxd * szz - szd * sxz) / det, c = (szd * sxx - sxd * sxz) / det;
	double rms = 0.0, change = 0.0;
	for (size_t k = 0; k < ds.size(); ++k) {
		const double r = ds[k] - md - b * (xs[k] - mx) - c * (zs[k] - mz);
		rms += r * r;
		change += ds[k] * ds[k];
	}
	rms = std::sqrt(rms / ds.size());
	change = std::sqrt(change / ds.size());
	std::printf("INFO pinned hull in Hs ~6 m seas: source change RMS %.3f m, non-planar part %.4f m (%.1f%%)\n", change, rms, 100.0 * rms / change);
	check(change > 0.05 && rms < 0.05 * change, "source ignores waves passing under the hull (non-planar share of change)", rms / change, 0.05);
}

} // namespace

int main() {
	test_hull_meshes();
	test_hydrostatics_vs_voxels();
	test_equilibrium_draft();
	test_heave_period();
	test_roll();
	test_damping();
	test_advance_clock();
	test_wake_trail();
	test_hull_from_mesh();
	test_hull_pressure_patch();
	test_estimate_loading();
	test_thrust_and_wake_in_world();
	test_waves_determinism_and_translation();
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
