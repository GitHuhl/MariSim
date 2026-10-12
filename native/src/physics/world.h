#pragma once
// Fixed-step simulation world. Physics owns the clock: time = step_count * dt exactly, the
// ocean is evaluated at that time (cascade i at time_offset[i] + time), and the renderer is
// handed the same wave time. Positions are absolute world coordinates in double precision
// (floating origin: `origin` is only used to produce render-space transforms).
//
// Deterministic: the same sequence of steps from the same initial state gives bit-identical
// results. Pure C++.

#include "../ocean/wake_sim.h"
#include "../ocean/wave_field.h"
#include "hull.h"
#include "hydro.h"
#include "wake.h"

#include <cstdint>
#include <vector>

namespace marisim::physics {

struct BodyState {
	Vec3 centre_of_mass; // world
	Quat orientation; // hull frame -> world
	Vec3 velocity;
	Vec3 angular_momentum; // world frame, about the centre of mass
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

	BodyState state;
	BodyState previous; // state one step earlier, for render interpolation
	HydroWorkspace workspace;
	HydroResult last;
	double hull_length = 1.0;
	double hull_area = 1.0;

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
	double ocean_height(double x, double z) const;
	const std::vector<double> &ocean_time_offsets() const { return time_offsets; }

	// mass in kg, centre of mass in the hull frame, radii of gyration (m) about the hull's
	// x (pitch), y (yaw) and z (roll) axes through the centre of mass. `position` is the world
	// position of the hull frame origin; yaw in radians about +Y.
	int add_hull_body(const HullMesh &hull, double mass, const Vec3 &centre_of_mass_hull, const Vec3 &gyration,
			const Vec3 &position, double yaw);
	int body_count() const { return int(bodies.size()); }
	HullBody &body(int i) { return bodies[i]; }
	const HullBody &body(int i) const { return bodies[i]; }

	// One fixed step.
	void step();
	// Real-time driver: accumulates `elapsed` and runs whole steps (at most max_steps; the
	// rest of a long stall is dropped). Returns the number of steps run.
	int advance(double elapsed, int max_steps = 32);
	// Fraction of a step the accumulator holds, for interpolating render transforms.
	double interpolation_alpha() const { return accumulator / dt; }

	// Floating origin: render-space position = world position - origin.
	Vec3 origin;

private:
	void integrate(HullBody &b, const Vec3 &force, const Vec3 &torque) const;

	double dt = 1.0 / 120.0;
	int64_t steps = 0;
	double accumulator = 0.0;
	ocean::WaveField waves;
	std::vector<double> time_offsets;
	std::vector<double> cascade_times;
	std::vector<HullBody> bodies;
};

// Ship-wave source for body `b` (plan step 5): the hull's immersion depth below the ambient
// ocean surface (a plane fitted to it over the hull, so passing waves aren't re-radiated),
// rasterised onto world cells of size `cell` (deepest point per cell, i.e. the hull bottom,
// 4x4 supersampled). Uses the vertex positions and depths from the body's last physics step.
ocean::PressurePatch hull_pressure_patch(const HullBody &b, double cell);

// Volume of the hull below a flat waterline at height `draft` above the hull frame origin,
// hull upright. mass = density * volume floats the hull at that draft.
double displaced_volume_at_draft(const HullMesh &hull, double draft, const HydroParams &params = HydroParams());

} // namespace marisim::physics
