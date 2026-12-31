// Performance benchmarks of the engine-free core (native/src/{ocean,physics}). No Godot.
//
//   bench_core                time every workload on this machine (milliseconds)
//   bench_core --tsv          the same, as name <tab> median ms <tab> best ms
//   bench_core --count        run each workload once, for counting instructions under callgrind
//
// Times depend on the machine and on what else it is doing, so they are for people to read.
// The automatic check (nix/bench.nix, `nix-build -A benchCheck`) counts instructions instead,
// which comes out the same on every run, and compares with native/bench/baseline.tsv.
//
// Each workload is one unit of work the game does while running (a physics step, a wave
// source update) or while loading (building a sea). The CPU reference solvers that only the
// tests use (WakeSim, TurbulenceSim) are left out: the game runs those on the GPU.
#include "ocean/obstacles.h"
#include "ocean/wave_field.h"
#include "ocean/wave_particles.h"
#include "physics/hull.h"
#include "physics/mesh_hull.h"
#include "physics/turbulence_source.h"
#include "physics/world.h"

#include <valgrind/callgrind.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace marisim;
using namespace marisim::physics;

namespace {

bool counting = false;
bool tsv = false;
double sink = 0.0; // results end up here and are printed, so no work can be optimised away

// Measures `work`, which must do the same amount of work every time it is called.
template <typename F>
void measure(const char *name, int repeats, F &&work) {
	if (counting) {
		CALLGRIND_START_INSTRUMENTATION;
		CALLGRIND_ZERO_STATS;
		sink += work();
		CALLGRIND_DUMP_STATS_AT(name);
		CALLGRIND_STOP_INSTRUMENTATION;
		return;
	}
	std::vector<double> ms;
	for (int i = 0; i < repeats; ++i) {
		const auto t0 = std::chrono::steady_clock::now();
		sink += work();
		ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
	}
	std::sort(ms.begin(), ms.end());
	if (tsv) {
		std::printf("%s\t%.6f\t%.6f\n", name, ms[ms.size() / 2], ms.front());
	} else {
		std::printf("%-28s %10.4f ms   best %10.4f ms\n", name, ms[ms.size() / 2], ms.front());
	}
}

// The game's sea: main.tscn's three cascades with the "moderate breeze" preset of
// assets/sim/weather.gd. The third only makes ripples; physics keeps it at zero height.
std::vector<ocean::CascadeParams> moderate_sea() {
	ocean::CascadeParams a;
	a.tile_length_x = a.tile_length_y = 88.0;
	a.displacement_scale = 0.3;
	a.wind_speed = 10.0;
	a.wind_direction_deg = 20.0;
	a.fetch_length_km = 150.0;
	a.swell = 0.8;
	a.spread = 0.2;
	a.seed_x = 1234;
	a.seed_y = -4321;
	ocean::CascadeParams b = a;
	b.tile_length_x = b.tile_length_y = 57.0;
	b.displacement_scale = 0.225;
	b.wind_speed = 5.0;
	b.wind_direction_deg = 15.0;
	b.spread = 0.4;
	b.seed_x = -77;
	b.seed_y = 905;
	ocean::CascadeParams c = b;
	c.tile_length_x = c.tile_length_y = 16.0;
	c.displacement_scale = 0.0;
	c.wind_speed = 20.0;
	c.wind_direction_deg = 20.0;
	c.fetch_length_km = 550.0;
	c.seed_x = 42;
	c.seed_y = 4242;
	return { a, b, c };
}

double time_offset(int cascade) { return 120.0 + M_PI * cascade; } // as water.gd

void add_sea(World &w) {
	const auto sea = moderate_sea();
	for (size_t i = 0; i < sea.size(); ++i) {
		w.add_ocean_cascade(sea[i], time_offset(int(i)));
	}
	w.wind = { 8.0, 0.0, 6.0 };
	w.gusts.strength = 1.0;
	w.wave_hs = 2.0;
}

// A 60 m coaster at 3.5 m draft, steaming at full ahead.
int add_ship(World &w, double x, double z) {
	const HullMesh hull = make_ship_hull(ShipHullShape());
	const double mass = 1025.0 * displaced_volume_at_draft(hull, 3.5);
	const int id = w.add_hull_body(hull, mass, { 0, 4.5, 1.0 }, { 15, 15.6, 4.56 }, { x, -3.5, z }, 0.0);
	w.estimate_mmg(id, 3.5);
	w.enable_mmg(id, 3.5);
	w.body(id).propulsion.rpm = w.body(id).propulsion.rpm_target = w.body(id).propulsion.max_rpm;
	return id;
}

double run_steps(World &w, int n) {
	for (int i = 0; i < n; ++i) {
		w.step();
	}
	return w.body(0).state.centre_of_mass.y;
}

constexpr double SECOND = 120; // physics steps

void bench_sea() {
	const auto sea = moderate_sea();
	// Choosing a weather preset or starting a scene; this is a visible hitch if it gets slow.
	measure("load_build_sea", 5, [&] {
		ocean::WaveField f;
		for (const auto &p : sea) {
			f.add_cascade(p);
		}
		return double(f.cascade_count());
	});

	ocean::WaveField f;
	for (const auto &p : sea) {
		f.add_cascade(p);
	}
	// Once per physics step.
	int k = 0;
	measure("sea_update", 200, [&] {
		const double t = k++ / SECOND;
		f.evaluate({ time_offset(0) + t, time_offset(1) + t, time_offset(2) + t });
		return f.displacement(1.0, 2.0).y;
	});
	// Cold queries, as buoys or cameras make them (hulls use warm starts, inside world steps).
	measure("sea_height_x1000", 50, [&] {
		double sum = 0.0;
		for (int i = 0; i < 1000; ++i) {
			sum += f.height(1834567.0 + 0.37 * i, -3456789.0 + 0.91 * i);
		}
		return sum;
	});
}

void bench_ships() {
	{
		World w;
		add_sea(w);
		add_ship(w, 0.0, 0.0);
		run_steps(w, 2 * int(SECOND));
		// A tenth of a second: 12 physics steps.
		measure("ship_at_sea_x12_steps", 60, [&] { return run_steps(w, 12); });

		// The wave and foam sources the game computes 60 times a second (sim_world.cpp).
		measure("ship_wave_sources", 60, [&] {
			const HullBody &b = w.body(0);
			const auto p = hull_pressure_patch(b, 0.5);
			float deepest = 0.0f;
			for (float d : p.depth) {
				deepest = std::max(deepest, d);
			}
			const auto s = ocean::smooth_patch(p, b.wave_source_smoothing * deepest, 0.5);
			const auto t = hull_turbulence_patch(b, 0.5, p);
			return double(s.depth.size() + t.data.size());
		});
	}
	{
		// How the cost grows with traffic.
		World w;
		add_sea(w);
		for (int i = 0; i < 8; ++i) {
			add_ship(w, 200.0 * i, 0.0);
		}
		run_steps(w, int(SECOND) / 2);
		measure("eight_ships_x12_steps", 30, [&] { return run_steps(w, 12); });
	}
}

void bench_harbour() {
	auto make = [] {
		auto f = std::make_unique<ocean::ObstacleField>();
		f->init(-300.0, -300.0, 1.0, 600, 600, 12.0);
		f->add_polygon({ 20, -300, 300, -300, 300, 300, 20, 300 }, 1, 2.0);
		f->add_polygon({ -300, 150, -100, 150, -100, 300, -300, 300 }, 3, 1.0);
		f->finalize();
		return f;
	};
	measure("load_build_harbour", 10, [&] { return double(make()->distances()[1234]); });

	const auto field = make();
	World w;
	add_sea(w);
	const int id = add_ship(w, 11.0, 0.0);
	w.body(id).propulsion.rpm = w.body(id).propulsion.rpm_target = 0.0;
	w.obstacles = field.get();
	for (double z : { -25.0, 25.0 }) {
		MooringLine l;
		l.body = id;
		l.fairlead_hull = { 5.0, 7.0, z };
		l.bollard = { 24.0, 2.0, z * 1.4 };
		l.rest_length = 18.0;
		w.lines.push_back(l);
		Tug t;
		t.body = id;
		t.point_hull = { -6.0, 3.0, 0.8 * z };
		t.max_force = 1.0e5;
		t.command = 1.0;
		w.tugs.push_back(t);
	}
	run_steps(w, 5 * int(SECOND));
	measure("alongside_quay_x12_steps", 60, [&] { return run_steps(w, 12); });
}

void bench_far_waves() {
	// A ship that has been under way for five minutes: its wave train updates twice a second.
	ocean::WaveParticleField field;
	ocean::KelvinSource src;
	src.speed = 6.0;
	src.length = 60.0;
	src.beam = 12.0;
	src.draft = 3.5;
	double t = 0.0;
	auto tick = [&] {
		t += 0.5;
		src.z = -src.speed * t;
		field.emit_kelvin(src, t, 0.5);
		field.update(t);
		return double(field.particles().size());
	};
	while (t < 300.0) {
		tick();
	}
	measure("far_waves_update", 200, tick);
}

void bench_import() {
	// Making a physics hull from a ship's 3D model.
	const HullMesh ship = make_ship_hull(ShipHullShape());
	std::vector<Vec3> triangles;
	for (int i : ship.indices) {
		triangles.push_back(ship.vertices[i]);
	}
	measure("load_hull_from_model", 10, [&] {
		return hull_from_triangles(triangles, MeshHullOptions()).hull.volume();
	});
}

} // namespace

int main(int argc, char **argv) {
	for (int i = 1; i < argc; ++i) {
		if (!std::strcmp(argv[i], "--count")) {
			counting = true;
		} else if (!std::strcmp(argv[i], "--tsv")) {
			tsv = true;
		} else {
			std::fprintf(stderr, "usage: bench_core [--tsv | --count]\n");
			return 2;
		}
	}
	bench_sea();
	bench_ships();
	bench_harbour();
	bench_far_waves();
	bench_import();
	std::fprintf(stderr, "(checksum %.6g)\n", sink);
	return 0;
}
