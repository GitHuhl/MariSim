#include "wake_obstacles.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

void WakeObstacles::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "x0", "z0", "cell", "width", "height", "depth"), &WakeObstacles::setup);
	ClassDB::bind_method(D_METHOD("add_polygon", "xz", "material", "height"), &WakeObstacles::add_polygon);
	ClassDB::bind_method(D_METHOD("set_cell", "i", "j", "depth", "material"), &WakeObstacles::set_cell);
	ClassDB::bind_method(D_METHOD("set_depth_polygon", "xz", "depth"), &WakeObstacles::set_depth_polygon);
	ClassDB::bind_method(D_METHOD("slope_shore", "material", "run", "depth_at_run"), &WakeObstacles::slope_shore);
	ClassDB::bind_method(D_METHOD("finalize"), &WakeObstacles::finalize);
	ClassDB::bind_method(D_METHOD("set_material", "id", "absorption", "band"), &WakeObstacles::set_material);
	ClassDB::bind_method(D_METHOD("sample", "x", "z"), &WakeObstacles::sample);
	ClassDB::bind_method(D_METHOD("get_origin_x"), &WakeObstacles::get_origin_x);
	ClassDB::bind_method(D_METHOD("get_origin_z"), &WakeObstacles::get_origin_z);
	ClassDB::bind_method(D_METHOD("get_cell"), &WakeObstacles::get_cell);
	ClassDB::bind_method(D_METHOD("get_width"), &WakeObstacles::get_width);
	ClassDB::bind_method(D_METHOD("get_height"), &WakeObstacles::get_height);
	ClassDB::bind_method(D_METHOD("get_open_depth"), &WakeObstacles::get_open_depth);
	ClassDB::bind_method(D_METHOD("get_texture_data"), &WakeObstacles::get_texture_data);
	ClassDB::bind_method(D_METHOD("get_material_data"), &WakeObstacles::get_material_data);
	ClassDB::bind_method(D_METHOD("get_shore_data"), &WakeObstacles::get_shore_data);
	ClassDB::bind_method(D_METHOD("build_terrain", "stride", "max_depth", "colors", "seabed"), &WakeObstacles::build_terrain);
	BIND_ENUM_CONSTANT(OPEN);
	BIND_ENUM_CONSTANT(QUAY);
	BIND_ENUM_CONSTANT(RUBBLE);
	BIND_ENUM_CONSTANT(BEACH);
	BIND_ENUM_CONSTANT(ROCK);
}

bool WakeObstacles::setup(double x0, double z0, double cell, int width, int height, double depth) {
	ERR_FAIL_COND_V_MSG(depth <= 0.0, false, "WakeObstacles: open-water depth must be positive.");
	ERR_FAIL_COND_V_MSG(!field.init(x0, z0, cell, width, height, depth), false, "WakeObstacles: cell and size must be positive.");
	open_depth = depth;
	return true;
}

void WakeObstacles::add_polygon(const PackedFloat64Array &xz, int material, double height) {
	ERR_FAIL_COND_MSG(xz.size() < 6 || xz.size() % 2 != 0, "WakeObstacles: polygon needs x, z pairs (3 points or more).");
	field.add_polygon(std::vector<double>(xz.ptr(), xz.ptr() + xz.size()), material, height);
}

void WakeObstacles::set_depth_polygon(const PackedFloat64Array &xz, double depth) {
	ERR_FAIL_COND_MSG(xz.size() < 6 || xz.size() % 2 != 0, "WakeObstacles: polygon needs x, z pairs (3 points or more).");
	field.set_depth_polygon(std::vector<double>(xz.ptr(), xz.ptr() + xz.size()), depth);
}

void WakeObstacles::set_cell(int i, int j, double depth, int material) {
	field.set_cell(i, j, float(depth), material);
}

void WakeObstacles::slope_shore(int material, double run, double depth_at_run) {
	field.slope_shore(material, run, depth_at_run);
}

void WakeObstacles::finalize() {
	field.finalize();
}

void WakeObstacles::set_material(int id, double absorption, double band) {
	ERR_FAIL_COND_MSG(id < 0 || id > 15, "WakeObstacles: material ids are 0..15.");
	if (field.materials.size() <= size_t(id)) {
		field.materials.resize(id + 1);
	}
	field.materials[id] = { absorption, band };
}

Dictionary WakeObstacles::sample(double x, double z) const {
	const marisim::ocean::ObstacleSample s = field.sample(x, z);
	Dictionary d;
	d["depth"] = s.depth;
	d["distance"] = s.distance;
	d["material"] = s.material;
	return d;
}

PackedFloat32Array WakeObstacles::get_texture_data() const {
	PackedFloat32Array out;
	const size_t n = size_t(field.width()) * field.height();
	out.resize(int64_t(n * 4));
	float *w = out.ptrw();
	for (size_t k = 0; k < n; ++k) {
		w[4 * k] = field.depths()[k];
		w[4 * k + 1] = field.distances()[k];
		w[4 * k + 2] = float(field.material_ids()[k]);
		w[4 * k + 3] = 0.0f;
	}
	return out;
}

PackedFloat32Array WakeObstacles::get_shore_data() const {
	PackedFloat32Array out = get_texture_data();
	float *w = out.ptrw();
	for (int64_t k = 0; k < out.size(); k += 4) {
		const size_t m = size_t(w[k + 2]);
		w[k + 2] = m < field.materials.size() ? float(field.materials[m].absorption) : 0.0f;
	}
	return out;
}

PackedFloat32Array WakeObstacles::get_material_data() const {
	PackedFloat32Array out;
	out.resize(32);
	float *w = out.ptrw();
	for (int k = 0; k < 16; ++k) {
		const bool has = size_t(k) < field.materials.size();
		w[2 * k] = has ? float(field.materials[k].absorption) : 0.0f;
		w[2 * k + 1] = has ? float(field.materials[k].band) : 1.0f;
	}
	return out;
}

Array WakeObstacles::build_terrain(int stride, double max_depth, const PackedColorArray &colors, const Color &seabed) const {
	Array arrays;
	ERR_FAIL_COND_V(stride < 1, arrays);
	const int w = field.width(), h = field.height();
	const double c = field.cell_size();
	const int nw = (w - 1) / stride + 1, nh = (h - 1) / stride + 1;
	auto height_at = [&](int i, int j) {
		i = std::clamp(i, 0, w - 1);
		j = std::clamp(j, 0, h - 1);
		return std::max(-double(field.depths()[size_t(j) * w + i]), -max_depth);
	};
	PackedVector3Array verts, normals;
	PackedColorArray cols;
	verts.resize(int64_t(nw) * nh);
	normals.resize(verts.size());
	cols.resize(verts.size());
	for (int j = 0; j < nh; ++j) {
		for (int i = 0; i < nw; ++i) {
			const int ci = std::min(i * stride, w - 1), cj = std::min(j * stride, h - 1);
			const double y = height_at(ci, cj);
			const int64_t k = int64_t(j) * nw + i;
			verts.set(k, Vector3((ci + 0.5) * c, y, (cj + 0.5) * c));
			const double dx = (height_at(ci + stride, cj) - height_at(ci - stride, cj)) / (2.0 * stride * c);
			const double dz = (height_at(ci, cj + stride) - height_at(ci, cj - stride)) / (2.0 * stride * c);
			normals.set(k, Vector3(-dx, 1.0, -dz).normalized());
			const float d = field.depths()[size_t(cj) * w + ci];
			const int m = field.material_ids()[size_t(cj) * w + ci];
			if (d <= 0.0f) {
				cols.set(k, m < colors.size() ? colors[m] : Color(0.5, 0.48, 0.42));
			} else {
				cols.set(k, seabed.darkened(float(std::clamp(double(d) / max_depth, 0.0, 0.6))));
			}
		}
	}
	PackedInt32Array idx;
	idx.resize(int64_t(nw - 1) * (nh - 1) * 6);
	int64_t n = 0;
	for (int j = 0; j + 1 < nh; ++j) {
		for (int i = 0; i + 1 < nw; ++i) {
			const int a = j * nw + i;
			// Clockwise seen from above (Godot front faces).
			idx.set(n++, a);
			idx.set(n++, a + 1);
			idx.set(n++, a + nw);
			idx.set(n++, a + 1);
			idx.set(n++, a + nw + 1);
			idx.set(n++, a + nw);
		}
	}
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_COLOR] = cols;
	arrays[Mesh::ARRAY_INDEX] = idx;
	return arrays;
}
