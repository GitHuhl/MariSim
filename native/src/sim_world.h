#pragma once

#include "physics/world.h"

#include "wake_obstacles.h"

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>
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
//       water.set_wave_time(sim.get_render_time()) # everything is drawn at this one time
//       ship.transform = sim.get_body_transform(id)
class SimWorld : public godot::RefCounted {
	GDCLASS(SimWorld, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	// Clock.
	void set_fixed_dt(double dt);
	double get_fixed_dt() const;
	// Runs whole steps for `elapsed` seconds. Optional callables take dt and run before / after
	// every step; max_steps 0 = no limit.
	int advance(double elapsed, const godot::Callable &before_step, const godot::Callable &after_step, int max_steps);
	// One frame of the game that took `real` seconds, at `speed` (0: paused, 1: real time). Faster
	// than real time it runs slower than asked when the computer can't keep up smoothly
	// (physics/pacer.h); get_speed_reached() is what it manages. speed_limited false: never slower.
	int run_frame(double real, const godot::Callable &before_step, const godot::Callable &after_step);
	void set_speed(double speed);
	double get_speed() const;
	void set_speed_limited(bool limited);
	bool is_speed_limited() const;
	double get_speed_reached() const;
	void step();
	double get_time() const; // the last step's; draw at get_render_time()
	double get_render_time() const; // the moment get_body_transform() shows; waves, wakes and sky too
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
	// Weather change: clear, then add the new cascades (same as at start-up).
	void clear_ocean_cascades();
	double get_ocean_height(double x, double z) const;

	// Hulls.
	static godot::Dictionary make_ship_hull(double length, double beam, double depth);
	static godot::Dictionary make_box_hull(double length, double beam, double depth);
	// Physics hull for a glTF model (see physics/mesh_hull.h). triangles: 3 per triangle, model
	// frame. options: stations, levels, scale, bow ("auto", "+x", "-x", "+z", "-z"), deck_y,
	// keep_if_closed. Returns ok, error, vertices, indices, yaw, offset (vessel = rotate_y(yaw) *
	// model * scale + offset), bow, bow_guessed, lofted, length, beam, depth, model_height.
	// A modelled propeller: { diameter (m), turn (+1 clockwise seen from astern when going ahead,
	// -1 the other way, 0 can't tell), off_centre (/ radius) }. `origin` and `forward`: its shaft.
	static godot::Dictionary measure_propeller(const godot::PackedVector3Array &triangles, const godot::Vector3 &origin, const godot::Vector3 &forward);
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
	// Both ship-wave and turbulence sources on cells of size `cell`: {pressure: patch (low-passed,
	// see wave_source_smoothing),
	// turbulence: {x0, z0, width, height, data: PackedFloat32Array, 5 per cell}} (see
	// physics/turbulence_source.h). Empty patches when out of the water.
	godot::Dictionary get_body_wake_sources(int id, double cell) const;
	// Effects tuning (any subset): prop_diameter, wake_fraction, bow_foam, stern_foam, side_foam,
	// prop_foam, wave_source_smoothing, wave_amplitude, far_waves (bool), spray (bool), spray_threshold,
	// spray_rate, spray_plunge.
	void set_body_effects(int id, const godot::Dictionary &settings);
	// Waterline spray as MultiMesh instance data (Transform3D + Color, 16 floats each) at the
	// interpolated render time, render space; at most `capacity` instances, unused ones zero
	// (scale 0). Color: (age / life, size, opacity, 1).
	godot::PackedFloat32Array get_spray_buffer(int capacity) const;
	// Where exhaust smoke leaves the ship (physics/smoke.h): one position and one direction it blows
	// (vessel frame) per outlet. amount: 1 = normal, 0 = none; width: bore in m, 0 = from the engines.
	void set_body_smoke(int id, const godot::PackedVector3Array &positions, const godot::PackedVector3Array &directions, double amount, double width);
	// Smoke as MultiMesh instance data, like get_spray_buffer(). X axis: the puff's
	// radius long. Y axis: how far, and which way, it is drawn out.
	// Color: (optical depth through its middle, 0, 0, 1).
	godot::PackedFloat32Array get_smoke_buffer(int capacity) const;
	int get_smoke_count() const;
	// Propulsion (step 9): MMG manoeuvring with a propeller and rudder. settings (all optional):
	// draft (m, default: current immersion), max_rpm, rpm_rate (rpm/s), max_rudder_deg,
	// rudder_rate_deg (deg/s), prop_diameter (m), rudder_area (m^2), coefficients (Dictionary of
	// MMG coefficient overrides by name, see physics/mmg.h).
	void enable_body_propulsion(int id, const godot::Dictionary &settings);
	// Orders (physics/orders.h): one set per ship, written by whoever drives her and read by the
	// HUD. They take effect at the next step; engines, steering gear and thrusters follow at
	// their own rates. All orders are -1..1.
	// Every engine and pod (+ ahead) and the helm (+ to starboard).
	void set_body_controls(int id, double throttle, double helm);
	void set_body_helm(int id, double helm);
	double get_body_helm(int id) const;
	// The ship's propulsion units, in a fixed order: [{ type ("engine", "pod" or "tunnel"),
	// side (-1 port, 0 centre, 1 starboard), at_bow, order (-1..1), actual (-1..1: what it's
	// doing now), rpm (engines), turned (pods: -1..1 of full helm, + turns her to starboard) }].
	// The index is the `unit` below.
	godot::Array get_body_units(int id) const;
	// One unit: engines and pods + ahead, a tunnel thruster + pushes its end to starboard.
	void set_body_unit(int id, int unit, double order);
	// Key steps from the orders in force. side: -1 port, 1 starboard, 0 every engine and pod.
	void nudge_body_engines(int id, double step, int side);
	void nudge_body_helm(int id, double step);
	// Tunnel thrusters: + swings the bow to starboard (a stern thruster pushes the other way).
	void nudge_body_thrusters(int id, double step);
	void stop_body_thrusters(int id);
	void stop_body(int id); // everything stopped, helm midships
	// Weather the ships feel: true wind (m/s, compass bearing it blows FROM) and the sea's
	// significant wave height (m) and the bearing the waves travel TOWARD (mean wave drift).
	void set_wind(double speed, double from_deg);
	godot::Vector3 get_wind() const; // the mean, m/s, world: the velocity the air moves with
	// Gusts and shifts about that mean: 1 as measured at sea, 0 (the default) a steady wind.
	void set_gusts(double strength);
	// The wind at body `id` at get_render_time(), gusts included.
	godot::Vector3 get_wind_at_body(int id);
	void set_wave_drift(double significant_height, double toward_deg);
	// Windage above the waterline: lateral and frontal projected areas (m^2), centre of the
	// lateral area (vessel frame). Without it, an estimate from the hull.
	void set_body_windage(int id, double lateral_area, double frontal_area, const godot::Vector3 &centre);
	// Thrusters (physics/thrusters.h). settings: type ("tunnel" or "azimuth"), position
	// (Vector3, vessel frame), max_thrust (N), rate (fraction/s), turn_rate_deg. Returns its index.
	int add_body_thruster(int id, const godot::Dictionary &settings);
	// Harbour work (step 9). Mooring lines from a hull-frame fairlead to a world bollard
	// (x, y, z doubles); returns the line index. settings: stiffness, damping, breaking_load,
	// winch_rate. rest_length < 0: the current distance (made fast as it lies).
	int add_mooring_line(int id, const godot::Vector3 &fairlead, const godot::PackedFloat64Array &bollard, double rest_length,
			const godot::Dictionary &settings);
	void set_mooring_winch(int line, double target_length); // < 0: hold
	void release_mooring_line(int line); // let go (it stays in the list, slack)
	godot::Array get_mooring_lines() const; // per line: body, fairlead (render), bollard (render), tension, length, rest_length, parted, released
	// Tugs: a thrust point on the hull; command 0..1 of max_force toward world direction
	// (radians, atan2(z, x)).
	int add_tug(int id, const godot::Vector3 &point, double max_force);
	void set_tug(int tug, double command, double direction);
	godot::Array get_tugs() const; // per tug: body, point (render), force, direction
	// Contact (quays, fenders, seabed) with the obstacles; deepest penetration of the last step.
	double get_contact_depth() const;
	// Clearance of body `id` from solids (quays, rocks): the smallest signed distance from its
	// hull vertices below a solid's top to the shoreline, m (negative: pressing into fenders).
	double get_body_clearance(int id) const;
	// Coastline/structures for far-field wave reflections (null: open sea).
	void set_obstacles(const godot::Ref<WakeObstacles> &obstacles);
	// Far-field Kelvin wave particles (step 8) as MultiMesh data (Transform3D + custom data,
	// 16 floats each; PlaneMesh 1 x 1 instances): basis x = across x 8 sigma_w, z = along x
	// 8 sigma_l, origin = packet centre (render space, interpolated time); custom = (amplitude,
	// wavenumber, phase at centre, 0). Unused instances zero.
	godot::PackedFloat32Array get_far_wave_buffer(int capacity) const;
	int get_far_wave_count() const;
	double get_far_wave_height(double x, double z) const; // CPU sum at the interpolated time
	godot::Dictionary get_far_wave_stats() const; // count, reflected, max_generation
	int get_spray_count() const;

private:
	marisim::physics::World world;
	marisim::ocean::WaveField::Settings ocean_settings;
	double ocean_depth = 20.0;
	godot::Ref<WakeObstacles> obstacles;
};
