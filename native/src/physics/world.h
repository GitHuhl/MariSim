#pragma once
// Fixed-step simulation world. Physics owns the clock: time = step_count * dt exactly, the
// ocean is evaluated at that time (cascade i at time_offset[i] + time), and the renderer is
// handed the same wave time. Positions are absolute world coordinates in double precision
// (floating origin: `origin` is only used to produce render-space transforms).
//
// Deterministic: the same sequence of steps from the same initial state gives bit-identical
// results. Pure C++.

#include "../ocean/wake_sim.h"
#include "../ocean/wave_particles.h"
#include "../ocean/wave_field.h"
#include "hull.h"
#include "harbour.h"
#include "hydro.h"
#include "mmg.h"
#include "orders.h"
#include "pacer.h"
#include "thrusters.h"
#include "smoke.h"
#include "spray.h"
#include "wind.h"
#include "turbulence_source.h"
#include "wake.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

namespace marisim::physics {

struct BodyState {
	Vec3 centre_of_mass; // world
	Quat orientation; // hull frame -> world
	Vec3 velocity;
	Vec3 angular_momentum; // world frame, about the centre of mass
};

// One propeller on its own shaft, with its own engine.
struct Shaft {
	Vec3 position_hull; // hull frame
	double diameter = 0.0; // m; 0: the MMG coefficients'
	double rpm = 0.0, rpm_target = 0.0;
	double thrust = 0.0; // N, last step
};

// A rudder at a known place, turned with the others by the one helm.
struct Rudder {
	Vec3 position_hull; // hull frame
	double area = 1.0; // m^2; only their proportions count (MmgCoefficients::rudder_area is the total)
};

// Propeller and rudder driven by the MMG manoeuvring model (step 9).
struct Propulsion {
	bool enabled = false;
	MmgCoefficients coefficients;
	double draft = 1.0; // m, design draft for the MMG scaling
	double max_rpm = 120.0;
	double rpm_rate = 20.0; // rpm/s the engine can change by
	double max_rudder = 35.0 * M_PI / 180.0; // rad
	double rudder_rate = 2.32 * M_PI / 180.0; // rad/s (IMO steering gear: 35 to -30 deg in 28 s)
	double rpm = 0.0, rpm_target = 0.0;
	double rudder = 0.0, rudder_target = 0.0;
	// Placed propellers, any number, port to starboard. Each pushes at its own distance from the
	// centreline, so splitting them turns the ship; rpm is then their mean. Empty: one propeller on
	// the centreline, turning at rpm.
	std::vector<Shaft> shafts;
	// Placed rudders. Each stands in the wash of the propeller straight ahead of it, if there is one.
	// Empty: one behind each propeller.
	std::vector<Rudder> rudders;
	double added_surge = 0.0, added_sway = 0.0, added_yaw = 0.0; // kg, kg, kg m^2
	// Added mass in heave and added inertia in pitch and roll (typical merchant-ship values at
	// their natural periods: heave and pitch ~1x the ship's own, roll ~0.2x).
	double added_heave = 0.0, added_pitch = 0.0, added_roll = 0.0;
	MmgOutput last; // forces of the last step
	// Restricted water, last step (shallow.h): depth under the ship (m; 1e4 = open sea), mean
	// squat (m) and the bank force (N, + toward starboard).
	double depth = 1e4, squat = 0.0, bank_force = 0.0;
	double u = 0.0, v = 0.0, r = 0.0; // last step's motion: surge, sway (stbd), yaw rate (bow to stbd)
};

struct HullBody {
	HullMesh hull;
	double mass = 1.0;
	Vec3 centre_of_mass_hull; // in the hull frame
	Mat3 inertia_hull; // about the centre of mass, hull axes
	Mat3 inverse_inertia_hull;
	HydroParams hydro;

	// Constant force applied every step (hull frame) at a hull-frame point, e.g. a test
	// thruster or a tow line until propulsion and mooring exist.
	Vec3 external_force_hull;
	Vec3 external_point_hull;

	WakeTrail wake;
	Propulsion propulsion;
	std::vector<Thruster> thrusters; // tunnel thrusters, azimuth drives (thrusters.h)
	ShipOrders orders; // what whoever drives has ordered (orders.h)
	// Windage above the waterline: lateral and frontal projected areas (m^2) and the centre of
	// the lateral area (hull frame). Zero areas: estimated from the hull when MMG is enabled.
	double wind_lateral_area = 0.0, wind_frontal_area = 0.0;
	Vec3 wind_centre_hull;
	Vec3 wind_force; // N, world, last step
	Vec3 drift_force; // N, world, last step (waves thrown back, wave_drift.h)
	TurbulenceSourceSettings turbulence;
	// Ship-wave source low-pass: sigma = this x the hull's deepest immersion (see
	// ocean::smooth_patch); 0 = the raw pressure patch.
	double wave_source_smoothing = 0.3;
	// Ship-wave amplitude scale, applied to the grid source and the far-field particles alike.
	// A surface pressure patch of the full draft acts like a hovercraft, not a slender hull the
	// water flows around: 0.4 brings a 56 m coaster's waves to the few tenths of a metre seen
	// in practice (order of magnitude; tune against footage, docs/design/wakes.md).
	double wave_amplitude = 0.4;
	bool far_waves = true; // emit Kelvin wave particles (step 8)
	SpraySettings spray;
	double spray_accumulator = 0.0;
	std::vector<SmokeOutlet> smoke_outlets; // funnels and exhausts (smoke.h)
	SmokeSettings smoke;
	double smoke_accumulator = 0.0;

	BodyState state;
	BodyState previous; // state one step earlier, for render interpolation
	HydroWorkspace workspace;
	HydroResult last;
	double hull_length = 1.0;
	double hull_area = 1.0;
	double hull_depth = 1.0; // keel to deck (hull bounds)
	double hull_beam = 1.0;
	Vec3 bow_point_hull; // stem at the waterline region (hull bounds: centreline, -z end)

	Mat3 rotation() const { return state.orientation.to_mat3(); }
	Vec3 hull_origin() const { return state.centre_of_mass - rotation() * centre_of_mass_hull; }
	Vec3 angular_velocity() const;
};

class OceanSurface : public WaterSurface {
public:
	explicit OceanSurface(const ocean::WaveField &f) :
			field(f) {}
	double height(double x, double z, double cache[2]) const override {
		return field.height_warm(x, z, cache[0], cache[1], iterations);
	}
	ocean::WaterMotion below(double x, double z, double depth, double, const double *cache) const override {
		return field.below(x - cache[0], z - cache[1], depth); // the rest position height() found
	}
	const ocean::WaveField &field;
	int iterations = 5;
};

class World {
public:
	World();

	void set_fixed_dt(double dt);
	double fixed_dt() const { return dt; }
	int64_t step_count() const { return steps; }
	double time() const { return double(steps) * dt; }

	// Ocean. Without cascades the water is flat at y = 0.
	ocean::WaveField &ocean() { return waves; }
	const ocean::WaveField &ocean() const { return waves; }
	int add_ocean_cascade(const ocean::CascadeParams &params, double time_offset);
	// Remove every cascade (flat water) so a new sea state can be added at the current time.
	void clear_ocean_cascades();
	// Surface height of the sea as last evaluated (at the start of the last step).
	double ocean_height(double x, double z) const;
	const std::vector<double> &ocean_time_offsets() const { return time_offsets; }

	// mass in kg, centre of mass in the hull frame, radii of gyration (m) about the hull's
	// x (pitch), y (yaw) and z (roll) axes through the centre of mass. `position` is the world
	// position of the hull frame origin; yaw in radians about +Y.
	int add_hull_body(const HullMesh &hull, double mass, const Vec3 &centre_of_mass_hull, const Vec3 &gyration,
			const Vec3 &position, double yaw);
	int body_count() const { return int(bodies.size()); }
	// Switch body i to MMG manoeuvring (propeller + rudder) at design draft `draft`: adds the
	// added masses, hands surge/sway/yaw resistance to MMG (horizontal Kerner drag off).
	void enable_mmg(int i, double draft, double max_rpm = 0.0);
	// MMG hull coefficients estimated from the body's own dimensions (shallow.h mmg_estimate);
	// call before enable_mmg (overrides can be applied in between).
	void estimate_mmg(int i, double draft);

	HullBody &body(int i) { return bodies[i]; }
	const HullBody &body(int i) const { return bodies[i]; }

	// One fixed step.
	void step();
	// Real-time driver: accumulates `elapsed` and runs whole steps (at most max_steps, 0 = no
	// limit; the rest of a long stall is dropped). `before` and `after` run around every step
	// (orders to the ships; things that follow the physics). Returns the number of steps run.
	using StepCallback = std::function<void(double dt)>;
	int advance(double elapsed, int max_steps = 32, const StepCallback &before = {}, const StepCallback &after = {});
	// One frame of the game that took `real` seconds: advance() at the speed of `pace`, the game's
	// one speed control, which slows down when the steps (callbacks included) cost too much.
	int run_frame(double real, const StepCallback &before = {}, const StepCallback &after = {});
	Pacer pace;
	// The one moment everything is drawn at: poses are interpolated by interpolation_alpha()
	// between the last two steps, which is the state at render_time(). Waves, spray and wakes
	// must be drawn at render_time() too, never at time(). After advance() it lags time() by up
	// to a step; after a bare step(), and inside advance()'s callbacks, it is time() itself.
	double interpolation_alpha() const { return alpha; }
	double render_time() const { return std::max(0.0, time() - dt * (1.0 - alpha)); }
	// Hull-frame origin and orientation of body i at render_time() (world).
	void render_pose(int i, Vec3 &hull_origin, Quat &orientation) const;

	// Floating origin: render-space position = world position - origin.
	Vec3 origin;

	// Waterline spray of all bodies (cosmetic; deterministic, never read back by physics).
	SprayField &spray() { return spray_field; }
	const SprayField &spray() const { return spray_field; }

	// Exhaust smoke of all bodies (cosmetic, like the spray).
	const SmokeField &smoke() const { return smoke_field; }

	// Far-field ship waves (step 8): every body with far_waves emits Kelvin wave particles every
	// far_wave_interval s; they reflect off `obstacles` (not owned; null: open sea).
	ocean::WaveParticleField &far_waves() { return particles; }
	const ocean::WaveParticleField &far_waves() const { return particles; }
	double far_wave_interval = 0.5;
	// They also flatten the sea in the shallows (ocean::ShoreFade).
	const ocean::ObstacleField *obstacles = nullptr;
	// Weather the ships feel besides the waves: true wind (velocity the air moves with, world,
	// m/s, 10 m up) and the sea's significant wave height (m) and travel direction (unit,
	// horizontal) for the push of the waves they throw back (wave_drift.h).
	Vec3 wind; // the mean
	Gusts gusts; // how it varies about the mean; steady unless gusts.strength is set
	// The true wind at a place and time (e.g. render_time()), gusts included.
	Vec3 wind_at(const Vec3 &place, double time) {
		gusts.set_mean(wind);
		return gusts.at(place, time);
	}
	double wave_hs = 0.0;
	Vec3 wave_direction{ 1.0, 0.0, 0.0 };
	double air_density = 1.225;
	ocean::KelvinSource kelvin_source(const HullBody &b) const;

	// Harbour work (step 9). Lines and tugs act on their bodies every step; contact with
	// `obstacles` (quays, rocks, seabed) applies to every body when obstacles are set.
	std::vector<MooringLine> lines;
	std::vector<Tug> tugs;
	ContactSettings contact;
	bool contacts = true;
	double last_penetration = 0.0; // deepest contact of any body in the last step, m

private:
	void integrate(HullBody &b, const Vec3 &force, const Vec3 &torque) const;
	void weather_forces(HullBody &b, const BodyKinematics &k, Vec3 &force, Vec3 &torque);
	void harbour_forces(int index, const BodyKinematics &k, Vec3 &force, Vec3 &torque);

	double dt = 1.0 / 120.0;
	int64_t steps = 0;
	double accumulator = 0.0;
	double alpha = 1.0;
	ocean::WaveField waves;
	std::vector<double> time_offsets;
	std::vector<double> cascade_times;
	std::vector<HullBody> bodies;
	SprayField spray_field;
	SmokeField smoke_field;
	ocean::WaveParticleField particles;
};

// Power (W) all of body b's engines are making now, and the most they can make (at full revolutions
// with the ship held still): main propellers from their torque, thrusters and pods from their thrust.
double engine_power(const HullBody &b);
double full_engine_power(const HullBody &b);

// Hull-frame point of the propeller (centreline, 0.48 L aft of midship, near the keel).
Vec3 propeller_point_hull(const HullBody &b);
// Which propeller's wash each rudder stands in; empty for a single propeller and rudder.
std::vector<RudderFlow> rudder_flows(const HullBody &b);
// Full engine speed at which propellers of `diameters` (m) together drive the body as fast as the
// single propeller estimated for a ship her size would.
double matching_max_rpm(const HullBody &b, const std::vector<double> &diameters);
// Thrust (N) of all her outboard motors together that drives the body at the top speed of a boat that
// doesn't plane, 0.4 sqrt(g L).
double outboard_thrust(const HullBody &b);

// Ship-wave source for body `b` (plan step 5): the hull's immersion depth below the ambient
// ocean surface (a plane fitted to it over the hull, so passing waves aren't re-radiated),
// rasterised onto world cells of size `cell` (deepest point per cell, i.e. the hull bottom,
// 4x4 supersampled). Uses the vertex positions and depths from the body's last physics step.
ocean::PressurePatch hull_pressure_patch(const HullBody &b, double cell);

// Volume of the hull below a flat waterline at height `draft` above the hull frame origin,
// hull upright. mass = density * volume floats the hull at that draft.
double displaced_volume_at_draft(const HullMesh &hull, double draft, const HydroParams &params = HydroParams());

} // namespace marisim::physics
