#pragma once
// Turbulence-channel sources for a hull (plan step 6, see ocean/turbulence.h), from the state
// of the body's last physics step:
//  - waterline: foam where the waterline segments (from buoyancy clipping) push into the
//    water (bow wave breaking, slamming), pull away from it (separated flow at the stern) or
//    shear along it (sides); rate ~ (speed / reference_speed)^2;
//  - footprint: water under the hull is dragged along at wake_fraction of the hull velocity;
//  - propeller: an actuator-disc jet aft of the thrust point, with foam ~ jet speed (capped).
// Until propulsion exists (MMG, step 9) the body's external force stands in for the propeller
// thrust, applied at its point. Pure C++, deterministic.

#include "../ocean/turbulence.h"
#include "../ocean/wake_sim.h"
#include "math.h"

namespace marisim::physics {

struct HullBody;

struct TurbulenceSourceSettings {
	double reference_speed = 5.0; // m/s
	double bow_foam = 2.0; // foam/s at reference normal speed into the water
	double stern_foam = 1.0; // ... away from the water (separation)
	double side_foam = 0.06; // ... tangential speed along the waterline
	double waterline_radius = 1.5; // m, width of the foam band around the waterline
	double wake_fraction = 0.25; // fraction of the hull velocity water under it is dragged at
	double footprint_relax = 1.5; // 1/s
	double prop_diameter = 0.0; // m; <= 0: 0.35 x hull depth
	double prop_foam = 0.8; // foam/s at reference jet speed (linear, capped at 2x)
	double prop_relax = 4.0; // 1/s
	double water_density = 1025.0;
};

// Jet speed (m/s, relative to the water ahead of the disc) of an actuator disc of diameter D
// giving thrust T at advance speed va: sqrt(va^2 + 8 T / (rho pi D^2)) - va.
double propeller_jet_speed(double thrust, double diameter, double va, double rho);

// footprint: the body's pressure patch on the same cells (hull_pressure_patch), or an empty
// patch to skip the footprint term.
ocean::TurbulencePatch hull_turbulence_patch(const HullBody &b, double cell, const ocean::PressurePatch &footprint);

} // namespace marisim::physics
