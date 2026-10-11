#include "ocean_sampler.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <vector>

using namespace godot;
using marisim::ocean::CascadeField;
using marisim::ocean::CascadeParams;
using marisim::ocean::Vec3d;
using marisim::ocean::WaveField;

void OceanSampler::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_min_wavelength", "metres"), &OceanSampler::set_min_wavelength);
	ClassDB::bind_method(D_METHOD("get_min_wavelength"), &OceanSampler::get_min_wavelength);
	ClassDB::bind_method(D_METHOD("set_oversample", "factor"), &OceanSampler::set_oversample);
	ClassDB::bind_method(D_METHOD("get_oversample"), &OceanSampler::get_oversample);
	ClassDB::bind_method(D_METHOD("set_depth", "metres"), &OceanSampler::set_depth);
	ClassDB::bind_method(D_METHOD("get_depth"), &OceanSampler::get_depth);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_wavelength"), "set_min_wavelength", "get_min_wavelength");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "oversample"), "set_oversample", "get_oversample");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "depth"), "set_depth", "get_depth");

	ClassDB::bind_method(D_METHOD("add_cascade", "params", "map_size"), &OceanSampler::add_cascade);
	ClassDB::bind_method(D_METHOD("clear"), &OceanSampler::clear);
	ClassDB::bind_method(D_METHOD("get_cascade_count"), &OceanSampler::get_cascade_count);
	ClassDB::bind_method(D_METHOD("get_cascade_info", "index"), &OceanSampler::get_cascade_info);
	ClassDB::bind_method(D_METHOD("update", "times"), &OceanSampler::update);
	ClassDB::bind_method(D_METHOD("sample_displacement", "x", "z"), &OceanSampler::sample_displacement);
	ClassDB::bind_method(D_METHOD("sample_height", "x", "z", "iterations"), &OceanSampler::sample_height, DEFVAL(5));
	ClassDB::bind_method(D_METHOD("sample_heights", "points", "iterations"), &OceanSampler::sample_heights, DEFVAL(5));
	ClassDB::bind_method(D_METHOD("compute_reference_displacement", "params", "map_size", "time"), &OceanSampler::compute_reference_displacement);
}

void OceanSampler::set_min_wavelength(double v) {
	ERR_FAIL_COND_MSG(v <= 0.0, "min_wavelength must be positive.");
	WaveField::Settings s = field.get_settings();
	s.min_wavelength = v;
	field.set_settings(s);
}

double OceanSampler::get_min_wavelength() const {
	return field.get_settings().min_wavelength;
}

void OceanSampler::set_oversample(int v) {
	ERR_FAIL_COND_MSG(v < 1, "oversample must be at least 1.");
	WaveField::Settings s = field.get_settings();
	s.oversample = v;
	field.set_settings(s);
}

int OceanSampler::get_oversample() const {
	return field.get_settings().oversample;
}

void OceanSampler::set_depth(double v) {
	depth = v;
}

double OceanSampler::get_depth() const {
	return depth;
}

bool OceanSampler::read_params(Object *params, int map_size, CascadeParams &out) const {
	ERR_FAIL_NULL_V(params, false);
	const Vector2 tile = params->get("tile_length");
	const Vector2i seed = params->get("spectrum_seed");
	out.tile_length_x = tile.x;
	out.tile_length_y = tile.y;
	out.displacement_scale = params->get("displacement_scale");
	out.wind_speed = params->get("wind_speed");
	out.wind_direction_deg = params->get("wind_direction");
	out.fetch_length_km = params->get("fetch_length");
	out.swell = params->get("swell");
	out.spread = params->get("spread");
	out.detail = params->get("detail");
	out.depth = depth;
	out.seed_x = seed.x;
	out.seed_y = seed.y;
	out.map_size = map_size;
	return true;
}

int OceanSampler::add_cascade(Object *params, int map_size) {
	CascadeParams p;
	if (!read_params(params, map_size, p)) {
		return -1;
	}
	const int index = field.add_cascade(p);
	ERR_FAIL_COND_V_MSG(index < 0, -1, "Invalid cascade parameters (map_size must be a power of two, tile_length positive).");
	return index;
}

void OceanSampler::clear() {
	field.clear();
}

int OceanSampler::get_cascade_count() const {
	return field.cascade_count();
}

Dictionary OceanSampler::get_cascade_info(int index) const {
	Dictionary info;
	ERR_FAIL_INDEX_V(index, field.cascade_count(), info);
	const CascadeField &c = field.cascade(index);
	info["band"] = c.band();
	info["grid_size"] = c.grid_size();
	info["shortest_wavelength"] = c.min_wavelength();
	info["variance_fraction"] = c.variance_fraction();
	return info;
}

void OceanSampler::update(const PackedFloat64Array &times) {
	ERR_FAIL_COND_MSG(times.size() != field.cascade_count(), "update() needs one time per cascade.");
	std::vector<double> t(times.size());
	for (int64_t i = 0; i < times.size(); ++i) {
		t[i] = times[i];
	}
	field.evaluate(t);
}

Vector3 OceanSampler::sample_displacement(double x, double z) const {
	const Vec3d d = field.displacement(x, z);
	return Vector3(d.x, d.y, d.z);
}

double OceanSampler::sample_height(double x, double z, int iterations) const {
	return field.height(x, z, iterations);
}

PackedFloat64Array OceanSampler::sample_heights(const PackedFloat64Array &points, int iterations) const {
	PackedFloat64Array out;
	ERR_FAIL_COND_V_MSG(points.size() % 2 != 0, out, "points must be interleaved x, z pairs.");
	out.resize(points.size() / 2);
	const double *src = points.ptr();
	double *dst = out.ptrw();
	for (int64_t i = 0; i < out.size(); ++i) {
		dst[i] = field.height(src[2 * i], src[2 * i + 1], iterations);
	}
	return out;
}

PackedFloat32Array OceanSampler::compute_reference_displacement(Object *params, int map_size, double time) const {
	PackedFloat32Array out;
	CascadeParams p;
	if (!read_params(params, map_size, p)) {
		return out;
	}
	CascadeField c;
	ERR_FAIL_COND_V_MSG(!c.init(p, -1, map_size), out, "Invalid cascade parameters.");
	c.evaluate(time);
	out.resize(int64_t(map_size) * map_size * 3);
	float *dst = out.ptrw();
	for (int b = 0; b < map_size; ++b) {
		for (int a = 0; a < map_size; ++a) {
			const Vec3d d = c.node(a, b);
			float *t = dst + (size_t(b) * map_size + a) * 3;
			t[0] = float(d.x);
			t[1] = float(d.y);
			t[2] = float(d.z);
		}
	}
	return out;
}
