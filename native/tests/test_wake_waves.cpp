// Unit tests for the ship-wave solver (native/src/ocean/wake_sim). Built and run by
// nix-build -A nativeTests.
#include "ocean/turbulence.h"
#include "ocean/wave_particles.h"
#include "ocean/wake_sim.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace marisim::ocean;

namespace {

int failures = 0;

void check(bool ok, const char *what, double value = 0.0, double limit = 0.0) {
	std::printf("%s %-62s value=%.4g limit=%.4g\n", ok ? "PASS" : "FAIL", what, value, limit);
	if (!ok) {
		++failures;
	}
}

// Gaussian immersion-depth patch (a small hull, as a pressure distribution) centred at (x, z).
PressurePatch gaussian(double x, double z, double sigma, double d0, double cell) {
	PressurePatch p;
	const int r = int(std::ceil(4.0 * sigma / cell));
	p.x0 = int64_t(std::floor(x / cell)) - r;
	p.z0 = int64_t(std::floor(z / cell)) - r;
	p.width = p.height = 2 * r + 1;
	p.depth.resize(size_t(p.width) * p.height);
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < p.width; ++i) {
			const double cx = (p.x0 + i + 0.5) * cell - x, cz = (p.z0 + j + 0.5) * cell - z;
			p.depth[size_t(j) * p.width + i] = float(d0 * std::exp(-(cx * cx + cz * cz) / (2.0 * sigma * sigma)));
		}
	}
	return p;
}

// Wigley-like hull footprint (parabolic in length and beam, sharp bow and stern) centred at
// (x, z), length along z.
PressurePatch hull(double x, double z, double length, double beam, double d0, double cell) {
	PressurePatch p;
	p.x0 = int64_t(std::floor((x - beam) / cell));
	p.z0 = int64_t(std::floor((z - length) / cell));
	p.width = int(2 * beam / cell) + 2;
	p.height = int(2 * length / cell) + 2;
	p.depth.resize(size_t(p.width) * p.height);
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < p.width; ++i) {
			const double cx = (p.x0 + i + 0.5) * cell - x, cz = (p.z0 + j + 0.5) * cell - z;
			const double a = 1 - std::pow(2 * cz / length, 2), b = 1 - std::pow(2 * cx / beam, 2);
			p.depth[size_t(j) * p.width + i] = (a > 0 && b > 0) ? float(d0 * a * b) : 0.0f;
		}
	}
	return p;
}

// Runs a source along -Z at speed U for 35 s and measures its wake.
KelvinMeasurement sail(double U, bool hull_source, double length, double beam, double *ms_per_step = nullptr) {
	WakeSimSettings st;
	st.size = 512;
	st.cell = 0.2; // 102 m grid
	st.dt = 0.04;
	st.depth = 1000.0; // deep water
	WakeSim w;
	w.init(st);
	double x = 0.3, z = 0.0;
	const auto t0 = std::chrono::steady_clock::now();
	const int steps = int(35.0 / st.dt);
	for (int s = 0; s < steps; ++s) {
		z -= U * st.dt;
		w.recenter(x, z + 0.25 * st.size * st.cell); // keep the source a quarter-width ahead of centre
		const double r = std::min(1.0, w.time() / 2.0);
		const PressurePatch p = hull_source ? hull(x, z, length, beam, 0.4, st.cell) : gaussian(x, z, length, 0.3, st.cell);
		w.step({ p }, r * r * (3.0 - 2.0 * r));
	}
	if (ms_per_step) {
		*ms_per_step = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / steps;
	}
	return measure_kelvin(w.heights(), st.size, st.cell, w.origin_x(), w.origin_z(), x, z, 0.0, -1.0, U);
}

void test_exact_dispersion() {
	WakeSimSettings st;
	st.size = 64;
	st.cell = 1.0;
	st.dt = 0.05;
	st.depth = 6.0; // finite depth: omega^2 = g k tanh(k d)
	st.sponge_rate = 0.0;
	st.viscosity = 0.0;
	WakeSim w;
	w.init(st);
	const double k = 2.0 * M_PI * 5 / (st.size * st.cell);
	for (int j = 0; j < st.size; ++j) {
		for (int i = 0; i < st.size; ++i) {
			w.mutable_heights()[size_t(j) * st.size + i] = std::cos(k * (i + 0.5) * st.cell);
		}
	}
	for (int s = 0; s < 200; ++s) {
		w.step({});
	}
	const double omega = std::sqrt(st.gravity * k * std::tanh(k * st.depth));
	double err = 0.0;
	for (int i = 0; i < st.size; ++i) {
		err = std::max(err, std::abs(w.heights()[i] - std::cos(k * (i + 0.5) * st.cell) * std::cos(omega * w.time())));
	}
	check(err < 1e-9, "standing wave matches omega^2 = g k tanh(k d) exactly", err, 1e-9);
}

void test_kelvin_wake() {
	// A 12 m x 3 m hull at 3 m/s: Froude number U / sqrt(g L) = 0.28, where the cusp lines sit at
	// Kelvin's angle asin(1/3) and the transverse waves have the deep-water wavelength.
	const double U = 3.0, g = 9.81;
	double ms = 0.0;
	const KelvinMeasurement m = sail(U, true, 12.0, 3.0, &ms);
	const double lambda = 2.0 * M_PI * U * U / g;
	const double kelvin = std::asin(1.0 / 3.0) * 180.0 / M_PI;
	check(std::abs(m.transverse_wavelength - lambda) < 0.02 * lambda, "transverse wavelength = 2 pi U^2 / g (m)", m.transverse_wavelength, lambda);
	check(std::abs(m.half_angle_deg - kelvin) < 1.5, "Kelvin wake half-angle = asin(1/3), Fr 0.28 (deg)", m.half_angle_deg, kelvin);

	// A small fast source (Fr 1.17): the bright cusps close in (Rabaud & Moisy 2013).
	const KelvinMeasurement f = sail(4.0, false, 0.6, 0.0);
	check(f.half_angle_deg < m.half_angle_deg - 1.5, "high Froude number: narrower wake (deg)", f.half_angle_deg, m.half_angle_deg - 1.5);
	std::printf("INFO Kelvin test: %.1f ms per 512^2 CPU step (reference solver; the game runs it on the GPU)\n", ms);
}

void test_static_dent() {
	WakeSimSettings st;
	st.size = 256;
	st.cell = 0.25;
	st.dt = 0.02;
	WakeSim w;
	w.init(st);
	const double d0 = 0.5;
	w.recenter(0.0, 0.0);
	for (int s = 0; s < int(40.0 / st.dt); ++s) {
		const double ramp = std::min(1.0, w.time() / 3.0);
		w.step({ gaussian(0.0, 0.0, 1.5, d0, st.cell) }, ramp * ramp * (3.0 - 2.0 * ramp));
	}
	const double h = w.height_at(0.0, 0.0);
	check(std::abs(h + d0) < 0.03 * d0, "hull at rest settles into a dent of its draft (m)", h, -d0);
}

void test_recenter_and_determinism() {
	WakeSimSettings st;
	st.size = 128;
	st.cell = 0.5;
	WakeSim a, b;
	a.init(st);
	b.init(st);
	for (int s = 0; s < 200; ++s) {
		const double z = -0.05 * s;
		a.recenter(0.0, z);
		b.recenter(0.0, z);
		a.step({ gaussian(1.0, z, 1.0, 0.4, st.cell) });
		b.step({ gaussian(1.0, z, 1.0, 0.4, st.cell) });
	}
	check(std::memcmp(a.heights().data(), b.heights().data(), a.heights().size() * sizeof(double)) == 0,
			"two runs are bit-identical");
	// Scrolling moves the grid, not the waves: heights at fixed world points are unchanged.
	const double before = a.height_at(2.25, -8.75);
	a.recenter(10.0, -3.0);
	const double after = a.height_at(2.25, -8.75);
	check(std::abs(before - after) < 1e-15 && before != 0.0, "scrolling keeps waves fixed in world space", std::abs(before - after), 1e-15);
}

} // namespace


// Turbulence channel (ocean/turbulence.h).
struct Moments {
	double mass = 0, x = 0, z = 0, var_x = 0;
};
Moments foam_moments(const TurbulenceSim &t) {
	Moments m;
	const int n = t.size();
	const double c = t.settings().cell;
	for (int j = 0; j < n; ++j) {
		for (int i = 0; i < n; ++i) {
			const double f = t.state()[(size_t(j) * n + i) * 4];
			const double x = (t.origin_x() + i + 0.5) * c, z = (t.origin_z() + j + 0.5) * c;
			m.mass += f;
			m.x += f * x;
			m.z += f * z;
			m.var_x += f * x * x;
		}
	}
	m.x /= m.mass;
	m.z /= m.mass;
	m.var_x = m.var_x / m.mass - m.x * m.x;
	return m;
}

TurbulenceSettings quiet_turbulence() {
	TurbulenceSettings st;
	st.size = 128;
	st.cell = 0.5;
	st.dt = 1.0 / 60.0;
	st.foam_life = st.bubble_life = st.current_life = 1e12;
	st.diffusivity = 0.0;
	st.max_foam = 1e9;
	return st;
}

void blob(TurbulenceSim &t, double x, double z, double sigma) {
	const int n = t.size();
	const double c = t.settings().cell;
	for (int j = 0; j < n; ++j) {
		for (int i = 0; i < n; ++i) {
			const double dx = (t.origin_x() + i + 0.5) * c - x, dz = (t.origin_z() + j + 0.5) * c - z;
			t.mutable_state()[(size_t(j) * n + i) * 4] = std::exp(-(dx * dx + dz * dz) / (2 * sigma * sigma));
		}
	}
}

void test_turbulence() {
	// Decay: uniform foam, no flow.
	{
		TurbulenceSettings st = quiet_turbulence();
		st.foam_life = 10.0;
		TurbulenceSim t;
		t.init(st);
		for (size_t k = 0; k < t.state().size(); k += 4) {
			t.mutable_state()[k] = 1.0;
		}
		for (int i = 0; i < 60; ++i) {
			t.step({});
		}
		const double f = t.state()[(size_t(64) * 128 + 64) * 4];
		check(std::abs(f - std::exp(-1.0 / 10.0)) < 1e-12, "turbulence: foam decays as exp(-t / life)", std::abs(f - std::exp(-0.1)), 1e-12);
	}
	// Advection by a uniform current: the blob moves U t, keeps its mass.
	{
		TurbulenceSim t;
		t.init(quiet_turbulence());
		blob(t, 20.0, 32.0, 3.0);
		for (size_t k = 0; k < t.state().size(); k += 4) {
			t.mutable_state()[k + 2] = 2.0;
			t.mutable_state()[k + 3] = -1.0;
		}
		const Moments a = foam_moments(t);
		for (int i = 0; i < 300; ++i) {
			t.step({});
		}
		const Moments b = foam_moments(t);
		const double err = std::hypot(b.x - a.x - 10.0, b.z - a.z + 5.0);
		check(err < 0.05, "turbulence: foam advected by the current by U t (m)", err, 0.05);
		check(std::abs(b.mass / a.mass - 1.0) < 0.01, "turbulence: advection keeps the foam (mass ratio - 1)", b.mass / a.mass - 1.0, 0.01);
	}
	// Diffusion: variance grows by 2 nu t.
	{
		TurbulenceSettings st = quiet_turbulence();
		st.diffusivity = 0.5;
		TurbulenceSim t;
		t.init(st);
		blob(t, 32.0, 32.0, 2.0);
		const Moments a = foam_moments(t);
		for (int i = 0; i < 600; ++i) {
			t.step({});
		}
		const Moments b = foam_moments(t);
		const double growth = b.var_x - a.var_x;
		check(std::abs(growth / 10.0 - 1.0) < 0.03, "turbulence: diffusion variance growth 2 nu t (m2, theory 10)", growth, 10.0);
	}
	// Ship waves carry foam with their surface velocity grad phi (here uniform), when enabled.
	{
		TurbulenceSettings st = quiet_turbulence();
		st.wave_advection = 1.0;
		TurbulenceSim t;
		t.init(st);
		blob(t, 32.0, 32.0, 3.0);
		std::vector<double> phi(size_t(128) * 128);
		for (int j = 0; j < 128; ++j) {
			for (int i = 0; i < 128; ++i) {
				phi[size_t(j) * 128 + i] = 1.5 * (i + 0.5) * 0.5; // grad phi = (1.5, 0)
			}
		}
		const Moments a = foam_moments(t);
		for (int i = 0; i < 120; ++i) {
			t.step({}, &phi);
		}
		const Moments b = foam_moments(t);
		check(std::abs(b.x - a.x - 3.0) < 0.05, "turbulence: carried by the ship waves' surface velocity (m, theory 3)", b.x - a.x, 3.0);
	}
	// Scrolling keeps foam fixed in the world; sources fill toward rate * life.
	{
		TurbulenceSettings st = quiet_turbulence();
		st.foam_life = 2.0;
		TurbulenceSim t;
		t.init(st);
		t.recenter(32.0, 32.0);
		blob(t, 30.0, 35.0, 3.0);
		const Moments a = foam_moments(t);
		t.recenter(35.7, 28.2);
		t.step({});
		const Moments b = foam_moments(t);
		check(std::hypot(b.x - a.x, b.z - a.z) < 1e-9, "turbulence: recenter keeps foam in place (m)", std::hypot(b.x - a.x, b.z - a.z), 1e-9);

		TurbulenceSim u;
		u.init(st);
		TurbulencePatch p;
		p.x0 = 10;
		p.z0 = 10;
		p.width = p.height = 4;
		p.data.assign(16 * TurbulencePatch::STRIDE, 0.0f);
		for (int k = 0; k < 16; ++k) {
			p.data[k * TurbulencePatch::STRIDE] = 1.0f;
			p.data[k * TurbulencePatch::STRIDE + 2] = 1000.0f;
			p.data[k * TurbulencePatch::STRIDE + 3] = 0.0f;
		}
		for (int i = 0; i < 1200; ++i) {
			u.step({ p });
		}
		const double f = u.foam_at(5.6, 5.6);
		// Discrete steady state of f = (f + r dt) e^(-dt / life).
		const double e = std::exp(-st.dt / st.foam_life), steady = st.dt * e / (1.0 - e);
		check(std::abs(f / steady - 1.0) < 1e-3, "turbulence: source fills to rate x life (foam, theory ~2)", f, steady);
	}
	// Determinism.
	{
		auto run = []() {
			TurbulenceSettings st;
			st.size = 64;
			TurbulenceSim t;
			t.init(st);
			blob(t, 8.0, 8.0, 2.0);
			for (size_t k = 0; k < t.state().size(); k += 4) {
				t.mutable_state()[k + 2] = 0.7;
			}
			for (int i = 0; i < 100; ++i) {
				t.recenter(0.1 * i, 0.05 * i);
				t.step({});
			}
			return t.state();
		};
		check(run() == run(), "turbulence: bit-identical between runs");
	}
}


// Obstacles (step 7).
void test_smooth_patch() {
	const PressurePatch p = hull(0.3, 0.0, 12.0, 3.0, 0.4, 0.2);
	const PressurePatch s = smooth_patch(p, 0.2, 0.2);
	double a = 0.0, b = 0.0, pa = 0.0, pb = 0.0;
	for (float v : p.depth) {
		a += v;
		pa = std::max(pa, double(v));
	}
	for (float v : s.depth) {
		b += v;
		pb = std::max(pb, double(v));
	}
	check(std::abs(b / a - 1.0) < 1e-5 && pb < pa, "smoothed hull source keeps its volume, lowers its peak (volume ratio - 1)", b / a - 1.0, 1e-5);
}

void test_obstacle_field() {
	// Land for x < 0 (a quay along z): distance to the shoreline is exact in water and on land.
	ObstacleField f;
	f.init(-20.0, -20.0, 0.5, 120, 80, 30.0);
	f.add_polygon({ -30, -30, 0, -30, 0, 30, -30, 30 }, 1, 2.0);
	f.finalize();
	double worst = 0.0;
	for (double x : { 0.25, 3.75, 17.25, 39.25 }) {
		worst = std::max(worst, std::abs(f.sample(x, 1.25).distance - x));
	}
	worst = std::max(worst, std::abs(f.sample(-4.75, 1.25).distance + 4.75));
	check(worst < 1e-4, "obstacles: signed distance to the shoreline (m)", worst, 1e-4);
	check(f.sample(5.0, 0.0).material == 1 && f.sample(-5.0, 0.0).depth < 0.0f && f.sample(500.0, 0.0).depth == 30.0f,
			"obstacles: water takes the shore's material; land solid; outside open water");
	// Diagonal: distance to a single solid cell.
	ObstacleField g;
	g.init(0.0, 0.0, 1.0, 64, 64, 30.0);
	g.set_cell(10, 10, -1.0f, 4);
	g.finalize();
	const double d = g.sample(40.5, 50.5).distance, want = std::hypot(30.0, 40.0) - 0.5;
	check(std::abs(d - want) < 1e-4, "obstacles: Euclidean distance transform is exact (m)", d, want);
}

// A wave packet (wavelength 8 m, deep water) heads +x toward a shore at x = 100 m. Returns the
// fraction of its energy (sum h^2) back in the left region after the round trip.
double reflected_fraction(int material, bool shore) {
	ObstacleField f;
	f.init(0.0, 0.0, 1.0, 128, 128, 50.0);
	if (shore) {
		f.add_polygon({ 100, -10, 200, -10, 200, 200, 100, 200 }, material, 2.0);
	}
	f.finalize();
	if (shore && material == 3) {
		f.slope_shore(3, 30.0, 6.0);
	}
	WakeSimSettings st;
	st.size = 128;
	st.cell = 1.0;
	st.dt = 0.05;
	st.depth = 50.0;
	st.depth_levels = { 0.5, 2.0, 8.0, 50.0 };
	WakeSim w;
	w.init(st);
	w.recenter(64.0, 64.0);
	w.set_obstacles(&f);
	const double k = 2.0 * M_PI / 8.0, omega = std::sqrt(9.81 * k * std::tanh(k * 50.0)), a = k * std::tanh(k * 50.0);
	auto region = [&]() {
		double e = 0.0;
		for (int j = 0; j < 128; ++j) {
			for (int i = 0; i < 128; ++i) {
				const double x = (w.origin_x() + i + 0.5) * 1.0;
				if (x < 75.0) {
					e += w.heights()[size_t(j) * 128 + i] * w.heights()[size_t(j) * 128 + i];
				}
			}
		}
		return e;
	};
	for (int j = 0; j < 128; ++j) {
		for (int i = 0; i < 128; ++i) {
			const double x = (w.origin_x() + i + 0.5) * 1.0, z = (w.origin_z() + j + 0.5) * 1.0;
			const double env = 0.1 * std::exp(-((x - 45.0) * (x - 45.0)) / (2 * 8.0 * 8.0) - ((z - 64.0) * (z - 64.0)) / (2 * 14.0 * 14.0));
			w.mutable_heights()[size_t(j) * 128 + i] = env * std::cos(k * x);
			w.mutable_potentials()[size_t(j) * 128 + i] = env * omega / a * std::sin(k * x);
		}
	}
	const double e0 = region();
	double best = 0.0;
	for (int s = 0; s < int(80.0 / st.dt); ++s) {
		w.step({});
		if (w.time() > 50.0) {
			best = std::max(best, region());
		}
	}
	return best / e0;
}

void test_obstacle_waves() {
	const double none = reflected_fraction(0, false);
	const double quay = reflected_fraction(1, true);
	const double rubble = reflected_fraction(2, true);
	const double beach = reflected_fraction(3, true);
	std::printf("INFO reflected energy: open %.3f, quay %.3f, rubble %.3f, beach %.3f\n", none, quay, rubble, beach);
	check(none < 0.02, "obstacles: open water sends nothing back", none, 0.02);
	check(quay > 0.75, "obstacles: a quay wall reflects (energy fraction)", quay, 0.75);
	check(rubble > 0.05 * quay && rubble < 0.35 * quay, "obstacles: rubble absorbs most, reflects some (vs quay)", rubble / quay, 0.35);
	check(beach < 0.1 * quay, "obstacles: a beach absorbs (nearly) all (vs quay)", beach / quay, 0.1);

	// Depth levels: in uniform 2 m water (a level), the standing wave keeps the exact
	// finite-depth frequency; solid cells stay at rest.
	ObstacleField f;
	f.init(0.0, 0.0, 1.0, 64, 64, 2.0);
	f.set_cell(3, 60, -1.0f, 1);
	f.finalize();
	WakeSimSettings st;
	st.size = 64;
	st.cell = 1.0;
	st.dt = 0.05;
	st.depth = 50.0;
	st.depth_levels = { 0.5, 2.0, 8.0, 50.0 };
	st.sponge_rate = 0.0;
	st.viscosity = 0.0;
	WakeSim w;
	w.init(st);
	w.set_obstacles(&f);
	const double k = 2.0 * M_PI * 5 / 64.0;
	for (int j = 0; j < 64; ++j) {
		for (int i = 0; i < 64; ++i) {
			w.mutable_heights()[size_t(j) * 64 + i] = std::cos(k * (i + 0.5));
		}
	}
	for (int s = 0; s < 40; ++s) {
		w.step({});
	}
	const double omega = std::sqrt(9.81 * k * std::tanh(k * 2.0));
	double err = 0.0;
	for (int i = 0; i < 64; ++i) {
		err = std::max(err, std::abs(w.heights()[size_t(20) * 64 + i] - std::cos(k * (i + 0.5)) * std::cos(omega * w.time())));
	}
	// Away from the solid cell (row 20 vs cell (3, 60)), small leakage only.
	check(err < 0.02, "obstacles: shallow (2 m) standing wave at omega^2 = g k tanh(k d)", err, 0.02);
	check(w.heights()[size_t(60) * 64 + 3] == 0.0, "obstacles: solid cells stay at rest");
}

void test_breaking_foam() {
	// The same packet, larger, onto a beach: shallow cells break into foam; deep water doesn't.
	ObstacleField f;
	f.init(0.0, 0.0, 1.0, 128, 128, 50.0);
	f.add_polygon({ 100, -10, 200, -10, 200, 200, 100, 200 }, 3, 2.0);
	f.finalize();
	f.slope_shore(3, 30.0, 6.0);
	WakeSimSettings st;
	st.size = 128;
	st.cell = 1.0;
	st.dt = 0.05;
	st.depth_levels = { 0.5, 2.0, 8.0, 50.0 };
	WakeSim w;
	w.init(st);
	w.recenter(64.0, 64.0);
	w.set_obstacles(&f);
	TurbulenceSettings ts;
	ts.size = 128;
	ts.cell = 1.0;
	ts.dt = 0.05;
	TurbulenceSim t;
	t.init(ts);
	t.recenter(64.0, 64.0);
	const double k = 2.0 * M_PI / 8.0, omega = std::sqrt(9.81 * k), a = k;
	for (int j = 0; j < 128; ++j) {
		for (int i = 0; i < 128; ++i) {
			const double x = (w.origin_x() + i + 0.5) * 1.0, z = (w.origin_z() + j + 0.5) * 1.0;
			const double env = 0.6 * std::exp(-((x - 45.0) * (x - 45.0)) / (2 * 8.0 * 8.0) - ((z - 64.0) * (z - 64.0)) / (2 * 14.0 * 14.0));
			w.mutable_heights()[size_t(j) * 128 + i] = env * std::cos(k * x);
			w.mutable_potentials()[size_t(j) * 128 + i] = env * omega / a * std::sin(k * x);
		}
	}
	double shallow = 0.0, deep = 0.0;
	for (int s = 0; s < int(45.0 / st.dt); ++s) {
		w.step({});
		t.step({}, &w.potentials(), &w.heights(), &w.cell_info());
		for (int j = 0; j < 128; ++j) {
			for (int i = 0; i < 128; ++i) {
				const double x = (w.origin_x() + i + 0.5) * 1.0;
				const double foam = t.state()[(size_t(j) * 128 + i) * 4];
				if (x > 85.0) {
					shallow = std::max(shallow, foam);
				} else if (x < 60.0) {
					deep = std::max(deep, foam); // offshore of the 30 m beach band
				}
			}
		}
	}
	check(shallow > 0.2 && deep < 1e-6, "obstacles: waves break into foam on the beach, not offshore (foam)", shallow, 0.2);
}


// Wave particles (step 8).
void test_wave_particles() {
	const double g = 9.81;
	WaveParticleField f;
	// Free packet: travels at the deep-water group speed.
	WaveParticle p;
	p.wavelength = 20.0;
	p.amplitude = 0.1;
	p.width = 10.0;
	p.spread = 0.0;
	f.add(p);
	double x, z;
	f.centre(f.particles()[0], 100.0, x, z);
	const double cg = 0.5 * std::sqrt(g * 20.0 / (2 * M_PI));
	check(std::abs(x - cg * 100.0) < 1e-9, "wave particles: packet travels at the group speed (m)", x, cg * 100.0);

	// Kelvin emission: cusp directions, wavelength, and packet centres on the Kelvin line.
	WaveParticleField k;
	const double U = 5.0;
	KelvinSource src;
	src.speed = U;
	src.heading_x = 0.0;
	src.heading_z = -1.0;
	double t = 0.0;
	for (int i = 0; i < 120; ++i) {
		src.z = -U * t;
		k.emit_kelvin(src, t, 0.5);
		k.update(t);
		t += 0.5;
	}
	src.z = -U * t;
	const WaveParticle &q = k.particles().back();
	const double dir = std::acos(-q.dz) * 180.0 / M_PI;
	const double lambda = (2.0 / 3.0) * 2.0 * M_PI * U * U / g;
	check(std::abs(dir - 35.26) < 0.01 && std::abs(q.wavelength - lambda) < 1e-9, "wave particles: cusp waves at 35.26 deg, wavelength (2/3) 2 pi U^2 / g (deg)", dir, 35.26);
	double worst = 0.0;
	for (const WaveParticle &w : k.particles()) {
		if (w.generation > 0) {
			continue;
		}
		double cx, cz;
		k.centre(w, t, cx, cz);
		const double behind = cz - src.z, across = std::abs(cx - src.x);
		if (behind > 5.0) {
			worst = std::max(worst, std::abs(std::atan2(across, behind) * 180.0 / M_PI - 19.47));
		}
	}
	check(worst < 0.01, "wave particles: packets ride Kelvin's cusp line, 19.47 deg (deg)", worst, 0.01);
	// The pattern is stationary in the ship's frame: heights 5 m off the cusp line agree a
	// second later, shifted with the ship.
	auto probe = [&](double tt, double zs) {
		std::vector<double> v;
		for (double r = 30.0; r < 120.0; r += 3.0) {
			v.push_back(k.height(r * std::sin(19.47 * M_PI / 180.0), zs + r * std::cos(19.47 * M_PI / 180.0), tt));
		}
		return v;
	};
	const std::vector<double> a = probe(t, src.z);
	const std::vector<double> b = probe(t + 1.0, src.z - U * 1.0);
	double num = 0.0, den = 0.0;
	for (size_t i = 0; i < a.size(); ++i) {
		num += (a[i] - b[i]) * (a[i] - b[i]);
		den += a[i] * a[i];
	}
	check(std::sqrt(num / den) < 0.15, "wave particles: Kelvin pattern stationary in the ship's frame (rel. RMS change)", std::sqrt(num / den), 0.15);

	// Reflection off a quay at 45 deg: mirror direction, amplitude kept; rubble weakens it; a
	// beach absorbs it.
	auto bounce = [&](int material, WaveParticle &out) {
		ObstacleField o;
		o.init(-100.0, -100.0, 1.0, 300, 200, 30.0);
		o.add_polygon({ 50, -200, 300, -200, 300, 200, 50, 200 }, material, 2.0);
		o.finalize();
		WaveParticleField w;
		w.settings.damping = 0.0;
		WaveParticle r;
		r.wavelength = 10.0;
		r.amplitude = 0.2;
		r.width = 8.0;
		r.spread = 0.0;
		r.dx = std::sqrt(0.5);
		r.dz = std::sqrt(0.5);
		w.add(r);
		for (double tt = 0.0; tt < 60.0; tt += 0.1) {
			w.update(tt, &o);
		}
		if (w.particles().empty()) {
			return false;
		}
		out = w.particles()[0];
		return true;
	};
	WaveParticle quay, rubble, beach;
	const bool qb = bounce(1, quay), rb = bounce(2, rubble), bb = bounce(3, beach);
	check(qb && std::abs(quay.dx + std::sqrt(0.5)) < 1e-3 && std::abs(quay.dz - std::sqrt(0.5)) < 1e-3 && std::abs(quay.amplitude - 0.2) < 1e-3,
			"wave particles: a quay mirrors the direction, keeps the amplitude");
	const double rr = rb ? rubble.amplitude / 0.2 : 0.0;
	std::printf("INFO wave particles: rubble keeps %.2f of the amplitude (grid: ~0.36)\n", rr);
	check(rb && rr > 0.2 && rr < 0.6, "wave particles: rubble reflects part (amplitude ratio)", rr, 0.6);
	check(!bb, "wave particles: a beach absorbs");

	// Subdivision keeps the energy (A^2 x front width) and spreads the front.
	WaveParticleField d;
	d.settings.max_width = 20.0;
	WaveParticle wide;
	wide.wavelength = 12.0;
	wide.amplitude = 0.1;
	wide.width = 10.0;
	wide.spread = 0.3;
	d.add(wide);
	const double before = 0.1 * 0.1 * 10.0;
	d.update(200.0);
	double after = 0.0;
	for (const WaveParticle &w : d.particles()) {
		after += w.amplitude * w.amplitude * w.width;
	}
	const double e_parent = d.amplitude(wide, 200.0) * d.amplitude(wide, 200.0) * d.front_width(wide, 200.0);
	check(d.particles().size() == 3 && std::abs(after / e_parent - 1.0) < 1e-9 && after < before,
			"wave particles: subdivision shares the energy (ratio - 1)", after / e_parent - 1.0, 1e-9);

	// Determinism.
	auto run = [&]() {
		WaveParticleField r;
		KelvinSource s2 = src;
		for (int i = 0; i < 200; ++i) {
			s2.z = -U * i * 0.5;
			r.emit_kelvin(s2, i * 0.5, 0.5);
			r.update(i * 0.5);
		}
		return r.height(10.0, 20.0, 100.0);
	};
	check(run() == run(), "wave particles: bit-identical between runs");
}

// Far field vs the grid: the same hull, the cusp amplitude 20-35 m behind it from the eWave
// solver and from the wave particles.
double cusp_ratio(double U) {
	const double L = 12.0, B = 3.0, T = 0.4;
	WakeSimSettings st;
	st.size = 512;
	st.cell = 0.2;
	st.dt = 0.04;
	st.depth = 1000.0;
	WakeSim w;
	w.init(st);
	WaveParticleField f;
	KelvinSource src;
	src.speed = U;
	src.length = L;
	src.beam = B;
	src.draft = T;
	double x = 0.3, z = 0.0;
	double next_emit = 0.0;
	for (int s = 0; s < int(35.0 / st.dt); ++s) {
		z -= U * st.dt;
		w.recenter(x, z + 0.25 * st.size * st.cell);
		const double r = std::min(1.0, w.time() / 2.0);
		w.step({ smooth_patch(hull(x, z, L, B, T, st.cell), 0.3 * T, st.cell) }, r * r * (3.0 - 2.0 * r)); // as in the game
		if (w.time() >= next_emit) {
			src.x = x;
			src.z = z - 0.5 * L;
			f.emit_kelvin(src, w.time(), 0.2);
			f.update(w.time());
			next_emit += 0.2;
		}
	}
	const double kelvin = std::asin(1.0 / 3.0);
	double grid = 0.0, particles = 0.0;
	for (double r = 20.0; r < 35.0; r += 0.25) {
		for (double off = -2.0; off <= 2.0; off += 0.5) {
			const double px = x + r * std::sin(kelvin) + off, pz = z - 0.5 * L + r * std::cos(kelvin);
			grid = std::max(grid, std::abs(w.height_at(px, pz)));
			particles = std::max(particles, std::abs(f.height(px, pz, w.time())));
		}
	}
	std::printf("INFO U = %.1f m/s: cusp amplitude 20-35 m behind: grid %.4f m, particles %.4f m\n", U, grid, particles);
	return particles / grid;
}

void test_wave_particle_calibration() {
	// Calibrated at 3 m/s (Fr 0.28); 4 m/s (Fr 0.37) checks the speed scaling.
	const double a = cusp_ratio(3.0), b = cusp_ratio(4.0);
	check(a > 0.8 && a < 1.25, "wave particles: far-field cusp amplitude matches the grid, Fr 0.28 (ratio)", a, 1.25);
	check(b > 0.5 && b < 2.0, "wave particles: ... and at Fr 0.37 (ratio)", b, 2.0);
}

int main() {
	test_wave_particles();
	test_wave_particle_calibration();
	test_smooth_patch();
	test_obstacle_field();
	test_obstacle_waves();
	test_breaking_foam();
	test_turbulence();
	test_exact_dispersion();
	test_recenter_and_determinism();
	test_static_dent();
	test_kelvin_wake();
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
