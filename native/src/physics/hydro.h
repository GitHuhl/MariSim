#pragma once
// Hydrodynamic forces on a triangle hull (seakeeping model, after Kerner, "Water interaction
// model for boats in video games", Game Developer 2015 / Gamasutra parts 1-2):
//
//  - Hydrostatics: each triangle is clipped at the waterline; on the submerged part the depth
//    below the surface is linear, so the pressure force and its moment are integrated exactly
//    (closed-form integrals over a triangle), giving exact buoyancy and centre of pressure.
//  - Pressure drag / suction on faces moving into / away from the water.
//  - Viscous skin friction with the ITTC-57 friction line.
//  - Slamming: a stopping force on faces whose swept submerged volume grows abruptly.
//
// In waves, pressure follows the waves' own, which fades with depth, and vertical speeds are
// measured against the rising and falling water. Horizontally the water is taken as at rest: the
// manoeuvring model owns those forces. Pure C++, deterministic.

#include "../ocean/wave_field.h"
#include "hull.h"

#include <vector>

namespace marisim::physics {

class WaterSurface {
public:
	virtual ~WaterSurface() = default;
	// Height of the free surface above world (x, z). `cache` is a per-query-point slot the
	// implementation may use to warm-start (e.g. one per hull vertex); it starts at {0, 0}.
	virtual double height(double x, double z, double cache[2]) const = 0;
	// The waves `depth` m (>= 0) below the surface there. `height` and `cache` are what height()
	// just gave for the same point. Head at depth 0 is `height`. Still water by default.
	virtual ocean::WaterMotion below(double, double, double, double height, const double *) const { return { height, 0.0 }; }
};

class FlatWater : public WaterSurface {
public:
	explicit FlatWater(double level = 0.0) :
			level(level) {}
	double height(double, double, double *) const override { return level; }
	double level;
};

struct HydroParams {
	double water_density = 1025.0; // kg/m^3 (sea water)
	double gravity = 9.81; // m/s^2
	double kinematic_viscosity = 1.19e-6; // m^2/s (sea water, 15 C)

	// Pressure drag on faces moving into the water, suction on faces moving away (N/m^2).
	// F = (c1 * s + c2 * s^2) * A * |cos|^falloff, s = speed / reference_speed. These stand in
	// for wave-radiation damping, which the model otherwise lacks.
	double pressure_drag_linear = 1800.0;
	double pressure_drag_quadratic = 1000.0;
	double pressure_drag_falloff = 0.5;
	double suction_drag_linear = 1800.0;
	double suction_drag_quadratic = 1000.0;
	double suction_drag_falloff = 0.5;
	double reference_speed = 1.0; // m/s

	bool viscous_drag = true;
	// With a manoeuvring model (MMG, step 9) owning surge/sway/yaw resistance, drag must not
	// count the planar motion again: each face's velocity then excludes the hull's horizontal
	// translation and yaw rotation, keeping the damping of heave, roll and pitch.
	bool planar_motion_drag = true;

	bool slamming = true;
	double slam_reference_accel = 30.0; // m/s^2; swept-volume acceleration giving full stop force
	double slam_power = 2.0;
};

// Segment of the waterline on the hull (for spray and foam): endpoints in world space.
struct WaterlineSegment {
	Vec3 a, b;
	Vec3 normal; // outward hull normal of the triangle
	double immersion_rate = 0.0; // m/s the water climbs this triangle (hull plunging or waves rising)
};

struct HydroResult {
	Vec3 force; // world frame, total (hydrostatic + drag + slamming)
	Vec3 torque; // about the centre of mass, world frame
	Vec3 hydrostatic_force;
	Vec3 hydrostatic_torque;
	double wetted_area = 0.0;
	std::vector<WaterlineSegment> waterline;
};

// Per-body state the force model carries between steps.
struct HydroWorkspace {
	std::vector<Vec3> world_vertices;
	std::vector<double> depth; // water surface height minus vertex height (> 0: submerged)
	std::vector<double> pressure; // hydrostatic and wave pressure, as metres of water (0 where dry)
	std::vector<double> rise; // m/s, vertical speed of the water at the vertex (0 where dry)
	std::vector<double> previous_depth; // last step's, for immersion rates
	std::vector<double> surface_cache; // 2 per vertex, for WaterSurface warm starts
	std::vector<double> swept_rate; // per triangle: submerged area * normal speed, last step
	bool has_previous = false;
};

struct BodyKinematics {
	Vec3 centre_of_mass; // world
	Mat3 rotation; // hull frame -> world
	Vec3 hull_origin; // world position of the hull frame origin
	Vec3 velocity; // of the centre of mass
	Vec3 angular_velocity; // world frame
	double mass = 0.0;
	double hull_length = 1.0; // for the Reynolds number
	double hull_area = 1.0; // total surface area, for slamming
};

void compute_hydro_forces(const HullMesh &hull, const BodyKinematics &body, const WaterSurface &water,
		const HydroParams &params, double dt, HydroWorkspace &ws, HydroResult &out);

} // namespace marisim::physics
