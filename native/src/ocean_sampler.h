#pragma once

#include "ocean/wave_field.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

// CPU ocean for physics: the same waves the GPU renders (same seeds, same spectrum), limited
// to the long waves that move ships. Positions are absolute world coordinates as doubles
// (GDScript floats); never pass floating-origin-rebased coordinates.
//
//   var ocean := OceanSampler.new()
//   for params in water.parameters: ocean.add_cascade(params, water.map_size)
//   ocean.update(times)                 # one wave time per cascade, every physics step
//   var h := ocean.sample_height(x, z)
class OceanSampler : public godot::RefCounted {
	GDCLASS(OceanSampler, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	// Settings apply to cascades added afterwards.
	void set_min_wavelength(double v);
	double get_min_wavelength() const;
	void set_oversample(int v);
	int get_oversample() const;
	void set_depth(double v);
	double get_depth() const;

	// `params` is a WaveCascadeParameters (or any Object with the same properties).
	int add_cascade(godot::Object *params, int map_size);
	void clear();
	int get_cascade_count() const;
	godot::Dictionary get_cascade_info(int index) const;

	void update(const godot::PackedFloat64Array &times);

	godot::Vector3 sample_displacement(double x, double z) const;
	double sample_height(double x, double z, int iterations) const;
	// points: interleaved x0, z0, x1, z1, ...; returns one height per point.
	godot::PackedFloat64Array sample_heights(const godot::PackedFloat64Array &points, int iterations) const;

	// Full-resolution CPU reproduction of one cascade's GPU displacement texture at `time`:
	// map_size^2 texels in row-major order, 3 floats (x, height, z) each, unscaled. For tests.
	godot::PackedFloat32Array compute_reference_displacement(godot::Object *params, int map_size, double time) const;

private:
	bool read_params(godot::Object *params, int map_size, marisim::ocean::CascadeParams &out) const;

	marisim::ocean::WaveField field;
	double depth = 20.0; // WaveGenerator.DEPTH
};
