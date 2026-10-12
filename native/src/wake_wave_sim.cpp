#include "wake_wave_sim.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/error_macros.hpp>

#include <cmath>
#include <vector>

using namespace godot;
using marisim::ocean::PressurePatch;

void WakeWaveSim::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "size", "cell", "dt", "depth"), &WakeWaveSim::setup);
	ClassDB::bind_method(D_METHOD("recenter", "x", "z"), &WakeWaveSim::recenter);
	ClassDB::bind_method(D_METHOD("step", "patches", "source_scale", "turbulence_patches"), &WakeWaveSim::step, DEFVAL(1.0), DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("get_turbulence"), &WakeWaveSim::get_turbulence);
	ClassDB::bind_method(D_METHOD("set_wave_advection", "weight"), &WakeWaveSim::set_wave_advection);
	ClassDB::bind_method(D_METHOD("set_obstacles", "obstacles"), &WakeWaveSim::set_obstacles);
	ClassDB::bind_method(D_METHOD("set_depth_levels", "depths"), &WakeWaveSim::set_depth_levels);
	ClassDB::bind_method(D_METHOD("get_heights"), &WakeWaveSim::get_heights);
	ClassDB::bind_method(D_METHOD("get_origin_x"), &WakeWaveSim::get_origin_x);
	ClassDB::bind_method(D_METHOD("get_origin_z"), &WakeWaveSim::get_origin_z);
	ClassDB::bind_method(D_METHOD("get_time"), &WakeWaveSim::get_time);
	ClassDB::bind_static_method("WakeWaveSim", D_METHOD("measure_kelvin", "heights", "size", "cell", "origin_x", "origin_z", "x", "z", "direction", "speed"), &WakeWaveSim::measure_kelvin);
	ClassDB::bind_static_method("WakeWaveSim", D_METHOD("make_hull_patch", "x", "z", "length", "beam", "depth", "cell"), &WakeWaveSim::make_hull_patch);
}

bool WakeWaveSim::setup(int size, double cell, double dt, double depth) {
	marisim::ocean::WakeSimSettings s;
	s.size = size;
	s.cell = cell;
	s.dt = dt;
	s.depth = depth;
	ERR_FAIL_COND_V_MSG(!sim.init(s), false, "WakeWaveSim: size must be a power of two, cell and dt positive.");
	marisim::ocean::TurbulenceSettings t;
	t.size = size;
	t.cell = cell;
	t.dt = dt;
	turbulence.init(t);
	return true;
}

void WakeWaveSim::recenter(double x, double z) {
	sim.recenter(x, z);
	turbulence.recenter(x, z);
}

marisim::ocean::TurbulencePatch WakeWaveSim::to_turbulence_patch(const Dictionary &d) {
	marisim::ocean::TurbulencePatch p;
	p.x0 = int64_t(d.get("x0", 0));
	p.z0 = int64_t(d.get("z0", 0));
	p.width = int(d.get("width", 0));
	p.height = int(d.get("height", 0));
	const PackedFloat32Array data = d.get("data", PackedFloat32Array());
	if (data.size() != int64_t(p.width) * p.height * marisim::ocean::TurbulencePatch::STRIDE) {
		p.width = p.height = 0;
		return p;
	}
	p.data.assign(data.ptr(), data.ptr() + data.size());
	return p;
}

Dictionary WakeWaveSim::from_turbulence_patch(const marisim::ocean::TurbulencePatch &p) {
	Dictionary d;
	d["x0"] = p.x0;
	d["z0"] = p.z0;
	d["width"] = p.width;
	d["height"] = p.height;
	PackedFloat32Array data;
	data.resize(int64_t(p.data.size()));
	std::copy(p.data.begin(), p.data.end(), data.ptrw());
	d["data"] = data;
	return d;
}

void WakeWaveSim::set_obstacles(const Ref<WakeObstacles> &o) {
	obstacles = o;
	ERR_FAIL_COND_MSG(o.is_valid() && !o->get_field().finalized(), "WakeWaveSim: finalize() the obstacles first.");
	sim.set_obstacles(o.is_valid() ? &o->get_field() : nullptr);
}

void WakeWaveSim::set_depth_levels(const PackedFloat64Array &depths) {
	marisim::ocean::WakeSimSettings s = sim.settings();
	s.depth_levels.assign(depths.ptr(), depths.ptr() + depths.size());
	ERR_FAIL_COND_MSG(!sim.init(s), "WakeWaveSim: invalid settings.");
	sim.set_obstacles(obstacles.is_valid() ? &obstacles->get_field() : nullptr);
}

void WakeWaveSim::set_wave_advection(double weight) {
	marisim::ocean::TurbulenceSettings t = turbulence.settings();
	t.wave_advection = weight;
	turbulence.init(t);
}

PackedFloat32Array WakeWaveSim::get_turbulence() const {
	PackedFloat32Array out;
	const std::vector<double> &q = turbulence.state();
	out.resize(int64_t(q.size()));
	float *w = out.ptrw();
	for (size_t i = 0; i < q.size(); ++i) {
		w[i] = float(q[i]);
	}
	return out;
}

PressurePatch WakeWaveSim::to_patch(const Dictionary &d) {
	PressurePatch p;
	p.x0 = int64_t(d.get("x0", 0));
	p.z0 = int64_t(d.get("z0", 0));
	p.width = int(d.get("width", 0));
	p.height = int(d.get("height", 0));
	const PackedFloat32Array depth = d.get("depth", PackedFloat32Array());
	if (depth.size() != int64_t(p.width) * p.height) {
		p.width = p.height = 0;
		return p;
	}
	p.depth.assign(depth.ptr(), depth.ptr() + depth.size());
	return p;
}

Dictionary WakeWaveSim::from_patch(const PressurePatch &p) {
	Dictionary d;
	d["x0"] = p.x0;
	d["z0"] = p.z0;
	d["width"] = p.width;
	d["height"] = p.height;
	PackedFloat32Array depth;
	depth.resize(int64_t(p.depth.size()));
	for (size_t i = 0; i < p.depth.size(); ++i) {
		depth.set(int64_t(i), p.depth[i]);
	}
	d["depth"] = depth;
	return d;
}

void WakeWaveSim::step(const Array &patches, double source_scale, const Array &turbulence_patches) {
	std::vector<PressurePatch> ps;
	for (int64_t i = 0; i < patches.size(); ++i) {
		ps.push_back(to_patch(patches[i]));
	}
	sim.step(ps, source_scale);
	std::vector<marisim::ocean::TurbulencePatch> ts;
	for (int64_t i = 0; i < turbulence_patches.size(); ++i) {
		ts.push_back(to_turbulence_patch(turbulence_patches[i]));
	}
	turbulence.step(ts, &sim.potentials(), &sim.heights(), &sim.cell_info());
}

PackedFloat32Array WakeWaveSim::get_heights() const {
	PackedFloat32Array out;
	const std::vector<double> &h = sim.heights();
	out.resize(int64_t(h.size()));
	float *w = out.ptrw();
	for (size_t i = 0; i < h.size(); ++i) {
		w[i] = float(h[i]);
	}
	return out;
}

int64_t WakeWaveSim::get_origin_x() const {
	return sim.origin_x();
}

int64_t WakeWaveSim::get_origin_z() const {
	return sim.origin_z();
}

double WakeWaveSim::get_time() const {
	return sim.time();
}

Dictionary WakeWaveSim::measure_kelvin(const PackedFloat32Array &heights, int size, double cell, int64_t origin_x,
		int64_t origin_z, double x, double z, const Vector2 &direction, double speed) {
	Dictionary d;
	ERR_FAIL_COND_V_MSG(heights.size() != int64_t(size) * size, d, "heights must hold size * size values.");
	std::vector<double> h(heights.ptr(), heights.ptr() + heights.size());
	const marisim::ocean::KelvinMeasurement m = marisim::ocean::measure_kelvin(h, size, cell, origin_x, origin_z, x, z, direction.x, direction.y, speed);
	d["half_angle_deg"] = m.half_angle_deg;
	d["transverse_wavelength"] = m.transverse_wavelength;
	d["rows"] = m.rows;
	return d;
}

Dictionary WakeWaveSim::make_hull_patch(double x, double z, double length, double beam, double depth, double cell) {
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
			p.depth[size_t(j) * p.width + i] = (a > 0 && b > 0) ? float(depth * a * b) : 0.0f;
		}
	}
	return from_patch(p);
}
