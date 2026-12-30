#pragma once
// Mean push of the waves a hull throws back (second-order drift force).
//
// The push from the ship's own motion in the waves comes out of the pressure on her hull (hydro.h).
// That pressure is the undisturbed sea's, so waves reflected off the side are missing: this adds
// them, as the ITTC does for ships in short waves (recommended procedure 7.5-04-01-01, after
// Fujii and Takahashi, and Faltinsen). Long waves pass under a hull and give no push.
// Pure C++, deterministic.

#include "../ocean/wave_field.h"
#include "hydro.h"

#include <vector>

namespace marisim::physics {

// Share of a wave's energy that a fixed vertical wall reaching `draft` m down throws back:
// near 0 for waves long against the draft, near 1 for short ones. k: wave number (rad/m).
double wave_reflection(double k, double draft);

struct WaveDriftInput {
	double hs = 0.0; // m, significant wave height
	Vec3 direction; // unit, horizontal: the way the waves run
	const std::vector<ocean::WaveBand> *bands = nullptr; // the sea's energy by wave length (null or empty: one typical length)
	const std::vector<WaterlineSegment> *waterline = nullptr;
	Vec3 forward; // unit, horizontal: the ship's
	double length = 0.0, beam = 0.0, draft = 0.0; // m
	double rho_g = 0.0; // N/m^3
	Vec3 centre_of_mass;
};

// Force (world, N, horizontal) and its moment about the centre of mass (yaw only: the height it
// acts at is within the waves, close to the waterline).
void wave_drift_force(const WaveDriftInput &in, Vec3 &force, Vec3 &torque);

} // namespace marisim::physics
