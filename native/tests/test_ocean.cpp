// Unit tests for the CPU ocean (native/src/ocean). Built and run by `nix flake check`.
#include "ocean/fft.h"
#include "ocean/spectrum.h"
#include "ocean/wave_field.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using namespace marisim::ocean;

namespace {

int failures = 0;

void check(bool ok, const char *what, double value = 0.0, double limit = 0.0) {
	std::printf("%s %-60s value=%.3e limit=%.3e\n", ok ? "PASS" : "FAIL", what, value, limit);
	if (!ok) {
		++failures;
	}
}

// Cascade 1 of main.tscn.
CascadeParams main_cascade() {
	CascadeParams p;
	p.tile_length_x = p.tile_length_y = 88.0;
	p.wind_speed = 10.0;
	p.wind_direction_deg = 20.0;
	p.fetch_length_km = 150.0;
	p.swell = 0.8;
	p.spread = 0.2;
	p.detail = 1.0;
	p.seed_x = 1234;
	p.seed_y = -4321;
	p.map_size = 1024;
	return p;
}

void test_fft_matches_dft() {
	std::mt19937 rng(1);
	std::uniform_real_distribution<double> u(-1.0, 1.0);
	for (int n : { 4, 8, 16 }) {
		std::vector<Complex> in(n * n), out;
		for (auto &c : in) {
			c = Complex(u(rng), u(rng));
		}
		out = in;
		InverseFFT2D(n).transform(out);
		double err = 0.0;
		for (int r = 0; r < n; ++r) {
			for (int c = 0; c < n; ++c) {
				Complex ref;
				for (int a = 0; a < n; ++a) {
					for (int b = 0; b < n; ++b) {
						const double ph = 2.0 * M_PI * (a * r + b * c) / n;
						ref += in[a * n + b] * Complex(std::cos(ph), std::sin(ph));
					}
				}
				err = std::max(err, std::abs(ref - out[r * n + c]));
			}
		}
		check(err < 1e-10, "inverse FFT matches naive DFT", err, 1e-10);
	}
}

void test_spectrum_basics() {
	const CascadeParams p = main_cascade();
	const SpectrumInputs in = make_spectrum_inputs(p);
	const Complex dc = spectrum_amplitude(in, p.map_size / 2, p.map_size / 2, p.map_size);
	check(std::abs(dc) == 0.0, "spectrum is zero at k = 0", std::abs(dc), 0.0);

	bool finite = true;
	for (int ix = 0; ix < p.map_size; ix += 7) {
		for (int iy = 0; iy < p.map_size; iy += 7) {
			const Complex h = spectrum_amplitude(in, ix, iy, p.map_size);
			finite = finite && std::isfinite(h.real()) && std::isfinite(h.imag());
		}
	}
	check(finite, "spectrum finite over the grid");

	CascadeParams other = p;
	other.seed_x += 1;
	const Complex a = spectrum_amplitude(in, 600, 530, p.map_size);
	const Complex b = spectrum_amplitude(make_spectrum_inputs(other), 600, 530, p.map_size);
	check(a != b, "different seed gives different waves");
}

// Root-mean-square of grid-sampled vs exact field over random points, relative to the RMS
// of the exact field. Returns the worst of the three channels.
double grid_error(const CascadeField &f, int samples) {
	std::mt19937 rng(7);
	std::uniform_real_distribution<double> u(-500.0, 500.0);
	double err[3] = {}, sig[3] = {};
	for (int i = 0; i < samples; ++i) {
		const double x = u(rng), z = u(rng);
		const Vec3d g = f.sample(x, z), e = f.sample_exact(x, z);
		const double ge[3] = { g.x, g.y, g.z }, ee[3] = { e.x, e.y, e.z };
		for (int c = 0; c < 3; ++c) {
			err[c] += (ge[c] - ee[c]) * (ge[c] - ee[c]);
			sig[c] += ee[c] * ee[c];
		}
	}
	double worst = 0.0;
	for (int c = 0; c < 3; ++c) {
		worst = std::max(worst, std::sqrt(err[c] / sig[c]));
	}
	return worst;
}

void test_grid_sampling() {
	for (int oversample : { 1, 2, 4 }) {
		WaveField field;
		field.set_settings({ 4.0, oversample });
		field.add_cascade(main_cascade());
		field.evaluate({ 120.0 });
		const CascadeField &c = field.cascade(0);

		// Grid nodes are exact (up to FFT rounding).
		double node_err = 0.0, node_sig = 0.0;
		for (int a = 0; a < c.grid_size(); a += 3) {
			for (int b = 0; b < c.grid_size(); b += 5) {
				const double x = a * c.params().tile_length_x / c.grid_size();
				const double z = b * c.params().tile_length_y / c.grid_size();
				node_err = std::max(node_err, std::abs(c.sample(x, z).y - c.sample_exact(x, z).y));
				node_sig = std::max(node_sig, std::abs(c.sample_exact(x, z).y));
			}
		}
		char label[96];
		std::snprintf(label, sizeof label, "grid nodes exact (oversample %d, grid %d, band %d)", oversample, c.grid_size(), c.band());
		check(node_err < 1e-9 * node_sig, label, node_err, 1e-9 * node_sig);

		const double rel = grid_error(c, 2000);
		const double limit = oversample >= 2 ? 0.02 : 0.10;
		std::snprintf(label, sizeof label, "Catmull-Rom between nodes, rel RMS (oversample %d)", oversample);
		check(rel < limit, label, rel, limit);
	}
}

WaveField main_scene_field() {
	WaveField field;
	CascadeParams c1 = main_cascade();
	CascadeParams c2 = main_cascade();
	c2.tile_length_x = c2.tile_length_y = 57.0;
	c2.displacement_scale = 0.75;
	c2.wind_speed = 5.0;
	c2.wind_direction_deg = 15.0;
	c2.spread = 0.4;
	c2.seed_x = -77;
	c2.seed_y = 905;
	CascadeParams c3 = main_cascade();
	c3.tile_length_x = c3.tile_length_y = 16.0;
	c3.displacement_scale = 0.0;
	field.add_cascade(c1);
	field.add_cascade(c2);
	field.add_cascade(c3);
	return field;
}

void test_gradient() {
	WaveField field = main_scene_field();
	field.evaluate({ 120.0, 120.0 + M_PI, 120.0 + 2 * M_PI });
	std::mt19937 rng(5);
	std::uniform_real_distribution<double> u(-300.0, 300.0);
	const double h = 1e-5;
	double worst = 0.0;
	for (int i = 0; i < 500; ++i) {
		const double x = u(rng), z = u(rng);
		Vec3d d, d_dx, d_dz;
		field.displacement_with_gradient(x, z, d, d_dx, d_dz);
		const Vec3d px = field.displacement(x + h, z), mx = field.displacement(x - h, z);
		const Vec3d pz = field.displacement(x, z + h), mz = field.displacement(x, z - h);
		const double fd[6] = { (px.x - mx.x) / (2 * h), (px.y - mx.y) / (2 * h), (px.z - mx.z) / (2 * h),
			(pz.x - mz.x) / (2 * h), (pz.y - mz.y) / (2 * h), (pz.z - mz.z) / (2 * h) };
		const double an[6] = { d_dx.x, d_dx.y, d_dx.z, d_dz.x, d_dz.y, d_dz.z };
		for (int c = 0; c < 6; ++c) {
			worst = std::max(worst, std::abs(fd[c] - an[c]));
		}
		if (std::abs(d.y - field.displacement(x, z).y) > 1e-12) {
			worst = 1e9;
		}
	}
	check(worst < 1e-5, "analytic gradient matches finite differences", worst, 1e-5);
}

void test_height_inversion() {
	WaveField field = main_scene_field();
	field.evaluate({ 120.0, 120.0 + M_PI, 120.0 + 2 * M_PI });
	std::mt19937 rng(3);
	std::uniform_real_distribution<double> u(-300.0, 300.0);
	std::vector<double> res;
	for (int i = 0; i < 5000; ++i) {
		double r;
		field.height(u(rng), u(rng), 5, &r);
		res.push_back(r);
	}
	std::sort(res.begin(), res.end());
	check(res[res.size() / 2] < 1e-6, "height inversion residual, median (m)", res[res.size() / 2], 1e-6);
	check(res[res.size() * 99 / 100] < 1e-3, "height inversion residual, p99 (m)", res[res.size() * 99 / 100], 1e-3);
	check(res.back() < 5e-2, "height inversion residual, max (m)", res.back(), 5e-2);
}

void test_determinism_and_far_coordinates() {
	WaveField a = main_scene_field(), b = main_scene_field();
	const std::vector<double> t = { 500.25, 501.0, 502.0 };
	a.evaluate(t);
	b.evaluate(t);
	bool same = true;
	for (int i = 0; i < 100; ++i) {
		const double x = i * 13.37 - 600.0, z = i * -7.1 + 250.0;
		same = same && a.height(x, z) == b.height(x, z);
	}
	check(same, "two identical fields give bit-identical heights");

	// Floating origin: tiling must hold exactly far from the origin (88 m tile, 1000 tiles out).
	const double far = 88.0 * 1000.0;
	const double near_h = a.cascade(0).sample(3.25, 4.5).y;
	const double far_h = a.cascade(0).sample(far + 3.25, -far + 4.5).y;
	check(std::abs(near_h - far_h) < 1e-9, "periodic at 88 km from origin", std::abs(near_h - far_h), 1e-9);
}

void report_cost() {
	WaveField field = main_scene_field();
	const auto t0 = std::chrono::steady_clock::now();
	const int steps = 200;
	for (int i = 0; i < steps; ++i) {
		field.evaluate({ 120.0 + i / 120.0, 123.0 + i / 120.0, 126.0 + i / 120.0 });
	}
	const auto t1 = std::chrono::steady_clock::now();
	double acc = 0.0;
	const int samples = 100000;
	for (int i = 0; i < samples; ++i) {
		acc += field.height(i * 0.37, i * 0.11);
	}
	const auto t2 = std::chrono::steady_clock::now();
	const double eval_us = std::chrono::duration<double, std::micro>(t1 - t0).count() / steps;
	const double height_us = std::chrono::duration<double, std::micro>(t2 - t1).count() / samples;
	std::printf("INFO evaluate(): %.1f us per physics step; height(): %.3f us per point (checksum %.3f)\n", eval_us, height_us, acc);
	for (int i = 0; i < field.cascade_count(); ++i) {
		const CascadeField &c = field.cascade(i);
		std::printf("INFO cascade %d: tile %.0f m, band %d, grid %d, shortest wave %.2f m, variance kept %.1f%%\n", i,
				c.params().tile_length_x, c.band(), c.grid_size(), c.min_wavelength(), 100.0 * c.variance_fraction());
	}
}

// Waves run toward wind_direction_deg, an angle from +x toward +z: the sea a little later looks
// like the sea now, moved that way, and not like it moved the other way.
void test_waves_run_with_the_wind() {
	for (const double degrees : { 20.0, 110.0, -70.0 }) {
		CascadeParams p = main_cascade();
		p.wind_direction_deg = degrees;
		WaveField f;
		f.add_cascade(p);
		const double cx = std::cos(degrees * M_PI / 180.0), cz = std::sin(degrees * M_PI / 180.0);
		constexpr int N = 40;
		constexpr double step = 7.0; // m, about how far the long waves get in 0.7 s
		std::vector<double> now, with, against;
		f.evaluate({ 100.0 });
		for (int i = 0; i < N * N; ++i) {
			now.push_back(f.displacement(2.2 * (i % N), 2.2 * (i / N)).y);
		}
		f.evaluate({ 100.7 });
		for (int i = 0; i < N * N; ++i) {
			const double x = 2.2 * (i % N), z = 2.2 * (i / N);
			with.push_back(f.displacement(x + step * cx, z + step * cz).y);
			against.push_back(f.displacement(x - step * cx, z - step * cz).y);
		}
		const auto match = [&](const std::vector<double> &later) {
			double ab = 0.0, aa = 0.0, bb = 0.0;
			for (size_t i = 0; i < now.size(); ++i) {
				ab += now[i] * later[i];
				aa += now[i] * now[i];
				bb += later[i] * later[i];
			}
			return ab / std::sqrt(aa * bb);
		};
		const double w = match(with), a = match(against);
		std::printf("INFO waves toward %.0f deg: match %.2f that way, %.2f the other\n", degrees, w, a);
		check(w > a + 0.4, "waves run toward wind_direction_deg (correlation)", w, a + 0.4);
	}
}

// The waves below the surface: the surface's own height and rise at depth 0, linear wave theory
// further down.
void test_below_surface() {
	WaveField::Settings s;
	s.below_surface = true;
	WaveField f;
	f.set_settings(s);
	f.add_cascade(main_cascade());
	const CascadeField &c = f.cascade(0);
	const double t = 100.0, h = 1e-3;
	std::mt19937 rng(7);
	std::uniform_real_distribution<double> u(-200.0, 200.0);
	struct Point {
		double x, z, before, after;
	};
	std::vector<Point> points(300);
	f.evaluate({ t - h });
	for (Point &q : points) {
		q.x = u(rng);
		q.z = u(rng);
		q.before = f.displacement(q.x, q.z).y;
	}
	f.evaluate({ t + h });
	for (Point &q : points) {
		q.after = f.displacement(q.x, q.z).y;
	}
	f.evaluate({ t });
	double head0 = 0.0, rise0 = 0.0;
	for (const Point &q : points) {
		const WaterMotion m = f.below(q.x, q.z, 0.0);
		head0 = std::max(head0, std::abs(m.head - f.displacement(q.x, q.z).y));
		rise0 = std::max(rise0, std::abs(m.rise - (q.after - q.before) / (2.0 * h)));
	}
	check(head0 < 1e-12, "below(0): head is the surface height (m)", head0, 1e-12);
	check(rise0 < 1e-3, "below(0): rise is the surface's rate of change (m/s)", rise0, 1e-3);
	for (const double depth : { 0.5, 1.0, 2.0, 3.5, 7.0, 10.0, 16.0, 20.0 }) {
		double eh = 0.0, er = 0.0, hh = 0.0, rr = 0.0;
		for (const Point &q : points) {
			const WaterMotion m = c.below(q.x, q.z, depth), e = c.below_exact(q.x, q.z, depth);
			const WaterMotion top = c.below_exact(q.x, q.z, 0.0);
			eh += (m.head - e.head) * (m.head - e.head);
			er += (m.rise - e.rise) * (m.rise - e.rise);
			hh += top.head * top.head;
			rr += top.rise * top.rise;
		}
		eh = std::sqrt(eh / hh);
		er = std::sqrt(er / rr);
		std::printf("INFO %.1f m down: head off by %.1f %% and rise by %.1f %% of their size at the surface\n", depth, 100.0 * eh, 100.0 * er);
		check(std::max(eh, er) < 0.07, "waves at depth follow linear theory (rms)", std::max(eh, er), 0.07);
	}
	check(std::abs(c.below(3.0, 4.0, 20.0).rise) < 1e-9, "no vertical motion at the seabed (m/s)", c.below(3.0, 4.0, 20.0).rise, 1e-9);
}

} // namespace

// The wave pattern belongs to the seed and the sea state, not to the resolution (a graphics
// setting on the GPU side): ships must feel the same sea whatever it is.
void test_map_size_independence() {
	double worst = 0.0;
	for (int size : { 128, 256, 512 }) {
		WaveField a, b;
		CascadeParams p = main_cascade();
		a.add_cascade(p);
		p.map_size = size;
		b.add_cascade(p);
		a.evaluate({ 120.0 });
		b.evaluate({ 120.0 });
		for (int i = 0; i < 200; ++i) {
			worst = std::max(worst, std::abs(a.height(3.7 * i, -2.9 * i) - b.height(3.7 * i, -2.9 * i)));
		}
	}
	check(worst < 1e-9, "same waves at map sizes 128, 256, 512 and 1024 (m)", worst, 1e-9);
}

// The sea flattens in water shallower than ShoreFade::wave_depth, like the rendered one.
void test_shore_fade() {
	WaveField open = main_scene_field(), shore = main_scene_field();
	ObstacleField f;
	f.init(-100.0, -100.0, 2.0, 100, 100, 14.0);
	f.add_polygon({ 20, -100, 100, -100, 100, 100, 20, 100 }, 3, 1.0); // beach east of x = 20
	f.finalize();
	f.slope_shore(3, 60.0, 9.0);
	shore.set_shore(&f);
	const std::vector<double> t = { 120.0, 120.0 + M_PI, 120.0 + 2 * M_PI };
	open.evaluate(t);
	shore.evaluate(t);
	double land = 0.0, off = 0.0, grad = 0.0, residual = 0.0, formula = 0.0;
	for (int i = 0; i < 180; ++i) {
		const double z = -90.0 + i;
		land = std::max(land, std::abs(shore.height(60.0, z)));
		off = std::max(off, std::abs(shore.height(-300.0, z) - open.height(-300.0, z)));
		const double x = -40.0 + 0.3 * i;
		double r;
		shore.height(x, z, 8, &r);
		residual = std::max(residual, r);
		const double depth = f.sample(x, z).depth, s = std::clamp(depth / 6.0, 0.0, 1.0);
		formula = std::max(formula, std::abs(shore.displacement(x, z).y - open.displacement(x, z).y * s * s * (3 - 2 * s)));
		Vec3d d, dx, dz;
		shore.displacement_with_gradient(x + 0.21, z + 0.13, d, dx, dz);
		const double e = 1e-5;
		grad = std::max(grad, std::abs((shore.displacement(x + 0.21 + e, z + 0.13).y - shore.displacement(x + 0.21 - e, z + 0.13).y) / (2 * e) - dx.y));
		grad = std::max(grad, std::abs((shore.displacement(x + 0.21, z + 0.13 + e).y - shore.displacement(x + 0.21, z + 0.13 - e).y) / (2 * e) - dz.y));
	}
	check(land == 0.0, "no waves on land (m)", land, 0.0);
	check(off == 0.0, "open sea unchanged by a distant shore (m)", off, 0.0);
	check(formula < 1e-6, "shallows: displacement x smoothstep(0, 6 m, depth), as water.gdshader (m)", formula, 1e-6);
	check(grad < 1e-4, "shallows: analytic gradient vs finite differences", grad, 1e-4);
	check(residual < 1e-2, "shallows: height inversion residual, max (m)", residual, 1e-2);
}

int main() {
	test_waves_run_with_the_wind();
	test_below_surface();
	test_map_size_independence();
	test_shore_fade();
	test_fft_matches_dft();
	test_spectrum_basics();
	test_grid_sampling();
	test_gradient();
	test_height_inversion();
	test_determinism_and_far_coordinates();
	report_cost();
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
