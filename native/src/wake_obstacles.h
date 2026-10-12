#pragma once

#include "ocean/obstacles.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>

// Coastline, structures and bathymetry for the ship waves (ocean/obstacles.h). Build it once
// for an area, then hand it to WakeWaves (GPU) / WakeWaveSim (CPU reference):
//
//   var obs := WakeObstacles.new()
//   obs.setup(x0, z0, 1.0, 1024, 1024, 30.0)                 # 1 km at 1 m, 30 m deep
//   obs.add_polygon(PackedFloat64Array([x, z, x, z, ...]), WakeObstacles.QUAY, 2.0)
//   obs.finalize()
//   waves.set_obstacles(obs)
class WakeObstacles : public godot::RefCounted {
	GDCLASS(WakeObstacles, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	enum Material {
		OPEN = 0,
		QUAY = 1,
		RUBBLE = 2,
		BEACH = 3,
		ROCK = 4,
	};

	bool setup(double x0, double z0, double cell, int width, int height, double depth);
	void add_polygon(const godot::PackedFloat64Array &xz, int material, double height);
	void set_depth_polygon(const godot::PackedFloat64Array &xz, double depth); // dredged basin
	void set_cell(int i, int j, double depth, int material);
	void slope_shore(int material, double run, double depth_at_run);
	void finalize();
	// Absorption (1/s at the shoreline) and band (m) of a material; ids up to 15.
	void set_material(int id, double absorption, double band);
	godot::Dictionary sample(double x, double z) const; // depth, distance, material

	double get_origin_x() const { return field.origin_x(); }
	double get_origin_z() const { return field.origin_z(); }
	double get_cell() const { return field.cell_size(); }
	int get_width() const { return field.width(); }
	int get_height() const { return field.height(); }
	double get_open_depth() const { return open_depth; }
	// RGBA float texture data, row-major: depth, distance, material, 0.
	godot::PackedFloat32Array get_texture_data() const;
	// For the water shader: depth, distance, absorption of the nearest shore's material, 0.
	godot::PackedFloat32Array get_shore_data() const;
	// Terrain of the raster as Mesh arrays (ARRAY_VERTEX relative to the field origin, ARRAY_NORMAL,
	// ARRAY_COLOR, ARRAY_INDEX; front faces up): every `stride`-th cell, height -depth clamped to
	// [-max_depth, ...]; solids coloured by material (colors[material]), seabed by `seabed`
	// darkening with depth.
	godot::Array build_terrain(int stride, double max_depth, const godot::PackedColorArray &colors, const godot::Color &seabed) const;
	// Per material: absorption, band.
	godot::PackedFloat32Array get_material_data() const;

	const marisim::ocean::ObstacleField &get_field() const { return field; }

private:
	marisim::ocean::ObstacleField field;
	double open_depth = 30.0;
};

VARIANT_ENUM_CAST(WakeObstacles::Material);
