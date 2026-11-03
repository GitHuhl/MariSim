#pragma once
// Restricted water (pure C++, deterministic): what a ship feels from the seabed and the banks.
//  - mmg_estimate(): MMG hull coefficients from a hull's main dimensions (Clarke, Gedling &
//    Hine 1983 linear derivatives and added masses; KVLCC2's nonlinear terms), so any vessel
//    pack manoeuvres like its own shape, not like a 320 m tanker.
//  - shallow_factors(): hull derivatives grow in shallow water (Kijima et al. 1990 form
//    1 / (1 - T/h)^n - T/h, n = 0.4 Cb B / T, on sway and yaw alike): a ship turns wider and
//    answers slower.
//  - squat(): mean sinkage from the ICORELS formula (PIANC 2014),
//    S = 2.4 V / L^2 * Fnh^2 / sqrt(1 - Fnh^2), Fnh = U / sqrt(g h).
//  - bank_forces(): bank suction and bow cushion near a quay or channel edge, from the
//    obstacle field's distance to shore at three stations along the hull (Vantorre-type
//    magnitudes: Y ~ 0.02 x 1/2 rho U^2 L T at a clearance of half a beam, more in shallow
//    water); the stern is pulled in, the bow pushed off.
// Conventions as mmg.h: +x starboard... forces in the world frame here.

#include "../ocean/obstacles.h"
#include "math.h"
#include "mmg.h"

namespace marisim::physics {

MmgCoefficients mmg_estimate(double length, double beam, double draft, double block_coefficient);

struct ShallowFactors {
	double sway = 1.0; // Yv, Nv (and their nonlinear terms)
	double yaw = 1.0; // Yr, Nr
	double resistance = 1.0; // R0
};
ShallowFactors shallow_factors(double depth, double draft, double beam, double block_coefficient);

// Mean sinkage (m, >= 0) at speed U through water of depth h; 0 in deep water.
double squat(double displaced_volume, double length, double speed, double depth, double gravity = 9.81);

struct BankInput {
	Vec3 mid; // midship at the waterline, world
	Vec3 fwd, stbd; // horizontal unit axes
	double length = 60.0, beam = 12.0, draft = 3.5;
	double speed = 0.0; // m/s through the water, along fwd
	double depth = 1e4; // m under the ship
	double rho = 1025.0;
};
// Adds the bank force (world, horizontal) and its yaw moment about `mid` (+ bow to starboard).
void bank_forces(const ocean::ObstacleField &field, const BankInput &in, Vec3 &force, double &yaw_moment);

} // namespace marisim::physics
