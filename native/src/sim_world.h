#pragma once

#include "physics/world.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>

// The simulation: fixed-step physics that owns the clock, the CPU ocean, and hull bodies.
//
// World positions are absolute and double precision; GDScript passes them as separate floats
// or PackedFloat64Array (Vector3 is single precision). Render-space transforms are relative
// to the floating origin (set_origin) and interpolated between the last two steps.
//
//   var sim := SimWorld.new()
//   for p in water.parameters: sim.add_ocean_cascade(p, water.map_size)
//   func _process(delta):
//       sim.advance(delta)
//       water.set_wave_time(sim.get_time())      # renderer follows the physics clock
//       ship.transform = sim.get_body_transform(id)
class SimWorld : public godot::RefCounted {
	GDCLASS(SimWorld, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	// Clock.
	void set_fixed_dt(double dt);
	double get_fixed_dt() const;
	int advance(double elapsed);
	void step();
	double get_time() const;
	int64_t get_step_count() const;
	double get_interpolation_alpha() const;

	// Floating origin (world coordinates of render-space zero).
	void set_origin(double x, double y, double z);
	godot::PackedFloat64Array get_origin() const;

	// Ocean. Settings apply to cascades added afterwards. `params` is a WaveCascadeParameters;
	// its `time_offset` (if present) is added to the physics time for that cascade.
	void set_ocean_min_wavelength(double metres);
	void set_ocean_depth(double metres);
	int add_ocean_cascade(godot::Object *params, int map_size);
	double get_ocean_height(double x, double z) const;

	// Hulls.
	static godot::Dictionary make_ship_hull(double length, double beam, double depth);
	static godot::Dictionary make_box_hull(double length, double beam, double depth);
	// Physics hull for a glTF model (see physics/mesh_hull.h). triangles: 3 per triangle, model
	// frame. options: stations, levels, scale, bow ("auto", "+x", "-x", "+z", "-z"), deck_y,
	// keep_if_closed. Returns ok, error, vertices, indices, yaw, offset (vessel = rotate_y(yaw) *
	// model * scale + offset), bow, bow_guessed, lofted, length, beam, depth, model_height.
	static godot::Dictionary hull_from_mesh(const godot::PackedVector3Array &triangles, const godot::Dictionary &options);
	// Loading for a hull in the vessel frame: mass from draft, centre of gravity for GM target
	// (<= 0: 0.08 * beam), gyration radii. Returns draft, mass, displacement, centre_of_gravity,
	// gyration, km, gm, lcb, roll_period.
	static godot::Dictionary estimate_loading(const godot::PackedVector3Array &vertices, const godot::PackedInt32Array &indices, double draft, double gm_target);
	// Same quantities for a given centre of gravity.
	static godot::Dictionary evaluate_loading(const godot::PackedVector3Array &vertices, const godot::PackedInt32Array &indices, double draft, const godot::Vector3 &centre_of_gravity);
	// closure_error, volume, triangles, surface_area.
	static godot::Dictionary get_hull_info(const godot::PackedVector3Array &vertices, const godot::PackedInt32Array &indices);
	static double get_displaced_volume(const godot::PackedVector3Array &vertices, const godot::PackedInt32Array &indices, double draft);
	// position: world (x, y, z) of the hull frame origin; gyration: radii of gyration about the
	// hull x (pitch), y (yaw), z (roll) axes through the centre of mass.
	int add_hull_body(const godot::PackedVector3Array &vertices, const godot::PackedInt32Array &indices, double mass,
			const godot::Vector3 &centre_of_mass, const godot::Vector3 &gyration, const godot::PackedFloat64Array &position,
			double yaw);
	godot::Transform3D get_body_transform(int id) const; // render space, interpolated
	godot::Dictionary get_body_state(int id) const;
	godot::PackedVector3Array get_body_waterline(int id) const; // render space, segment pairs
	// Constant force (hull frame, N) applied at a hull-frame point every step; zero to remove.
	void set_body_external_force(int id, const godot::Vector3 &force, const godot::Vector3 &point);
	// Far wake ribbon as Mesh arrays (ARRAY_VERTEX in render space at y = 0, ARRAY_TEX_UV =
	// (age s, intensity 0..1), ARRAY_TEX_UV2 = (across -1..1, along-track m), ARRAY_INDEX), or an
	// empty Array if there is no ribbon yet.
	godot::Array get_body_wake_arrays(int id) const;
	// Wake tuning: start width (m), spread (m per sqrt(s)), max age (s).
	void set_body_wake(int id, double start_width, double spread, double max_age);
	// Ship-wave source: hull immersion depth on world cells of size `cell` (see WakeWaveSim).
	godot::Dictionary get_body_pressure_patch(int id, double cell) const;

private:
	marisim::physics::World world;
	marisim::ocean::WaveField::Settings ocean_settings;
	double ocean_depth = 20.0;
};
