// Unit tests for the hull physics (native/src/physics), against closed-form naval
// architecture results. Built and run by `nix flake check`.
#include "physics/hull.h"
#include "physics/hydro.h"
#include "physics/mesh_hull.h"
#include "physics/mmg.h"
#include "physics/propeller_shape.h"
#include "physics/wake.h"
#include "physics/shallow.h"
#include "physics/wave_drift.h"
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

// Water that is flat over the whole hull, but at the crest of a long wave (wave number k) and
// rising: what linear wave theory gives there, in closed form.
class LongWaveCrest : public WaterSurface {
public:
	double amplitude = 0.0, k = 0.0, rise = 0.0;
	double height(double, double, double *) const override { return amplitude; }
	ocean::WaterMotion below(double, double, double depth, double, const double *) const override {
		return { amplitude * std::exp(-k * depth), rise * std::exp(-k * depth) };
	}
};

// Wave pressure fades with depth, and only vertical motion relative to the water is damped.
void test_waves_at_depth() {
	const HullMesh box = make_box_hull(L, B, D);
	BodyKinematics k;
	k.rotation = Mat3();
	k.hull_origin = { 0, -T, 0 };
	k.centre_of_mass = { 0, -T / 2, 0 };
	k.mass = RHO * L * B * T;
	k.hull_length = L;
	k.hull_area = 2 * (L * B + (L + B) * D);
	HydroWorkspace ws;
	HydroResult r;
	LongWaveCrest crest;
	crest.amplitude = 0.5;
	crest.k = 0.1;
	compute_hydro_forces(box, k, crest, no_damping(), 0.0, ws, r);
	const double exact = RHO * G * L * B * (T + 0.5 * std::exp(-0.1 * (T + 0.5)));
	check(std::abs(r.hydrostatic_force.y - exact) < 1e-9 * exact, "box on a crest: lift = rho g L B (T + a exp(-k d))", r.hydrostatic_force.y, exact);

	HydroParams damping;
	damping.slamming = false;
	crest.amplitude = crest.k = 0.0;
	crest.rise = k.velocity.y = 0.7;
	compute_hydro_forces(box, k, crest, damping, 0.0, ws, r);
	const double with_water = length(r.force - r.hydrostatic_force);
	crest.rise = 0.0;
	compute_hydro_forces(box, k, crest, damping, 0.0, ws, r);
	const double still = length(r.force - r.hydrostatic_force);
	check(with_water < 1e-9 * still && still > 1e4, "rising with the water: no damping force (N)", with_water, 1e-9 * still);
}

// A stopped ship is carried along by the waves, but slowly, and the way they run.
// With still-water damping and wave pressure that ignores depth this gives 3.8 kn.
void test_wave_drift() {
	ocean::CascadeParams sea;
	sea.tile_length_x = sea.tile_length_y = 88.0;
	sea.displacement_scale = 0.6;
	sea.wind_speed = 10.0;
	sea.wind_direction_deg = -90.0; // toward -z: from right astern
	sea.fetch_length_km = 150.0;
	sea.seed_x = 1234;
	sea.seed_y = -4321;
	World w;
	w.set_fixed_dt(1.0 / 60.0);
	w.add_ocean_cascade(sea, 120.0);
	double variance = 0.0;
	for (int i = 0; i < 1600; ++i) {
		const double h = w.ocean_height(2.2 * (i % 40), 2.2 * (i / 40));
		variance += h * h / 1600.0;
	}
	const HullMesh hull = make_ship_hull(ShipHullShape());
	w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
	w.estimate_mmg(0, 3.5);
	w.enable_mmg(0, 3.5);
	w.body(0).far_waves = false;
	const auto run = [&](double seconds) {
		const double z = w.body(0).state.centre_of_mass.z;
		for (int i = 0; i < int(seconds * 60.0); ++i) {
			w.step();
		}
		return (z - w.body(0).state.centre_of_mass.z) / seconds;
	};
	run(120.0);
	const double knots = run(120.0) * 1.94384;
	std::printf("INFO stopped 60 m ship, waves Hs %.1f m from astern: carried along at %.2f kn\n", 4.0 * std::sqrt(variance), knots);
	check(knots > 0.0 && knots < 3.3, "waves carry a stopped ship along slowly (kn)", knots, 3.3);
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

// Weather change: clearing the cascades flattens the sea; re-adding the same cascades later
// gives exactly the sea a world that never cleared them has at that time.
void test_clear_ocean_cascades() {
	World a = wave_world({ 0, 0, 0 });
	World b = wave_world({ 0, 0, 0 });
	for (int i = 0; i < 600; ++i) {
		a.step();
		b.step();
	}
	const std::vector<double> offsets = b.ocean_time_offsets();
	std::vector<ocean::CascadeParams> params;
	for (int i = 0; i < b.ocean().cascade_count(); ++i) {
		params.push_back(b.ocean().cascade(i).params());
	}
	b.clear_ocean_cascades();
	check(b.ocean().cascade_count() == 0 && b.ocean_height(13.0, -7.0) == 0.0, "cleared ocean is flat");
	for (size_t i = 0; i < params.size(); ++i) {
		b.add_ocean_cascade(params[i], offsets[i]);
	}
	// Both evaluate the sea at the start of each step: compare from the next step on.
	for (int i = 0; i < 60; ++i) {
		a.step();
		b.step();
	}
	double worst = 0.0;
	for (int k = 0; k < 20; ++k) {
		const double x = 37.0 * k - 300.0, z = 11.0 * k * k - 150.0;
		worst = std::max(worst, std::fabs(a.ocean_height(x, z) - b.ocean_height(x, z)));
	}
	check(worst < 1e-9, "re-added cascades match the uncleared sea", worst, 1e-9);
	check(same_state(a.body(0).state, b.body(0).state), "ship's motion is bit-identical after the rebuild");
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

// What is drawn: poses interpolated to render_time(), whatever the frame rate; callbacks and
// callers that step by hand see the current state.
void test_render_clock() {
	const double frame = 1.0 / 144.0; // not a multiple of the step
	World w = wave_world({ 0, 0, 0 });
	World same = wave_world({ 0, 0, 0 });
	int before = 0, after = 0;
	bool current = true;
	double last = 0.0, uneven = 0.0, pose = 0.0;
	for (int i = 0; i < 300; ++i) {
		const auto check_current = [&] {
			Vec3 p;
			Quat q;
			w.render_pose(0, p, q);
			current = current && w.render_time() == w.time() && length(p - w.body(0).hull_origin()) < 1e-12;
		};
		w.advance(
				frame, 0, [&](double) { ++before; check_current(); }, [&](double) { ++after; check_current(); });
		if (i >= 2) { // the first frame starts at 0, not a step before it
			uneven = std::max(uneven, std::abs(w.render_time() - last - frame));
		}
		last = w.render_time();
		const HullBody &b = w.body(0);
		const double a = w.interpolation_alpha();
		const Vec3 o0 = b.previous.centre_of_mass - b.previous.orientation.to_mat3() * b.centre_of_mass_hull;
		Vec3 p;
		Quat q;
		w.render_pose(0, p, q);
		pose = std::max(pose, length(p - (o0 + (b.hull_origin() - o0) * a)));
	}
	while (same.step_count() < w.step_count()) {
		same.step();
	}
	check(before == w.step_count() && after == w.step_count(), "advance(): callbacks run once per step", before, double(w.step_count()));
	check(current, "callbacks see the current state at any frame rate");
	check(uneven < 1e-12, "render time moves one frame per frame at 144 fps (s)", uneven, 1e-12);
	check(pose < 1e-12, "poses are interpolated to the render time (m)", pose, 1e-12);
	check(same_state(w.body(0).state, same.body(0).state), "advance() with callbacks = bare steps, bit for bit");
	check(same.render_time() == same.time(), "after a bare step() the render time is now", same.render_time(), same.time());
	World slow = wave_world({ 0, 0, 0 });
	check(slow.advance(10.0, 5) == 5 && slow.interpolation_alpha() < 1.0, "a long stall is dropped, not piled up", slow.interpolation_alpha(), 1.0);
}

// The speed control. A step costs `cost` s and drawing `draw` s; returns the frame times' and the
// simulated times' behaviour once settled.
struct Paced {
	double speed, frame, uneven;
};
Paced run_paced(Pacer &p, double cost, double draw, int frames) {
	const double dt = 1.0 / 120.0;
	double frame = draw, left = 0.0, sim = 0.0, real = 0.0, lo = 1e300, hi = 0.0;
	for (int i = 0; i < frames; ++i) {
		const double run = p.frame(frame, dt);
		const double per_second = run / frame;
		left += run;
		const int n = int(left / dt);
		left -= n * dt;
		p.ran(n, n * cost);
		if (i >= frames / 2) {
			sim += run;
			real += frame;
			lo = std::min(lo, per_second);
			hi = std::max(hi, per_second);
		}
		frame = draw + n * cost;
	}
	return { sim / real, frame, hi - lo };
}

void test_speed_control() {
	// Real time is exactly real time, and long frames are capped, whatever a step costs.
	Pacer one;
	bool exact = true;
	for (int i = 0; i < 100; ++i) {
		one.ran(2, 0.05);
		exact = exact && one.frame(1.0 / 60.0, 1.0 / 120.0) == 1.0 / 60.0;
	}
	check(exact, "speed 1x: simulated time is real time exactly");
	check(one.frame(5.0, 1.0 / 120.0) == Pacer::MAX_FRAME, "a 5 s stall is cut to 0.1 s");

	Pacer fast;
	fast.set_speed(10.0);
	const double first = fast.frame(1.0 / 60.0, 1.0 / 120.0) * 60.0;
	check(first > 1.0 && first < 2.0, "10x comes on gradually", first, 2.0);
	Paced r = run_paced(fast, 1e-4, 1.0 / 60.0, 600);
	check(std::abs(r.speed - 10.0) < 1e-9 && std::abs(fast.reached() - 10.0) < 0.01, "10x is reached when steps are cheap", r.speed, 10.0);

	// Too expensive for 10x: an even, lower speed and no spiral, though 10x would need 1.2 s of
	// physics per second.
	Pacer held;
	held.set_speed(10.0);
	r = run_paced(held, 1e-3, 0.03, 1200);
	check(r.speed > 3.5 && r.speed < 4.5, "too slow for 10x: runs at what it can afford (~4.2x)", r.speed, 4.2);
	check(r.uneven < 0.01, "and evenly from frame to frame", r.uneven, 0.01);
	check(r.frame < 0.065, "frames don't grow without limit (s)", r.frame, 0.065);
	check(std::abs(held.reached() - r.speed) < 0.1, "and says so", held.reached(), r.speed);

	held.set_speed(0.0);
	check(held.frame(0.03, 1.0 / 120.0) == 0.0 && held.reached() == 0.0, "paused: no time passes");
	held.set_speed(1.0);
	check(held.frame(0.03, 1.0 / 120.0) == 0.03, "and real time at once afterwards");

	// Fast-forward takes the same steps: the ship ends up exactly where bare steps put her.
	World w = wave_world({ 0, 0, 0 }), same = wave_world({ 0, 0, 0 });
	w.pace.limited = false;
	w.pace.set_speed(10.0);
	for (int i = 0; i < 20; ++i) {
		w.run_frame(1.0 / 60.0);
	}
	while (same.step_count() < w.step_count()) {
		same.step();
	}
	check(w.time() > 3.3 && same_state(w.body(0).state, same.body(0).state), "10x = the same steps, bit for bit", w.time(), 3.33);
	const double before = w.render_time();
	w.pace.set_speed(0.0);
	check(w.run_frame(1.0 / 60.0) == 0 && w.render_time() == before, "paused: what is drawn stands still");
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

	// Lying along Z, the bow is at +Z (Blender's Front view) whichever end is finer.
	const MeshHullResult rf = hull_from_triangles(game_model(ship, shape.depth, M_PI, {}, true, true), opt);
	check(rf.ok && rf.bow == BowAxis::PlusZ && rf.finer_end == BowAxis::PlusZ && !rf.bow_guessed, "fine bow at +Z: bow at +Z");
	const MeshHullResult rs = hull_from_triangles(game_model(ship, shape.depth, 0.0, {}, true, true), opt);
	check(rs.ok && rs.bow == BowAxis::PlusZ && rs.finer_end == BowAxis::MinusZ && !rs.bow_guessed, "fine stern at -Z: bow still at +Z");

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

void test_rudder_astern() {
	MmgCoefficients c = mmg_estimate(6.0, 2.2, 0.55, 0.65);
	c.rudder_area = 0.1;
	MmgInput in;
	in.length = 6.0;
	in.draft = 0.55;
	in.rudder = 0.3;
	in.u = 2.0;
	const double ahead = mmg_forces(c, in).rudder_force;
	in.u = -2.0;
	const double astern = mmg_forces(c, in).rudder_force;
	check(ahead > 0.0 && astern < 0.0, "rudder going astern: pushes the other way (N)", astern, ahead);
	// Amidships she can only lose energy to it, whichever way she goes.
	bool loses = true;
	in.rudder = 0.0;
	for (double u : { -3.0, -1.0, 1.0, 3.0 }) {
		for (double v : { -1.0, 1.0 }) {
			in.u = u;
			in.v = v;
			loses = loses && mmg_forces(c, in).rudder_force * v > 0.0; // + force is to port
		}
	}
	check(loses, "rudder amidships resists sideways motion, ahead and astern");
}

// A small boat of five big quads, each split along the same diagonal going round her: a twisted
// side then bulges on one hand and is hollow on the other, as in any model made of quads.
std::vector<Vec3> quad_boat() {
	const Vec3 bow[4] = { { -0.25, 1, -3 }, { -0.1, 0, -2.6 }, { 0.1, 0, -2.6 }, { 0.25, 1, -3 } };
	const Vec3 stern[4] = { { -1.1, 1, 3 }, { -0.9, 0, 3 }, { 0.9, 0, 3 }, { 1.1, 1, 3 } };
	std::vector<Vec3> out;
	auto quad = [&](const Vec3 &a, const Vec3 &b, const Vec3 &c, const Vec3 &d) {
		for (const Vec3 &p : { a, b, c, a, c, d }) {
			out.push_back(p);
		}
	};
	for (int i = 0; i < 3; ++i) {
		quad(bow[i], bow[i + 1], stern[i + 1], stern[i]);
	}
	quad(bow[0], bow[1], bow[2], bow[3]);
	quad(stern[0], stern[1], stern[2], stern[3]);
	return out;
}

void test_small_boat_upright() {
	const MeshHullResult r = hull_from_triangles(quad_boat(), MeshHullOptions());
	check(r.ok && r.hull.closure_error() < 1e-9, "small boat of quads: closed hull");
	HullMesh other = r.hull;
	for (Vec3 &v : other.vertices) {
		v.x = -v.x;
	}
	other.flip_winding();
	const LoadingEstimate e = estimate_loading(r.hull, 0.55);
	const double mirrored = evaluate_loading(other, 0.55, e.centre_of_gravity).gm;
	check(std::abs(e.gm - mirrored) < 0.01, "small boat: same stability to either side (m)", e.gm, mirrored);
	World w;
	const int id = w.add_hull_body(r.hull, e.mass, e.centre_of_gravity, e.gyration, { 0, -0.55, 0 }, 0.0);
	double most = 0.0;
	for (int i = 0; i < 30 * 60; ++i) {
		w.step();
		most = std::max(most, std::abs(std::asin((w.body(id).rotation() * Vec3{ 1, 0, 0 }).y)) * 180.0 / M_PI);
	}
	check(most < 1.0, "small boat stays upright in still water (deg)", most, 1.0);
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


// Turbulence sources and spray (step 6) on the ship hull: at rest, and under way after 60 s of
// thrust (bow toward -z, thrust point near the stern).
World ship_under_way(double thrust, double seconds, double spray_threshold = 1.2) {
	World w;
	const HullMesh hull = make_ship_hull(ShipHullShape());
	const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
	w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
	w.body(0).external_force_hull = { 0, 0, -thrust };
	w.body(0).external_point_hull = { 0, 2.0, 25.0 };
	w.body(0).spray.threshold_speed = spray_threshold;
	for (int i = 0; i < int(seconds * 120); ++i) {
		w.step();
	}
	return w;
}

void test_turbulence_sources() {
	const double cell = 0.5;
	constexpr int S = marisim::ocean::TurbulencePatch::STRIDE;
	{
		World w = ship_under_way(0.0, 5.0);
		const auto p = hull_turbulence_patch(w.body(0), cell, hull_pressure_patch(w.body(0), cell));
		double foam = 0.0;
		for (size_t k = 0; k < p.data.size(); k += S) {
			foam = std::max(foam, double(p.data[k]));
		}
		check(foam < 0.02, "turbulence sources: a hull at rest makes (almost) no foam (1/s)", foam, 0.02);
		check(w.spray().particles().empty(), "spray: none from a hull at rest");
	}
	// A low spray threshold (a light, fast boat's setting) so this slow test ship throws some.
	World w = ship_under_way(1e6, 60.0, 0.3);
	const HullBody &b = w.body(0);
	const double speed = length(b.state.velocity);
	const auto p = hull_turbulence_patch(b, cell, hull_pressure_patch(b, cell));
	// Foam by region along the hull (bow at the most negative z of the waterline).
	double zmin = 1e9, zmax = -1e9;
	for (const WaterlineSegment &s : b.last.waterline) {
		zmin = std::min({ zmin, s.a.z, s.b.z });
		zmax = std::max({ zmax, s.a.z, s.b.z });
	}
	const double len = zmax - zmin, zc = b.state.centre_of_mass.z;
	double bow = 0.0, mid = 0.0, ahead = 0.0, abeam = 0.0;
	double best_relax = 0.0, jet_x = 0.0, jet_z = 0.0;
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < p.width; ++i) {
			const float *d = &p.data[(size_t(j) * p.width + i) * S];
			const double x = (p.x0 + i + 0.5) * cell, z = (p.z0 + j + 0.5) * cell;
			if (z < zmin + 0.15 * len) {
				bow = std::max(bow, double(d[0]));
			} else if (std::abs(z - (zmin + 0.5 * len)) < 0.1 * len) {
				mid = std::max(mid, double(d[0]));
			}
			if (z < zmin - 3.0) {
				ahead = std::max(ahead, double(d[0]));
			}
			if (std::abs(x - b.state.centre_of_mass.x) > 12.0) {
				abeam = std::max(abeam, double(d[0]));
			}
			if (d[2] > best_relax) {
				best_relax = d[2];
				jet_x = d[3];
				jet_z = d[4];
			}
		}
	}
	std::printf("INFO under way at %.2f m/s: foam rate bow %.3f, midships %.3f /s; patch %dx%d\n", speed, bow, mid, p.width, p.height);
	check(bow > 2.0 * mid && bow > 0.1, "turbulence sources: bow foam > 2x midships", bow / std::max(mid, 1e-9), 2.0);
	check(ahead == 0.0 && abeam == 0.0, "turbulence sources: nothing ahead of the bow or far abeam");
	const TurbulenceSourceSettings &st = b.turbulence;
	const double va = speed * (1.0 - st.wake_fraction);
	const double jet = propeller_jet_speed(1e6, 0.35 * b.hull_depth, va, RHO);
	const double err = std::hypot(jet_x, jet_z - 0.6 * jet) / (0.6 * jet);
	check(best_relax > 0.8 * st.prop_relax && err < 0.02, "turbulence sources: propwash jet aft at 0.6 x actuator-disc speed (rel. err)", err, 0.02);
	(void)zc;

	// Spray from the bow under way: present, ballistic, deterministic.
	const auto &sp = w.spray().particles();
	double fore = 0.0, worst = 0.0;
	for (const SprayParticle &q : sp) {
		fore += (q.p0.z < zmin + 0.3 * len) ? 1.0 : 0.0;
		worst = std::max(worst, std::abs(w.spray().position(q, q.t0 + q.life).y - q.p0.y));
	}
	std::printf("INFO spray: %zu particles live, %.0f%% from the fore 30%%\n", sp.size(), 100.0 * fore / std::max<size_t>(1, sp.size()));
	check(sp.size() >= 5 && fore > 0.8 * sp.size(), "spray: thrown from the bow under way (fraction fore)", fore / std::max<size_t>(1, sp.size()), 0.8);
	check(worst < 1e-6, "spray: particles land back at their emission height (m)", worst, 1e-6);
	World w2 = ship_under_way(1e6, 60.0, 0.3);
	bool same = w2.spray().particles().size() == sp.size();
	for (size_t i = 0; same && i < sp.size(); ++i) {
		same = w2.spray().particles()[i].p0.x == sp[i].p0.x && w2.spray().particles()[i].v0.y == sp[i].v0.y;
	}
	check(same, "spray: bit-identical between runs");

	// Ballistics without drag: flight time 2 vy / g.
	SprayField f;
	SpraySettings ss;
	ss.drag = 0.0;
	ss.threshold_speed = 0.0;
	ss.scatter = 0.0;
	ss.carry = 0.0;
	double acc = 0.0;
	std::vector<WaterlineSegment> seg{ { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 0, -1 } } };
	f.emit(ss, seg, { 0, 0, 1 }, { 0, 0, -4.0 }, { 0, 0, 0 }, 1.0, 1.0, acc);
	const SprayParticle &q = f.particles().at(0);
	check(std::abs(q.life - 2.0 * q.v0.y / G) < 1e-9, "spray: drag-free flight time 2 vy / g (s)", q.life, 2.0 * q.v0.y / G);

	// Wind: the drop flies as a step-by-step solution of the same drag law says, carried downwind by
	// air that moves slower near the sea, and lands at the same moment as in still air.
	{
		ss.drag = 0.8;
		SprayField still, blown;
		blown.wind = { 12.0, 0.0, -9.0 };
		double acc1 = 0.0, acc2 = 0.0;
		still.emit(ss, seg, { 0, 0, 1 }, { 0, 0, -4.0 }, { 0, 0, 0 }, 1.0, 1.0, acc1);
		blown.emit(ss, seg, { 0, 0, 1 }, { 0, 0, -4.0 }, { 0, 0, 0 }, 1.0, 1.0, acc2);
		const SprayParticle &a = still.particles().at(0), &c = blown.particles().at(0);
		check(a.life == c.life && a.v0.x == c.v0.x && a.v0.z == c.v0.z, "spray: wind leaves launch and flight time alone");
		const Vec3 drift = blown.position(c, c.t0 + c.life) - still.position(a, a.t0 + a.life);
		check(drift.x > 0.5 && std::abs(drift.z / drift.x + 0.75) < 1e-9 && drift.y == 0.0, "spray: carried straight downwind (m)", drift.x, 0.5);
		const double air = c.wind.x / blown.wind.x;
		check(air > 0.6 && air < 1.0, "spray: less wind near the sea than 10 m up (ratio)", air, 1.0);
		Vec3 at = c.p0, v = c.v0;
		const int n = 200000;
		const double h = c.life / n;
		for (int i = 0; i < n; ++i) {
			const Vec3 acc_mid = (c.wind - (v + ((c.wind - v) * c.drag + Vec3{ 0, -G, 0 }) * (0.5 * h))) * c.drag + Vec3{ 0, -G, 0 };
			at += (v + acc_mid * (0.5 * h)) * h;
			v += acc_mid * h;
		}
		const double err = length(at - blown.position(c, c.t0 + c.life));
		check(err < 1e-6, "spray: flight in wind equals the integrated drag law (m)", err, 1e-6);

		// Opacity: full at the water, thinner the higher it gets, and it stays thin coming down.
		const double top = blown.position(c, c.t0 + c.apex_time).y - c.p0.y;
		check(blown.opacity(c, c.t0) == 1.0, "spray: opaque where it leaves the water");
		const double thin = blown.opacity(c, c.t0 + c.apex_time);
		check(std::abs(thin - std::exp(-top / ss.fade_height)) < 1e-12 && thin < 0.9, "spray: thins out with height", thin, 0.9);
		bool falling = true;
		for (int i = 1; i <= 50; ++i) {
			falling = falling && blown.opacity(c, c.t0 + c.life * i / 50.0) <= blown.opacity(c, c.t0 + c.life * (i - 1) / 50.0);
		}
		check(falling, "spray: never gets thicker again");
	}
	// The world hands its wind to the spray.
	{
		World e = box_world(2.0, T - 1.5, 0.0, HydroParams());
		e.body(0).state.velocity = { 0, -4.0, 0 };
		e.wind = { 0.0, 0.0, 14.0 };
		for (int i = 0; i < 60 && e.spray().particles().empty(); ++i) {
			e.step();
		}
		check(!e.spray().particles().empty() && e.spray().particles()[0].wind.z > 5.0, "spray: blown by the same wind as the ships");
	}

	// A box dropped onto the water slams: a burst of spray.
	World d = box_world(2.0, T - 1.5, 0.0, HydroParams());
	d.body(0).state.velocity = { 0, -4.0, 0 };
	size_t burst = 0;
	for (int i = 0; i < 60; ++i) {
		d.step();
		burst = std::max(burst, d.spray().particles().size());
	}
	std::printf("INFO slam: up to %zu spray particles in flight\n", burst);
	check(burst > 100, "spray: burst when a flat bottom slams (particles)", double(burst), 100);
}


// Far-field wave particles from a ship under way (step 8): emitted on the Kelvin cusp, and
// reflected by a quay 80 m off the track.
void test_far_waves() {
	auto run = [](bool quay) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.body(0).external_force_hull = { 0, 0, -1e6 };
		w.body(0).external_point_hull = { 0, 2.0, 25.0 };
		marisim::ocean::ObstacleField *f = new marisim::ocean::ObstacleField();
		f->init(-200.0, -800.0, 1.0, 400, 900, 30.0);
		if (quay) {
			f->add_polygon({ 80, -900, 300, -900, 300, 200, 80, 200 }, 1, 2.0);
		}
		f->finalize();
		w.obstacles = f;
		for (int i = 0; i < 120 * 120; ++i) {
			w.step();
		}
		return std::make_pair(std::move(w), f);
	};
	auto [w, f] = run(true);
	const auto &ps = w.far_waves().particles();
	int reflected = 0, inside = 0;
	for (const auto &p : ps) {
		reflected += p.bounces > 0 ? 1 : 0;
		double x, z;
		w.far_waves().centre(p, w.time(), x, z);
		inside += x > 81.0 ? 1 : 0;
	}
	std::printf("INFO far waves: %zu particles, %d reflected off the quay, ship at %.2f m/s\n", ps.size(), reflected, length(w.body(0).state.velocity));
	check(ps.size() > 100 && reflected > 10, "far waves: emitted under way and reflected by a quay (reflected)", reflected, 10);
	check(inside == 0, "far waves: none inside the quay", inside, 0);
	auto [w2, f2] = run(true);
	check(w2.far_waves().height(40.0, -200.0, w2.time()) == w.far_waves().height(40.0, -200.0, w.time()), "far waves: bit-identical between runs");
	delete f;
	delete f2;
}


// MMG (step 9) on its own: KVLCC2 at full scale (L 320 m, B 58 m, d 20.8 m, 312 600 m^3,
// x_G 11.2 m), 3-DOF equations of Yasukawa & Yoshimura (2015), RK4. Published: service speed
// 15.5 kn at 1.78 rps; 35 deg turning advance ~3.1 L, tactical diameter ~3.3 L; 10/10
// zig-zag first overshoot ~8 deg.
struct Mmg3 {
	double x = 0, y = 0, psi = 0, u = 0, v = 0, r = 0; // y: starboard, psi: bow to starboard
};

struct MmgShip {
	MmgCoefficients c;
	double L = 320.0, d = 20.8, rho = 1025.0;
	double m = 1025.0 * 312600.0, xg = 11.2, izg = 0.0;
	double mx = 0, my = 0, jz = 0;
	MmgShip() {
		izg = m * (0.25 * L) * (0.25 * L);
		mmg_added_mass(c, L, d, rho, mx, my, jz);
	}
	void deriv(const Mmg3 &s, double rpm, double rudder, Mmg3 &ds) const {
		MmgInput in;
		in.u = s.u;
		in.v = s.v;
		in.r = s.r;
		in.rpm = rpm;
		in.rudder = rudder;
		in.length = L;
		in.draft = d;
		const MmgOutput f = mmg_forces(c, in);
		// (m + mx) u' - (m + my) v r - xG m r^2 = X
		// (m + my) v' + (m + mx) u r + xG m r' = Y
		// (IzG + xG^2 m + Jz) r' + xG m (v' + u r) = N
		const double a11 = m + my, a12 = xg * m, a21 = xg * m, a22 = izg + xg * xg * m + jz;
		const double b1 = f.Y - (m + mx) * s.u * s.r;
		const double b2 = f.N - xg * m * s.u * s.r;
		const double det = a11 * a22 - a12 * a21;
		ds.u = (f.X + (m + my) * s.v * s.r + xg * m * s.r * s.r) / (m + mx);
		ds.v = (b1 * a22 - a12 * b2) / det;
		ds.r = (a11 * b2 - a21 * b1) / det;
		ds.x = s.u * std::cos(s.psi) - s.v * std::sin(s.psi);
		ds.y = s.u * std::sin(s.psi) + s.v * std::cos(s.psi);
		ds.psi = s.r;
	}
	void step(Mmg3 &s, double rpm, double rudder, double h) const {
		Mmg3 k1, k2, k3, k4, t;
		auto add = [](const Mmg3 &a, const Mmg3 &b, double f) {
			Mmg3 o;
			o.x = a.x + f * b.x;
			o.y = a.y + f * b.y;
			o.psi = a.psi + f * b.psi;
			o.u = a.u + f * b.u;
			o.v = a.v + f * b.v;
			o.r = a.r + f * b.r;
			return o;
		};
		deriv(s, rpm, rudder, k1);
		deriv(add(s, k1, 0.5 * h), rpm, rudder, k2);
		deriv(add(s, k2, 0.5 * h), rpm, rudder, k3);
		deriv(add(s, k3, h), rpm, rudder, k4);
		t = add(s, k1, h / 6.0);
		t = add(t, k2, h / 3.0);
		t = add(t, k3, h / 3.0);
		s = add(t, k4, h / 6.0);
	}
};

void test_mmg_kvlcc2() {
	const MmgShip ship;
	const double rpm = 1.78 * 60.0, h = 0.5, deg = M_PI / 180.0;
	// Self-propulsion: steady speed at the service rpm.
	Mmg3 s;
	s.u = 7.0;
	for (int i = 0; i < 4000; ++i) {
		ship.step(s, rpm, 0.0, h);
	}
	const double service = 15.5 * 0.5144;
	std::printf("INFO MMG KVLCC2: steady %.2f m/s at 1.78 rps (service speed %.2f)\n", s.u, service);
	check(std::abs(s.u / service - 1.0) < 0.1, "MMG: KVLCC2 self-propulsion speed at 1.78 rps (m/s)", s.u, service);

	// Turning circle, 35 deg to starboard at 2.32 deg/s from steady approach.
	Mmg3 t = s;
	t.x = t.y = t.psi = 0.0;
	double rudder = 0.0, advance = 0.0, tactical = 0.0;
	for (int i = 0; i < 4000 && t.psi < M_PI * 1.01; ++i) {
		rudder = std::min(35.0 * deg, rudder + 2.32 * deg * h);
		ship.step(t, rpm, rudder, h);
		if (advance == 0.0 && t.psi >= 0.5 * M_PI) {
			advance = t.x;
		}
		if (t.psi >= M_PI) {
			tactical = t.y;
		}
	}
	std::printf("INFO MMG KVLCC2 35 deg turn: advance %.2f L, tactical diameter %.2f L\n", advance / ship.L, tactical / ship.L);
	check(advance / ship.L > 2.7 && advance / ship.L < 3.6 && tactical / ship.L > 2.8 && tactical / ship.L < 3.9,
			"MMG: KVLCC2 35 deg turning circle (advance / L ~3.1)", advance / ship.L, 3.1);

	// 10/10 zig-zag.
	Mmg3 z = s;
	z.x = z.y = z.psi = 0.0;
	double target = 10.0 * deg, overshoot1 = -1.0;
	rudder = 0.0;
	int switches = 0;
	double peak = 0.0;
	for (int i = 0; i < 4000 && switches < 2; ++i) {
		rudder += std::clamp(target - rudder, -2.32 * deg * h, 2.32 * deg * h);
		ship.step(z, rpm, rudder, h);
		if (switches == 1) {
			peak = std::max(peak, z.psi / deg - 10.0);
		}
		if ((target > 0 && z.psi >= 10.0 * deg) || (target < 0 && z.psi <= -10.0 * deg)) {
			target = -target;
			if (++switches == 2) {
				overshoot1 = peak;
			}
		}
	}
	std::printf("INFO MMG KVLCC2 10/10 zig-zag: first overshoot %.1f deg\n", overshoot1);
	check(overshoot1 > 4.0 && overshoot1 < 12.0, "MMG: KVLCC2 10/10 zig-zag first overshoot (deg, published ~8)", overshoot1, 8.0);
}


// MMG in the full 6-DOF physics (step 9): the 60 m test ship under its own propeller and
// rudder, triangle buoyancy for heave/roll/pitch.
void test_mmg_in_world() {
	auto make = []() {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.enable_mmg(0, 3.5);
		w.body(0).propulsion.rpm_target = w.body(0).propulsion.max_rpm;
		return w;
	};
	World w = make();
	for (int i = 0; i < 120 * 150; ++i) {
		w.step();
	}
	const HullBody &b = w.body(0);
	const double speed = length(b.state.velocity);
	// Heading, bow to starboard positive: forward is -(rotation column z).
	const double yaw = std::atan2(-b.rotation().m[0][2], b.rotation().m[2][2]) * 180.0 / M_PI;
	const double fr = speed / std::sqrt(G * b.hull_length);
	std::printf("INFO MMG ship: %.2f m/s (Fr %.2f) at %.0f rpm, thrust %.0f kN, heading drift %.3f deg\n", speed, fr, b.propulsion.rpm,
			b.propulsion.last.thrust / 1e3, yaw);
	check(fr > 0.12 && fr < 0.3, "MMG ship: full ahead reaches a service Froude number", fr, 0.2);
	check(std::abs(yaw) < 0.5 && std::abs(b.propulsion.v) < 0.05, "MMG ship: holds a straight course with the rudder amidships (deg)", yaw, 0.5);

	// Hard to starboard: a steady turn, upright.
	World t = w;
	t.body(0).propulsion.rudder_target = t.body(0).propulsion.max_rudder;
	const Vec3 start = t.body(0).state.centre_of_mass;
	double max_heel = 0.0, advance = 0.0, tactical = 0.0, heading = 0.0, last = 0.0, turn_heel = 0.0;
	for (int i = 0; i < 120 * 400 && heading < 180.0; ++i) {
		t.step();
		const Mat3 r = t.body(0).rotation();
		double hd = std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI; // bow to starboard positive
		if (hd < last - 180.0) {
			hd += 360.0;
		}
		heading = std::max(heading, hd);
		last = hd;
		const Vec3 p = t.body(0).state.centre_of_mass - start;
		if (advance == 0.0 && heading >= 90.0) {
			advance = -p.z;
		}
		if (heading >= 180.0) {
			tactical = p.x;
		}
		max_heel = std::max(max_heel, std::abs(heel_deg(t.body(0))));
		if (heading > 120.0 && heading < 170.0) {
			turn_heel = heel_deg(t.body(0)); // steady turn
		}
	}
	const double L = t.body(0).hull_length;
	std::printf("INFO MMG ship 35 deg turn: advance %.2f L, tactical diameter %.2f L, max heel %.1f deg, steady heel %.2f deg\n", advance / L, tactical / L, max_heel, turn_heel);
	check(advance / L > 2.0 && advance / L < 5.0 && tactical / L > 2.0 && tactical / L < 5.5, "MMG ship: 35 deg turning circle (advance / L)", advance / L, 3.0);
	check(max_heel < 15.0, "MMG ship: stays upright in the turn (deg)", max_heel, 15.0);
	// Steady turn: outward heel tan(phi) = V^2 (KG - T/2) / (g R GM); ~1-3 deg here. The heel
	// sign: turning to starboard, a ship heels to port.
	check(std::abs(turn_heel) > 0.5 && std::abs(turn_heel) < 6.0, "MMG ship: heels outward in a steady turn (deg)", turn_heel, 2.0);

	World a = make(), c = make();
	for (int i = 0; i < 1200; ++i) {
		a.body(0).propulsion.rudder_target = (i / 400) % 2 ? 0.3 : -0.3;
		c.body(0).propulsion.rudder_target = (i / 400) % 2 ? 0.3 : -0.3;
		a.step();
		c.step();
	}
	check(same_state(a.body(0).state, c.body(0).state), "MMG ship: bit-identical between runs");
}


// Restricted water: hull coefficients from dimensions, shallow-water hull forces, squat, banks.
void test_restricted_water() {
	// Clarke's estimate against KVLCC2's measured coefficients (L 320, B 58, T 20.8, Cb 0.81).
	const MmgCoefficients kv;
	const MmgCoefficients e = mmg_estimate(320.0, 58.0, 20.8, 0.81);
	std::printf("INFO KVLCC2 estimated: Yv %.3f (%.3f) Yr %.3f (%.3f) Nv %.3f (%.3f) Nr %.4f (%.4f) my %.3f (%.3f) Jz %.4f (%.4f)\n", e.Yv, kv.Yv, e.Yr, kv.Yr,
			e.Nv, kv.Nv, e.Nr, kv.Nr, e.my, kv.my, e.Jz, kv.Jz);
	check(std::abs(e.Yv / kv.Yv - 1.0) < 0.3 && std::abs(e.Nv / kv.Nv - 1.0) < 0.15 && std::abs(e.Nr / kv.Nr - 1.0) < 0.15,
			"estimated hull derivatives match KVLCC2 (Yv, Nv, Nr)", e.Nv / kv.Nv, 1.0);
	check(e.Yr > 0.0 && std::abs(e.my / kv.my - 1.0) < 0.2 && std::abs(e.Jz / kv.Jz - 1.0) < 0.25, "estimated Yr sign, added mass and inertia");

	const ShallowFactors deep = shallow_factors(1e4, 3.5, 12.0, 0.7), sh = shallow_factors(1.2 * 3.5, 3.5, 12.0, 0.7);
	check(deep.sway == 1.0 && sh.sway > 2.5 && sh.yaw > 1.3, "shallow water strengthens the hull forces (h/T 1.2)", sh.sway, 2.5);

	// A coaster with estimated coefficients, steaming in water of a given depth.
	auto ship = [](double depth_m, ocean::ObstacleField *f, double com_z = 1.0) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, com_z }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		f->init(-3000.0, -6000.0, 4.0, 1500, 2000, depth_m);
		f->finalize();
		w.obstacles = f;
		w.body(0).propulsion.rpm_target = w.body(0).propulsion.max_rpm;
		for (int i = 0; i < 120 * 120; ++i) {
			w.step();
		}
		return w;
	};
	ocean::ObstacleField fd, fs;
	World d = ship(500.0, &fd), sw = ship(5.0, &fs);
	const Propulsion &ps = sw.body(0).propulsion;
	const double vol = sw.body(0).mass / RHO;
	const double expect = squat(vol, sw.body(0).hull_length, ps.u, 5.0);
	const double drop = d.body(0).state.centre_of_mass.y - sw.body(0).state.centre_of_mass.y;
	std::printf("INFO squat in 5 m of water at %.2f m/s: ICORELS %.2f m, simulated sinkage %.2f m (deep-water speed %.2f m/s)\n", ps.u, expect, drop,
			d.body(0).propulsion.u);
	check(expect > 0.1 && std::abs(drop / expect - 1.0) < 0.35, "squat: the hull sinks by the ICORELS amount", drop, expect);
	check(ps.u < d.body(0).propulsion.u, "slower in shallow water", ps.u, d.body(0).propulsion.u);
	check(d.body(0).propulsion.squat < 0.02, "no squat in deep water", d.body(0).propulsion.squat, 0.02);

	// Turning circles: deep vs h/T 1.3, on an even keel (centre of gravity 5 m aft of midship;
	// the default test hull trims 2-3 deg by the bow, which would ground it).
	auto turn = [](World w) {
		w.body(0).propulsion.rudder_target = w.body(0).propulsion.max_rudder;
		const Vec3 start = w.body(0).state.centre_of_mass;
		double heading = 0.0, last = 0.0, tactical = 0.0;
		for (int i = 0; i < 120 * 900 && heading < 180.0; ++i) {
			w.step();
			const Mat3 r = w.body(0).rotation();
			double hd = std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI;
			if (hd < last - 180.0) {
				hd += 360.0;
			}
			heading = std::max(heading, hd);
			last = hd;
			if (heading >= 180.0) {
				tactical = (w.body(0).state.centre_of_mass - start).x;
			}
		}
		return tactical / w.body(0).hull_length;
	};
	ocean::ObstacleField f13;
	ocean::ObstacleField flv;
	World level = ship(500.0, &flv, 5.0);
	World s13 = ship(1.3 * 3.5, &f13, 5.0);
	const double td_deep = turn(level), td_shallow = turn(s13);
	std::printf("INFO 35 deg turn, estimated coaster: tactical diameter %.2f L deep, %.2f L at h/T 1.3\n", td_deep, td_shallow);
	check(td_deep > 1.8 && td_deep < 5.0, "estimated coaster turns in 1.8-5 L (deep)", td_deep, 3.0);
	check(td_shallow > 1.25 * td_deep && td_shallow < 2.5 * td_deep, "shallow water (h/T 1.3): a turn 1.25-2.5x wider", td_shallow / td_deep, 1.25);

	// 10/10 zig-zag, deep: first overshoot.
	{
		World z = d;
		Propulsion &p = z.body(0).propulsion;
		const double ten = 10.0 * M_PI / 180.0;
		double sign = 1.0, overshoot = 0.0, first = -1.0;
		p.rudder_target = ten;
		int switches = 0;
		for (int i = 0; i < 120 * 400 && switches < 3; ++i) {
			z.step();
			const Mat3 r = z.body(0).rotation();
			const double hd = std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI;
			if (sign > 0.0 && hd >= 10.0) {
				sign = -1.0;
				p.rudder_target = -ten;
				++switches;
			} else if (sign < 0.0 && hd <= -10.0) {
				sign = 1.0;
				p.rudder_target = ten;
				++switches;
			}
			if (switches == 1) {
				overshoot = std::max(overshoot, hd - 10.0);
			} else if (switches == 2 && first < 0.0) {
				first = overshoot;
			}
		}
		std::printf("INFO 10/10 zig-zag, estimated coaster: first overshoot %.1f deg\n", first);
		check(first > 0.5 && first < 15.0, "10/10 zig-zag first overshoot 0.5-15 deg", first, 15.0);
	}

	// Bank: a quay wall to starboard, the ship running parallel half a beam off it.
	ocean::ObstacleField wall;
	wall.init(-200.0, -200.0, 1.0, 400, 400, 10.0);
	wall.add_polygon({ 12.0, -200.0, 200.0, -200.0, 200.0, 200.0, 12.0, 200.0 }, 1, 2.0);
	wall.finalize();
	BankInput bi;
	bi.mid = { 0.0, 0.0, 0.0 };
	bi.fwd = { 0.0, 0.0, -1.0 };
	bi.stbd = { 1.0, 0.0, 0.0 };
	bi.speed = 3.0;
	bi.depth = 10.0;
	Vec3 fb;
	double nb = 0.0;
	bank_forces(wall, bi, fb, nb);
	std::printf("INFO bank, 6 m off a quay at 3 m/s: %.0f kN toward it, yaw moment %.0f kN m\n", fb.x / 1e3, nb / 1e3);
	check(fb.x > 0.0 && nb < 0.0, "bank: pulled toward the quay, bow pushed away", fb.x, 0.0);
	Vec3 fb2;
	double nb2 = 0.0;
	bi.mid = { -20.0, 0.0, 0.0 };
	bank_forces(wall, bi, fb2, nb2);
	check(fb2.x > 0.0 && fb2.x < 0.2 * fb.x, "bank effect fades with distance", fb2.x / fb.x, 0.2);
}

// Added mass in heave and roll; wind on the windage; mean wave drift.
void test_added_mass_and_weather() {
	// Free decay on the hydrostatics box: added mass (MMG bodies) lengthens heave by sqrt(2)
	// (a33 = m) and roll by sqrt(1.2).
	auto period = [](bool mmg, double heel, bool roll) {
		World w = box_world(2.0, roll ? T : T + 0.1, heel, no_damping());
		if (mmg) {
			w.enable_mmg(0, T);
		}
		std::vector<double> s;
		for (int i = 0; i < 120 * 60; ++i) {
			w.step();
			s.push_back(roll ? heel_deg(w.body(0)) : w.body(0).state.centre_of_mass.y);
		}
		return measure_period(s, w.fixed_dt());
	};
	const double h0 = period(false, 0.0, false), h1 = period(true, 0.0, false);
	const double r0 = period(false, 5.0, true), r1 = period(true, 5.0, true);
	std::printf("INFO added mass: heave period %.2f -> %.2f s (x%.3f), roll %.2f -> %.2f s (x%.3f)\n", h0, h1, h1 / h0, r0, r1, r1 / r0);
	check(std::abs(h1 / h0 - std::sqrt(2.0)) < 0.05, "heave added mass = m: period x sqrt(2)", h1 / h0, std::sqrt(2.0));
	check(std::abs(r1 / r0 - std::sqrt(1.2)) < 0.03, "roll added inertia 0.2: period x sqrt(1.2)", r1 / r0, std::sqrt(1.2));

	// Wind 15 m/s from port (blowing toward +x), coaster at rest.
	auto ship = []() {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		return w;
	};
	World w = ship();
	w.wind = { 15.0, 0.0, 0.0 };
	const Vec3 start = w.body(0).state.centre_of_mass;
	double heel = 0.0;
	for (int i = 0; i < 120 * 120; ++i) {
		w.step();
		if (i == 120 * 20) {
			heel = heel_deg(w.body(0));
		}
	}
	const Mat3 r = w.body(0).rotation();
	const double yaw = std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI;
	const double drift = (w.body(0).state.centre_of_mass - start).x;
	const double expect = 0.5 * 1.225 * 0.9 * w.body(0).wind_lateral_area * 15.0 * 15.0;
	std::printf("INFO wind 15 m/s abeam from port: windage %.0f m^2 (est. %.0f kN), after 120 s drifted %.1f m to lee, heel %+.1f deg at 20 s, heading %+.1f deg\n",
			w.body(0).wind_lateral_area, expect / 1e3, drift, heel, yaw);
	check(drift > 5.0, "wind abeam: she drifts to leeward", drift, 5.0);
	check(heel < -0.1, "wind abeam: she heels to leeward (starboard down: heel_deg < 0)", heel, -0.1);
	check(yaw < -2.0, "superstructure aft: the bow comes up into the wind (to port)", yaw, -2.0);

	// Waves thrown back, Hs 3 m, travelling toward +x (beam on), before the sea has a spectrum:
	// one wave length of 60 m, five beams, which mostly passes under her.
	World d = ship();
	d.wave_hs = 3.0;
	d.wave_direction = { 1.0, 0.0, 0.0 };
	d.step();
	const double full = RHO * G * 9.0 / 16.0 * d.body(0).hull_length; // all of it thrown back
	const double part = d.body(0).drift_force.x / full;
	check(part > 0.005 && part < 0.05, "60 m waves on the beam: little is thrown back", part, 0.05);
	check(std::abs(d.body(0).drift_force.z) < 0.1 * d.body(0).drift_force.x, "beam on: pushed almost straight to leeward", d.body(0).drift_force.z, 0.1 * d.body(0).drift_force.x);
}

// The push of waves thrown back by the hull: strong for waves short against the hull, nothing
// for waves that lift a small boat bodily.
void test_wave_reflection() {
	check(std::abs(wave_reflection(1.0 / 1.5, 1.0) - 0.8969) < 1e-3, "reflection by a wall, 1.5 k d = 1 (Bessel tables)", wave_reflection(1.0 / 1.5, 1.0), 0.8969);
	check(std::abs(wave_reflection(2.0 / 1.5 - 1e-9, 1.0) - wave_reflection(2.0 / 1.5 + 1e-9, 1.0)) < 1e-6, "reflection: the two series meet");
	check(wave_reflection(0.05, 0.4) < 1e-3 && wave_reflection(20.0, 0.4) > 0.999, "reflection: none of long waves, all of short ones");

	// A 40 x 10 m box, 3 m deep, in 5 m waves: rho g Hs^2 / 16 per metre of side.
	const HullMesh box = make_box_hull(L, B, D);
	BodyKinematics k;
	k.rotation = Mat3();
	k.hull_origin = { 0, -T, 0 };
	k.centre_of_mass = { 0, -T / 2, 0 };
	HydroWorkspace ws;
	HydroResult r;
	compute_hydro_forces(box, k, FlatWater(0.0), no_damping(), 0.0, ws, r);
	const std::vector<ocean::WaveBand> bands{ { 2.0 * M_PI / 5.0, 1.0 } };
	WaveDriftInput in;
	in.hs = 0.4;
	in.direction = { 1, 0, 0 };
	in.bands = &bands;
	in.waterline = &r.waterline;
	in.forward = { 0, 0, -1 };
	in.length = L;
	in.beam = B;
	in.draft = T;
	in.rho_g = RHO * G;
	in.centre_of_mass = k.centre_of_mass;
	Vec3 f, tau;
	wave_drift_force(in, f, tau);
	const double exact = RHO * G * 0.16 / 16.0 * L;
	check(std::abs(f.x / exact - 1.0) < 0.01, "short waves on a box's side: rho g Hs^2 L / 16 (N)", f.x, exact);
	check(std::abs(tau.y) < 1e-6 * exact, "square on: no turning moment", tau.y, 1e-6 * exact);
	in.direction = { std::sqrt(0.5), 0, std::sqrt(0.5) };
	wave_drift_force(in, f, tau);
	check(std::abs(f.x / (0.5 * exact) - 1.0) < 0.01 && std::abs(f.z / (0.5 * exact * B / L) - 1.0) < 0.01, "at 45 degrees: half on the side, half on the end", f.x, 0.5 * exact);
}

// A 6 m open boat, engine off, in a 2 m sea goes round with the water and is not swept away.
void test_small_boat_in_waves() {
	ocean::CascadeParams sea;
	sea.tile_length_x = sea.tile_length_y = 88.0;
	sea.displacement_scale = 0.4;
	sea.wind_speed = 10.0;
	sea.wind_direction_deg = -90.0; // toward -z
	sea.fetch_length_km = 150.0;
	sea.seed_x = 1234;
	sea.seed_y = -4321;
	World w;
	w.add_ocean_cascade(sea, 120.0);
	w.wave_hs = 2.0;
	w.wave_direction = { 0, 0, -1 };
	ShipHullShape shape;
	shape.length = 6.0;
	shape.beam = 2.2;
	shape.depth = 1.0;
	const HullMesh hull = make_ship_hull(shape);
	w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 0.4), { 0, 0.42, 0 }, { 1.5, 1.56, 0.84 }, { 0, -0.4, 0 }, M_PI);
	w.estimate_mmg(0, 0.4);
	w.enable_mmg(0, 0.4);
	w.body(0).far_waves = false;
	double z = 0.0;
	for (int i = 0; i < 120 * 180; ++i) {
		w.step();
		if (i == 120 * 60) {
			z = w.body(0).state.centre_of_mass.z;
		}
	}
	const double drift = (z - w.body(0).state.centre_of_mass.z) / 120.0;
	const double up = (w.body(0).rotation() * Vec3{ 0, 1, 0 }).y;
	std::printf("INFO 6 m boat, 2 m waves: carried along at %.2f m/s\n", drift);
	check(std::abs(drift) < 1.0 && up > 0.5, "a small boat is not swept away by waves (m/s)", drift, 1.0);
}

std::vector<Shaft> twin(double offset) {
	Shaft port, stbd;
	port.position_hull = { -offset, 1.0, 25.0 };
	stbd.position_hull = { offset, 1.0, 25.0 };
	return { port, stbd };
}

// Any number of placed propellers, and what a modelled one says about itself.
void test_propellers() {
	auto run = [](std::vector<Shaft> shafts, bool match, int only = -1) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		HullBody &b = w.body(0);
		b.propulsion.draft = 3.5;
		std::vector<double> diameters;
		for (const Shaft &s : shafts) {
			diameters.push_back(s.diameter);
		}
		w.enable_mmg(0, 3.5, match ? matching_max_rpm(b, diameters) : 0.0);
		b.propulsion.shafts = shafts;
		list_units(b);
		if (only < 0) {
			order_ahead(b, 1.0);
		} else {
			order_unit(b, only, 1.0);
		}
		for (int i = 0; i < 120 * 400; ++i) {
			w.step();
		}
		return w;
	};
	auto shaft = [](double x, double diameter) {
		Shaft s;
		s.position_hull = { x, 1.0, 25.0 };
		s.diameter = diameter;
		return s;
	};
	auto heading = [](const World &w) {
		const Mat3 r = w.body(0).rotation();
		return std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI;
	};
	const double one = run({}, false).body(0).propulsion.u;
	const World four = run({ shaft(-4, 1.1), shaft(-1.5, 1.4), shaft(1.5, 1.4), shaft(4, 1.1) }, true);
	std::printf("INFO speed: estimated single propeller %.2f m/s, four smaller ones at %.0f rpm %.2f m/s\n", one,
			four.body(0).propulsion.max_rpm, four.body(0).propulsion.u);
	check(four.body(0).orders.units.size() == 4, "propellers: four of them are four engines", double(four.body(0).orders.units.size()), 4);
	check(std::abs(four.body(0).propulsion.u / one - 1.0) < 0.03, "propellers: four small ones drive her as fast as the estimated one",
			four.body(0).propulsion.u, one);
	check(std::abs(heading(four)) < 0.5, "propellers: all four ahead, she runs straight", heading(four), 0.0);
	const World same = run({ shaft(0, 0) }, false);
	check(std::abs(same.body(0).propulsion.u / one - 1.0) < 1e-6, "propellers: one placed on the centreline equals the unplaced one",
			same.body(0).propulsion.u, one);
	const World three = run({ shaft(-3, 1.4), shaft(0, 1.4), shaft(3, 1.4) }, true, 0);
	check(unit_side(three.body(0), three.body(0).orders.units[0]) == -1 && unit_side(three.body(0), three.body(0).orders.units[1]) == 0 &&
					unit_side(three.body(0), three.body(0).orders.units[2]) == 1,
			"propellers: port, centre and starboard of three");
	check(three.body(0).propulsion.shafts[1].rpm == 0.0 && heading(three) > 2.0, "propellers: the port one alone turns her to starboard",
			heading(three), 2.0);

	// Kicking her ahead against hard rudder, as in mooring: from rest, the wash over the rudder swings
	// her before she gathers way. Coasting past with the engine stopped, the same rudder does little.
	auto swing = [&](double way, bool kick) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		HullBody &b = w.body(0);
		list_units(b);
		b.state.velocity = { 0.0, 0.0, -way };
		b.propulsion.rudder = b.propulsion.max_rudder;
		order_helm(b, 1.0);
		order_ahead(b, kick ? 1.0 : 0.0);
		for (int i = 0; i < 120 * 30; ++i) {
			if (i == 120 * 15) {
				order_ahead(b, 0.0);
			}
			w.step();
		}
		return heading(w);
	};
	const double kicked = swing(0.0, true), coasting = swing(1.0, false);
	check(kicked > 10.0 && kicked > 3.0 * coasting, "kick ahead against hard rudder swings her from rest, far more than coasting", kicked, coasting);

	// One engine ahead and the other astern, hard rudder: a rudder behind the one going ahead feels its
	// wash, a rudder between them feels neither. And a rudder steers a ship that has no engine.
	auto rudder_force = [&](std::vector<Rudder> rudders, double way, bool engines) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		HullBody &b = w.body(0);
		if (engines) {
			b.propulsion.shafts = { shaft(-2.5, 1.8), shaft(2.5, 1.8) };
			b.propulsion.shafts[0].rpm = b.propulsion.shafts[0].rpm_target = b.propulsion.max_rpm;
			b.propulsion.shafts[1].rpm = b.propulsion.shafts[1].rpm_target = -b.propulsion.max_rpm;
		} else {
			b.propulsion.max_rpm = 0.0;
		}
		b.propulsion.rudders = rudders;
		b.propulsion.rudder = b.propulsion.rudder_target = b.propulsion.max_rudder;
		b.state.velocity = { 0.0, 0.0, -way };
		w.step();
		return b.propulsion.last.rudder_force;
	};
	auto rudder = [](double x) {
		Rudder r;
		r.position_hull = { x, 1.0, 27.0 };
		return r;
	};
	const double behind = rudder_force({ rudder(-2.5), rudder(2.5) }, 0.0, true), between = rudder_force({ rudder(0.0) }, 0.0, true);
	check(behind > 1e4 && std::abs(between) < 0.01 * behind, "rudders: each feels the propeller in front of it, none between two", behind, between);
	check(std::abs(rudder_force({}, 0.0, true) / behind - 1.0) < 1e-9, "rudders: not placed, there's one behind each propeller");
	check(rudder_force({ rudder(0.0) }, 3.0, false) > 1e4, "rudders: moving through the water steers without an engine",
			rudder_force({ rudder(0.0) }, 3.0, false), 1e4);

	{
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.enable_mmg(0, 3.5);
		w.body(0).propulsion.max_rpm = 0.0;
		list_units(w.body(0));
		order_helm(w.body(0), 1.0);
		w.step();
		check(w.body(0).orders.units.empty() && w.body(0).propulsion.rudder > 0.0, "rudders: the helm turns it without an engine");
	}

	// Three flat blades around a shaft tilted 8 degrees, slanted 30 degrees either way.
	const double tilt = 8.0 * M_PI / 180.0;
	const Vec3 at{ 2.0, 1.0, 25.0 }, axis{ 0.0, std::sin(tilt), -std::cos(tilt) };
	const Vec3 side{ 1.0, 0.0, 0.0 }, up = cross(axis, side);
	auto blades = [&](double slant, double shift) {
		std::vector<Vec3> tris;
		for (int k = 0; k < 3; ++k) {
			const double a = 2.0 * M_PI * k / 3.0;
			const Vec3 r = side * std::cos(a) + up * std::sin(a), t = cross(axis, r);
			const Vec3 chord = t * (0.3 * std::cos(slant)) + axis * (0.3 * std::sin(slant));
			const Vec3 o = at + side * shift;
			tris.insert(tris.end(), { o + r * 0.2 - chord, o + r * 1.2, o + r * 0.2 + chord });
		}
		return tris;
	};
	// Clockwise seen from astern moves a blade along +t: it screws forward when the leading edge
	// is the forward one.
	const PropellerShape right = measure_propeller(blades(0.5, 0.0), at, axis), left = measure_propeller(blades(-0.5, 0.0), at, axis);
	check(right.turn == 1 && left.turn == -1, "propeller shape: the slant of the blades gives the way they turn", right.turn, 1);
	check(std::abs(right.diameter - 2.4) < 1e-9, "propeller shape: diameter about a tilted shaft", right.diameter, 2.4);
	check(right.off_centre < 1e-9 && measure_propeller(blades(0.5, 9.0), at, axis).off_centre > 0.5, "propeller shape: an origin away from the shaft shows");
	check(measure_propeller(blades(0.0, 0.0), at, axis).turn == 0 && measure_propeller({}, at, axis).diameter == 0.0,
			"propeller shape: no slant, no answer");
}

// Gusts and shifts: strength and spectrum as published, travelling with the wind, repeatable.
void test_gusts() {
	const double U = 15.0;
	Gusts g;
	g.strength = 1.0;
	g.set_mean({ 0.0, 0.0, U }); // blowing toward +z: across is x
	double su = 0.0, sv = 0.0, uu = 0.0, vv = 0.0, turn = 0.0, step = 0.0, last = 0.0, top = 0.0;
	const int n = 20 * 3600; // 20 h, once a second
	for (int i = 0; i < n; ++i) {
		const Vec3 w = g.at({}, i);
		su += w.z;
		sv += w.x;
		uu += (w.z - U) * (w.z - U);
		vv += w.x * w.x;
		const double dir = std::atan2(w.x, w.z) * 180.0 / M_PI;
		turn += dir * dir;
		const double speed = std::hypot(w.x, w.z);
		top = std::max(top, speed);
		step = std::max(step, i > 0 ? std::abs(speed - last) : 0.0);
		last = speed;
	}
	const double sigma = std::sqrt(uu / n), across = std::sqrt(vv / n);
	const double intensity = 0.06 * (1.0 + 0.043 * U); // ISO 19901-1, the whole hour's spectrum
	std::printf("INFO gusts in 15 m/s: sigma %.2f m/s (ISO %.2f), top %.1f m/s, direction +-%.1f deg (1 sigma), fastest change %.2f m/s per s\n", sigma,
			intensity * U, top, std::sqrt(turn / n), step);
	check(std::abs(su / n - U) < 0.05 && std::abs(sv / n) < 0.05, "gusts: the mean wind stays the mean (m/s)", su / n, U);
	check(sigma > 0.75 * intensity * U && sigma < 1.05 * intensity * U, "gusts: turbulence intensity near ISO 19901-1's", sigma / U, intensity);
	check(std::abs(across / sigma / Gusts::ACROSS - 1.0) < 0.05, "gusts: across the wind 0.77 of along it", across / sigma, Gusts::ACROSS);
	// Variance the spectrum holds between the longest and shortest period, integrated finely.
	double var = 0.0;
	const double lo = std::log(1.0 / Gusts::LONGEST), hi = std::log(1.0 / Gusts::SHORTEST);
	for (int i = 0; i < 10000; ++i) {
		const double f = std::exp(lo + (hi - lo) * (i + 0.5) / 10000);
		var += Gusts::spectrum(f, U) * f * (hi - lo) / 10000;
	}
	check(std::abs(sigma / std::sqrt(var) - 1.0) < 0.05, "gusts: the sum of sines holds the spectrum's variance (sigma, m/s)", sigma, std::sqrt(var));
	const Vec3 here = g.at({ 40.0, 0.0, 0.0 }, 100.0), later = g.at({ 0.0, 0.0, 300.0 }, 100.0 + 300.0 / U);
	check(length(here - later) < 1e-9, "gusts: travel downwind with the mean wind (m/s)", length(here - later), 0.0);
	g.strength = 0.0;
	check(length(g.at({}, 5.0) - Vec3{ 0.0, 0.0, U }) == 0.0, "gusts: none at strength 0");
	g.strength = 1.0;
	g.set_mean({});
	check(length(g.at({}, 5.0)) == 0.0, "gusts: calm stays calm");

	// A ship lying stopped feels them, the same way every time.
	auto run = [](double strength) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		w.wind = { 15.0, 0.0, 0.0 };
		w.gusts.strength = strength;
		double least = 1e18, most = 0.0;
		for (int i = 0; i < 120 * 120; ++i) {
			w.step();
			const double f = length(w.body(0).wind_force);
			least = std::min(least, f);
			most = std::max(most, f);
		}
		return std::make_pair(w.body(0).state, most / least);
	};
	const auto a = run(1.0), b = run(1.0), steady = run(0.0);
	check(a.second > 1.3 * steady.second, "gusts: the push on a ship rises and falls (most / least)", a.second, steady.second);
	check(same_state(a.first, b.first), "gusts: bit-identical between runs");
}

// Thrusters: bow tunnel thruster, twin screws, azimuth drive.
void test_thrusters() {
	auto make = []() {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		return w;
	};
	auto yaw_deg = [](const World &w) {
		const Mat3 r = w.body(0).rotation();
		return std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI; // bow to starboard +
	};
	const double bow_z = make().body(0).bow_point_hull.z;
	// Bow thruster, 100 kN to starboard, ship at rest: bow swings to starboard, ship moves over.
	{
		World w = make();
		Thruster t;
		t.position_hull = { 0.0, 2.0, bow_z + 6.0 };
		t.max_thrust = 1e5;
		t.command = 1.0;
		w.body(0).thrusters.push_back(t);
		const Vec3 start = w.body(0).state.centre_of_mass;
		for (int i = 0; i < 120 * 60; ++i) {
			w.step();
		}
		const double moved = (w.body(0).state.centre_of_mass - start).x;
		std::printf("INFO bow thruster 100 kN, 60 s from rest: heading %+.1f deg, moved %.1f m to starboard\n", yaw_deg(w), moved);
		check(yaw_deg(w) > 3.0 && moved > 0.3, "bow thruster turns the bow to starboard and pushes her over", yaw_deg(w), 3.0);
	}
	{
		Thruster t;
		t.level = t.command = 1.0;
		const Vec3 f0 = thruster_force(t, 0.0, { 0, 0, -1 }, { 1, 0, 0 }, 0.0);
		const Vec3 f2 = thruster_force(t, 0.0, { 0, 0, -1 }, { 1, 0, 0 }, 2.0);
		check(std::abs(f2.x / f0.x - 0.2) < 1e-9, "tunnel thruster: 1/5 of its thrust at 2 m/s", f2.x / f0.x, 0.2);
	}
	// Twin screws, port ahead / starboard astern: she spins to starboard nearly on the spot.
	{
		World w = make();
		Propulsion &p = w.body(0).propulsion;
		p.shafts = twin(2.5);
		p.shafts[0].rpm_target = 0.7 * p.max_rpm;
		p.shafts[1].rpm_target = -0.7 * p.max_rpm;
		const Vec3 start = w.body(0).state.centre_of_mass;
		for (int i = 0; i < 120 * 120; ++i) {
			w.step();
		}
		const double moved = length(w.body(0).state.centre_of_mass - start);
		std::printf("INFO twin screws split, 120 s: heading %+.1f deg, moved %.1f m\n", yaw_deg(w), moved);
		check(yaw_deg(w) > 10.0 && moved < 40.0, "twin screws split: turns to starboard nearly on the spot", yaw_deg(w), 10.0);
	}
	// Azimuth drive at the stern instead of propeller and rudder.
	{
		World w = make();
		// The hull's own forces stay (MMG on, main engine stopped): only the drive is new.
		w.body(0).propulsion.rpm_target = 0.0;
		Thruster t;
		t.type = Thruster::AZIMUTH;
		t.position_hull = { 0.0, 1.0, bow_z + 58.0 };
		t.max_thrust = 1.5e5;
		t.command = 1.0;
		w.body(0).thrusters.push_back(t);
		for (int i = 0; i < 120 * 90; ++i) {
			w.step();
		}
		const double speed = length(w.body(0).state.velocity);
		const double straight = yaw_deg(w);
		w.body(0).thrusters[0].angle_target = 30.0 * M_PI / 180.0;
		for (int i = 0; i < 120 * 60; ++i) {
			w.step();
		}
		std::printf("INFO azimuth drive: %.2f m/s ahead after 90 s, heading %+.1f deg; pod 30 deg to starboard, 60 s: %+.1f deg\n", speed, straight,
				yaw_deg(w));
		check(speed > 1.5 && std::abs(straight) < 1.0, "azimuth drive propels her straight ahead", speed, 1.5);
		check(yaw_deg(w) < straight - 10.0, "pod thrust to starboard swings the bow to port", yaw_deg(w), straight - 10.0);
	}
	// Two outboards, whose legs are the only rudder: the estimated thrust gives the speed asked for, she keeps straight,
	// and the helm turns the motors to their own largest angle.
	{
		World w = make();
		HullBody &b = w.body(0);
		b.propulsion.max_rpm = 0.0;
		b.propulsion.max_rudder = 30.0 * M_PI / 180.0; // the motors' legs, which turn with them
		const double wanted = 0.4 * std::sqrt(b.hydro.gravity * b.hull_length);
		for (int side = -1; side <= 1; side += 2) {
			Thruster t;
			t.type = Thruster::AZIMUTH;
			t.position_hull = { 2.0 * side, 1.0, bow_z + 58.0 };
			t.max_thrust = 0.5 * outboard_thrust(b);
			t.helm_angle = 30.0 * M_PI / 180.0;
			b.thrusters.push_back(t);
		}
		list_units(b);
		order_ahead(b, 1.0);
		for (int i = 0; i < 120 * 300; ++i) {
			w.step();
		}
		const double speed = b.propulsion.u, straight = yaw_deg(w);
		check(std::abs(speed / wanted - 1.0) < 0.05, "outboards: estimated thrust gives hull speed", speed, wanted);
		check(std::abs(straight) < 2.0, "outboards: she keeps straight", straight, 2.0);
		order_helm(b, 1.0);
		for (int i = 0; i < 120 * 10; ++i) {
			w.step();
		}
		check(std::abs(b.thrusters[0].angle + 30.0 * M_PI / 180.0) < 1e-6, "outboards: full helm turns them to their largest angle",
				b.thrusters[0].angle * 180.0 / M_PI, -30.0);
		check(yaw_deg(w) > straight + 5.0, "outboards: starboard helm turns her to starboard", yaw_deg(w) - straight, 5.0);
	}
	// Course stability of a blunt boat, 6 x 2.2 x 0.55 m (linear theory: positive holds a course).
	auto stability = [](double skeg) {
		const double L = 6.0, B = 2.2, T = 0.55, cb = 0.85;
		MmgCoefficients c = mmg_estimate(L, B, T, cb);
		add_skeg(c, skeg);
		const double m = 2.0 * cb * B / L; // mass / (0.5 rho L^2 T)
		return c.Yv * c.Nr - c.Nv * (c.Yr - m - c.mx);
	};
	check(stability(0.0) < 0.0 && stability(0.15) > stability(0.06) && stability(0.06) > stability(0.0), "skeg: steadies a boat too blunt to hold a course",
			stability(0.06), stability(0.0));
	World a = make(), b = make();
	for (World *w : { &a, &b }) {
		Thruster t;
		t.position_hull = { 0.0, 2.0, bow_z + 6.0 };
		t.command = -0.6;
		w->body(0).thrusters.push_back(t);
		w->body(0).propulsion.shafts = twin(2.5);
		w->body(0).propulsion.shafts[0].rpm_target = 50.0;
		for (int i = 0; i < 1200; ++i) {
			w->step();
		}
	}
	check(same_state(a.body(0).state, b.body(0).state), "thrusters: bit-identical between runs");
}

// Ship orders (orders.h): every driver writes one set, and World::step() carries it out.
void test_orders() {
	auto make = [](double shaft_offset, std::vector<Thruster> thrusters, bool engine = true) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.estimate_mmg(0, 3.5);
		w.enable_mmg(0, 3.5);
		if (shaft_offset > 0.0) {
			w.body(0).propulsion.shafts = twin(shaft_offset);
		}
		if (!engine) {
			w.body(0).propulsion.max_rpm = 0.0;
		}
		w.body(0).thrusters = thrusters;
		list_units(w.body(0));
		return w;
	};
	auto thruster = [](Thruster::Type type, double x, double z) {
		Thruster t;
		t.type = type;
		t.position_hull = { x, 1.0, z };
		return t;
	};
	{
		World w = make(2.5, { thruster(Thruster::TUNNEL, 0, -20), thruster(Thruster::TUNNEL, 0, 20) });
		HullBody &b = w.body(0);
		check(b.orders.units.size() == 4, "orders: two engines, bow and stern thruster are four units", double(b.orders.units.size()), 4);
		order_ahead(b, 0.5);
		nudge_ahead(b, -0.2, -1);
		nudge_ahead(b, 0.1);
		nudge_helm(b, 0.2);
		nudge_turn(b, 0.25);
		w.step();
		const Propulsion &p = b.propulsion;
		check(std::abs(p.shafts[0].rpm_target - 0.4 * p.max_rpm) < 1e-9 && std::abs(p.shafts[1].rpm_target - 0.6 * p.max_rpm) < 1e-9,
				"orders: split engines stay split when both are stepped", p.shafts[0].rpm_target / p.max_rpm, 0.4);
		check(std::abs(p.rudder_target - 0.2 * p.max_rudder) < 1e-12, "orders: helm reaches the steering gear", p.rudder_target, 0.2 * p.max_rudder);
		check(b.thrusters[0].command == 0.25 && b.thrusters[1].command == -0.25, "orders: a stern thruster turns her the same way as the bow one",
				b.thrusters[1].command, -0.25);
		b.thrusters.push_back(thruster(Thruster::AZIMUTH, 0, 20));
		list_units(b);
		check(b.orders.units.size() == 5 && b.orders.units[0].order == 0.4, "orders: relisting the units keeps their orders", b.orders.units[0].order, 0.4);
		order_stop(b);
		w.step();
		check(p.shafts[0].rpm_target == 0.0 && p.shafts[1].rpm_target == 0.0 && p.rudder_target == 0.0 && b.thrusters[0].command == 0.0,
				"orders: stop all", p.rpm_target, 0.0);
	}
	{
		World w = make(0.0, {});
		HullBody &b = w.body(0);
		for (int i = 0; i < 7; ++i) {
			nudge_ahead(b, 0.1);
		}
		for (int i = 0; i < 7; ++i) {
			nudge_ahead(b, -0.1);
		}
		check(b.orders.units[0].order == 0.0, "orders: key steps come back to exactly stop", b.orders.units[0].order, 0.0);
		order_unit(b, 0, 3.0);
		check(b.orders.units[0].order == 1.0, "orders: clamped to full", b.orders.units[0].order, 1.0);
	}
	// Pods only: starboard helm turns the bow to starboard, whichever end the pod is at.
	for (const double z : { 25.0, -20.0 }) {
		World w = make(0.0, { thruster(Thruster::AZIMUTH, 0, z) }, false);
		HullBody &b = w.body(0);
		order_ahead(b, 1.0);
		order_helm(b, 0.5);
		for (int i = 0; i < 120 * 60; ++i) {
			w.step();
		}
		const Mat3 r = b.rotation();
		const double yaw = std::atan2(-r.m[0][2], r.m[2][2]) * 180.0 / M_PI;
		check(yaw > 5.0, "orders: pods answer the helm", yaw, 5.0);
	}
}

// Harbour work (step 9): mooring lines, tugs, quay and seabed contact.
void test_harbour() {
	auto ship = [](double depth_m) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		const double mass = RHO * displaced_volume_at_draft(hull, 3.5);
		w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		w.enable_mmg(0, 3.5);
		auto *f = new marisim::ocean::ObstacleField();
		f->init(-150.0, -150.0, 1.0, 300, 300, depth_m);
		f->finalize();
		w.obstacles = f;
		return w;
	};
	// A line from the bow to a bollard ahead holds the ship against a 50 kN push astern.
	{
		World w = ship(30.0);
		MooringLine l;
		l.body = 0;
		l.fairlead_hull = { 0.0, 7.0, -29.0 };
		l.bollard = { 0.0, 2.0, -45.0 };
		l.rest_length = 15.0;
		w.lines.push_back(l);
		w.body(0).external_force_hull = { 0.0, 0.0, 5.0e4 };
		w.body(0).external_point_hull = { 0.0, 3.0, 0.0 };
		// A moored ship is lightly damped (surge period ~25 s): average over the last minute.
		double horizontal = 0.0;
		int samples = 0;
		for (int i = 0; i < 120 * 400; ++i) {
			w.step();
			if (i >= 120 * 340) {
				const MooringLine &m = w.lines[0];
				const Vec3 f = w.body(0).hull_origin() + w.body(0).rotation() * m.fairlead_hull;
				horizontal += m.tension * std::hypot(m.bollard.x - f.x, m.bollard.z - f.z) / m.length;
				++samples;
			}
		}
		horizontal /= samples;
		std::printf("INFO mooring: mean horizontal tension %.1f kN\n", horizontal / 1e3);
		check(std::abs(horizontal / 5.0e4 - 1.0) < 0.05, "mooring: a line holds a 50 kN push (horizontal tension / push)", horizontal / 5.0e4, 1.0);
		w.body(0).external_force_hull = { 0.0, 0.0, 1.0e6 };
		for (int i = 0; i < 120 * 20; ++i) {
			w.step();
		}
		check(w.lines[0].parted, "mooring: a line parts above its breaking load");
		delete w.obstacles;
	}
	// A tug pushing to starboard at full bollard pull, ramped at its rate.
	{
		World w = ship(30.0);
		Tug t;
		t.body = 0;
		t.point_hull = { -6.0, 3.0, 0.0 };
		t.command = 1.0;
		t.command_direction = 0.0; // +x (starboard)
		w.tugs.push_back(t);
		for (int i = 0; i < 120 * 3; ++i) {
			w.step();
		}
		const double ramp = w.tugs[0].force;
		for (int i = 0; i < 120 * 10; ++i) {
			w.step();
		}
		check(std::abs(ramp - 3.0 * 5.0e4) < 1.0 && std::abs(w.tugs[0].force - 3.0e5) < 1.0, "tug: thrust ramps at its rate to its bollard pull (N)", ramp, 1.5e5);
		check(w.body(0).state.velocity.x > 0.1, "tug: pushes the ship sideways (m/s)", w.body(0).state.velocity.x, 0.1);
		delete w.obstacles;
	}
	// Two tugs (fore and aft, as in berthing) pin the ship against a fendered quay 20 m to
	// starboard: she stops there.
	{
		World w = ship(30.0);
		auto *f = const_cast<marisim::ocean::ObstacleField *>(w.obstacles);
		f->add_polygon({ 20, -150, 150, -150, 150, 150, 20, 150 }, 1, 2.0);
		f->finalize();
		for (double z : { -20.0, 20.0 }) {
			Tug t;
			t.body = 0;
			t.point_hull = { -6.0, 3.0, z };
			t.max_force = 1.5e5;
			t.force_rate = 2.5e4;
			t.command = 1.0;
			t.command_direction = 0.0;
			w.tugs.push_back(t);
		}
		double deepest = 0.0;
		for (int i = 0; i < 120 * 120; ++i) {
			w.step();
			deepest = std::max(deepest, w.last_penetration);
		}
		Vec3 lo, hi;
		w.body(0).hull.bounds(lo, hi);
		const double side = w.body(0).state.centre_of_mass.x + 0.5 * (hi.x - lo.x);
		std::printf("INFO quay: ship side at x = %.2f m (quay face 20), deepest contact %.3f m, speed %.3f m/s\n", side, deepest,
				length(w.body(0).state.velocity));
		// Driven in at ~0.8 m/s (4x a real berthing speed) the fenders take ~1 m; then the full
		// tug push holds the ship against them with a small steady deflection.
		check(deepest < 1.5 && side > 19.0 && side < 20.7 && length(w.body(0).state.velocity) < 0.05,
				"quay: a ship pushed alongside comes to rest on its fenders (steady side, m)", side, 20.7);
		delete w.obstacles;
	}
	// Grounding: 3.5 m draft in 2.5 m of water rests on the seabed, no deeper than it can sink.
	{
		World w = ship(2.5);
		for (int i = 0; i < 120 * 30; ++i) {
			w.step();
		}
		const double keel = w.body(0).hull_origin().y;
		std::printf("INFO grounding: keel at %.2f m (seabed -2.5)\n", keel);
		check(keel > -2.9 && keel < -2.3, "grounding: a ship in shallower water than its draft sits on the bottom (keel m)", keel, -2.5);
		delete w.obstacles;
	}
}

// Exhaust smoke: follows the engines' power and the wind.
void test_smoke() {
	// A 60 m ship held on the spot, her engine already turning at `share` of full revolutions.
	auto run = [](double share, const Vec3 &wind, int outlets, double seconds = 10.0, double gusts = 0.0) {
		World w;
		const HullMesh hull = make_ship_hull(ShipHullShape());
		w.add_hull_body(hull, RHO * displaced_volume_at_draft(hull, 3.5), { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { 0, -3.5, 0 }, 0.0);
		HullBody &b = w.body(0);
		b.propulsion.coefficients.prop_diameter = 2.4 / b.hull_length;
		w.enable_mmg(0, 3.5, 280.0);
		for (int i = 0; i < outlets; ++i) {
			b.smoke_outlets.push_back({ { 0, 17.0, 24.5 + i }, { 0, 1, 0 } });
		}
		b.propulsion.rpm = share * 280.0;
		const BodyState still = b.state;
		w.wind = wind;
		w.gusts.strength = gusts;
		for (int i = 0; i < int(seconds * 120); ++i) {
			b.propulsion.rpm = b.propulsion.rpm_target = share * 280.0;
			b.state = still;
			w.step();
		}
		return w;
	};
	auto smoke = [](const World &w) {
		double a = 0.0;
		for (const SmokePuff &p : w.smoke().puffs()) {
			a += p.t0 > w.time() - 1.0 ? p.area : 0.0;
		}
		return a;
	};
	check(run(0.0, {}, 1).smoke().puffs().empty(), "smoke: none with the engine stopped");
	const World full = run(1.0, {}, 1), half = run(0.5, {}, 1), two = run(1.0, {}, 2);
	const double p = engine_power(full.body(0));
	std::printf("INFO smoke: 2.4 m propeller at 280 rpm, ship held: %.0f kW, %zu puffs\n", p / 1000.0, full.smoke().puffs().size());
	check(p > 1.0e6 && p < 4.0e6 && std::abs(full_engine_power(full.body(0)) / p - 1.0) < 0.02, "smoke: a coaster's engine power is plausible (kW)", p / 1000.0, 2000.0);
	const double powers = p / engine_power(half.body(0)), smokes = smoke(full) / smoke(half);
	check(std::abs(powers - 8.0) < 0.5, "smoke: twice the revolutions take 8x the power", powers, 8.0);
	check(std::abs(smokes / powers - 1.0) < 0.03, "smoke: in proportion to the power", smokes, powers);
	check(std::abs(smoke(two) / smoke(full) - 1.0) < 1e-6, "smoke: two outlets share the same smoke", smoke(two), smoke(full));

	// Every placed propeller counts, at its own size and revolutions, and so do outboards.
	{
		HullBody b = full.body(0);
		b.propulsion.shafts.resize(3);
		b.propulsion.shafts[0].rpm = b.propulsion.shafts[1].rpm = 280.0;
		check(std::abs(engine_power(b) / p - 2.0) < 0.02, "smoke: two of three engines running, twice one engine's power", engine_power(b) / p, 2.0);
		check(std::abs(full_engine_power(b) / full_engine_power(full.body(0)) - 3.0) < 1e-9, "smoke: three engines, three times the full power");
		b.propulsion.shafts[0].diameter = 1.2;
		b.propulsion.u = 0.0;
		check(std::abs(engine_power(b) / full_engine_power(full.body(0)) - (1.0 + 1.0 / 32.0)) < 1e-6, "smoke: a propeller half as wide takes 1/32 of the power");
		b.propulsion.shafts.clear();
		b.propulsion.rpm = b.propulsion.max_rpm = 0.0;
		Thruster outboard;
		outboard.type = Thruster::AZIMUTH;
		outboard.max_thrust = 1000.0;
		outboard.level = 1.0;
		b.thrusters = { outboard, outboard };
		check(std::abs(engine_power(b) - 13000.0) < 1.0 && engine_power(b) == full_engine_power(b), "smoke: two 1 kN outboards, 13 kW", engine_power(b), 13000.0);
	}

	// Calm: straight up. Wind from the west: east at the wind's speed, and still up.
	const Vec3 outlet{ 0.0, 13.5, 24.5 };
	auto oldest = [&](const World &w, double &age) {
		const SmokePuff &q = w.smoke().puffs().front();
		age = w.time() - q.t0;
		return SmokeField::position(q, w.time()) - outlet;
	};
	double age = 0.0;
	const Vec3 up = oldest(full, age);
	check(up.y > 10.0 && std::hypot(up.x, up.z) < 0.25 * up.y, "smoke: rises straight up in a calm (m)", up.y, 10.0);
	const World windy = run(1.0, { 10.0, 0.0, 0.0 }, 1);
	const Vec3 east = oldest(windy, age);
	check(age > 3.0 && std::abs(east.x / (10.0 * age) - 1.0) < 0.15, "smoke: blown along at the wind's speed (m)", east.x, 10.0 * age);
	check(east.y > 1.0 && east.y < up.y, "smoke: wind keeps it lower than a calm does (m)", east.y, up.y);
	const SmokePuff &q = windy.smoke().puffs().front();
	check(SmokeField::thickness(q, q.t0 + 5.0) < 0.1 * SmokeField::thickness(q, q.t0), "smoke: thins out as it spreads");

	const World again = run(1.0, { 10.0, 0.0, 0.0 }, 1);
	bool same = again.smoke().puffs().size() == windy.smoke().puffs().size();
	for (size_t i = 0; same && i < again.smoke().puffs().size(); ++i) {
		same = again.smoke().puffs()[i].p0.x == windy.smoke().puffs()[i].p0.x && again.smoke().puffs()[i].drift.x == windy.smoke().puffs()[i].drift.x;
	}
	check(same, "smoke: bit-identical between runs");
	// Each puff leaves with the gusting wind of that moment (and a little turbulence of its own).
	World gusty = run(1.0, { 10.0, 0.0, 0.0 }, 1, 20.0, 1.0);
	Vec3 drift, air;
	const double puffs = double(gusty.smoke().puffs().size());
	for (const SmokePuff &p : gusty.smoke().puffs()) {
		drift += p.drift * (1.0 / puffs);
		air += gusty.wind_at(gusty.body(0).state.centre_of_mass, p.t0) * (1.0 / puffs);
	}
	check(length(drift - air) < 0.2 && length(air - gusty.wind) > 0.3, "smoke: blows with the gusts (m/s off them, and they off the mean)", length(drift - air),
			length(air - gusty.wind));
	const World many = run(1.0, {}, 40, 20.0);
	check(int(many.smoke().puffs().size()) <= SmokeField::MAX_PUFFS && many.smoke().puffs().size() >= 80, "smoke: many outlets stay within the budget (puffs)", double(many.smoke().puffs().size()), SmokeField::MAX_PUFFS);
}

int main() {
	test_mmg_kvlcc2();
	test_hull_meshes();
	test_hydrostatics_vs_voxels();
	test_equilibrium_draft();
	test_heave_period();
	test_roll();
	test_damping();
	test_waves_at_depth();
	test_wave_drift();
	test_wave_reflection();
	test_small_boat_in_waves();
	test_advance_clock();
	test_render_clock();
	test_speed_control();
	test_wake_trail();
	test_hull_from_mesh();
	test_hull_pressure_patch();
	test_estimate_loading();
	test_small_boat_upright();
	test_rudder_astern();
	test_thrust_and_wake_in_world();
	test_clear_ocean_cascades();
	test_waves_determinism_and_translation();
	test_turbulence_sources();
	test_far_waves();
	test_mmg_in_world();
	test_restricted_water();
	test_propellers();
	test_gusts();
	test_thrusters();
	test_orders();
	test_added_mass_and_weather();
	test_harbour();
	test_smoke();
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
