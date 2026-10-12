#pragma once

#include "ocean/turbulence.h"
#include "ocean/wake_sim.h"
#include "wake_obstacles.h"

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/vector2.hpp>

// CPU reference of the ship-wave solver (ocean/wake_sim.h). The game runs the same algorithm
// on the GPU (assets/wake/wake_waves.gd); this class is for tests and tools.
//
// Pressure patches are Dictionaries {x0, z0, width, height, depth: PackedFloat32Array} in world
// cells, as returned by SimWorld.get_body_pressure_patch().
class WakeWaveSim : public godot::RefCounted {
	GDCLASS(WakeWaveSim, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	bool setup(int size, double cell, double dt, double depth);
	void recenter(double x, double z);
	// turbulence_patches: Dictionaries {x0, z0, width, height, data} (5 floats per cell), as in
	// SimWorld.get_body_wake_sources(); the turbulence channel steps after the waves, carried
	// by their new surface velocity (as on the GPU).
	void step(const godot::Array &patches, double source_scale, const godot::Array &turbulence_patches);
	// Turbulence state, 4 floats per cell (foam, bubbles, current x, current z), row-major.
	godot::PackedFloat32Array get_turbulence() const;
	void set_wave_advection(double weight); // see ocean::TurbulenceSettings; resets the turbulence state
	// Obstacles (null: open water) and the depths whose solutions are blended for the local
	// dispersion (see ocean::WakeSimSettings). set_depth_levels resets the waves.
	void set_obstacles(const godot::Ref<WakeObstacles> &obstacles);
	void set_depth_levels(const godot::PackedFloat64Array &depths);
	godot::PackedFloat32Array get_heights() const;
	int64_t get_origin_x() const;
	int64_t get_origin_z() const;
	double get_time() const;

	// Kelvin measurements on a height grid (see ocean/wake_sim.h): half_angle_deg,
	// transverse_wavelength, rows.
	static godot::Dictionary measure_kelvin(const godot::PackedFloat32Array &heights, int size, double cell, int64_t origin_x,
			int64_t origin_z, double x, double z, const godot::Vector2 &direction, double speed);
	// Wigley-like hull footprint (parabolic, sharp ends), length along z, as a pressure patch.
	static godot::Dictionary make_hull_patch(double x, double z, double length, double beam, double depth, double cell);

	static marisim::ocean::PressurePatch to_patch(const godot::Dictionary &d);
	static godot::Dictionary from_patch(const marisim::ocean::PressurePatch &p);
	static marisim::ocean::TurbulencePatch to_turbulence_patch(const godot::Dictionary &d);
	static godot::Dictionary from_turbulence_patch(const marisim::ocean::TurbulencePatch &p);

private:
	marisim::ocean::WakeSim sim;
	marisim::ocean::TurbulenceSim turbulence;
	godot::Ref<WakeObstacles> obstacles;
};
