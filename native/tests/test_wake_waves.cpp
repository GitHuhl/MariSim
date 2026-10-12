// Unit tests for the ship-wave solver (native/src/ocean/wake_sim). Built and run by
// nix-build -A nativeTests.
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

int main() {
	test_exact_dispersion();
	test_recenter_and_determinism();
	test_static_dent();
	test_kelvin_wake();
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
