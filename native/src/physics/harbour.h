#pragma once
// Harbour work (plan step 9): mooring lines, tugs, and contact with quays, fenders and the
// seabed. All forces are computed in the physics step, so they are deterministic.
//
//  - MooringLine: an elastic rope from a hull point (fairlead) to a fixed point (bollard),
//    tension k (L - L0) + c dL/dt when taut, zero when slack; a winch changes L0 at a rate;
//    it parts above its breaking load.
//  - Tug: a force of commanded magnitude and direction (horizontal) at a hull point, limited
//    by its bollard pull and changing at a finite rate (a tug can't turn its thrust instantly
//    while pushing; when idle it takes up position for the ordered direction).
//  - Contact: hull vertices that enter a solid of the obstacle field (quay, rock) or go below
//    the seabed get a penalty force along the surface normal with damping and Coulomb friction;
//    quays carry fenders (softer, set by the obstacle material).
// Pure C++.

#include "../ocean/obstacles.h"
#include "math.h"

#include <vector>

namespace marisim::physics {

struct MooringLine {
	int body = -1;
	Vec3 fairlead_hull; // hull frame
	Vec3 bollard; // world
	double rest_length = 10.0; // m
	double stiffness = 2.0e5; // N/m (synthetic rope ~ EA / L for a short line)
	double damping = 4.0e4; // N s/m
	double breaking_load = 6.0e5; // N
	double winch_target = -1.0; // m, < 0: hold the current rest length
	double winch_rate = 0.3; // m/s
	bool parted = false;
	double tension = 0.0; // N, last step
	double length = 0.0; // m, last step
};

struct Tug {
	int body = -1;
	Vec3 point_hull; // where it pushes or its towline is made fast
	double max_force = 3.0e5; // N bollard pull (~30 t)
	double force_rate = 5.0e4; // N/s
	double turn_rate = 0.15; // rad/s its thrust direction can turn
	// Commanded thrust: magnitude 0..1 of max_force, horizontal world direction (radians,
	// atan2(z, x) of where the tug pushes the ship).
	double command = 0.0;
	double command_direction = 0.0;
	double force = 0.0; // N, current
	double direction = 0.0; // rad, current
};

struct ContactSettings {
	double stiffness = 2.0e6; // N/m per contact vertex (steel/concrete with some give)
	double fender_stiffness = 1.2e6; // N/m per contact vertex on quays (rubber fenders: ~0.2 m under a moored ship's lines)
	double damping_ratio = 0.3;
	double friction = 0.3;
	double seabed_stiffness = 1.0e6; // N/m (mud/sand)
	double seabed_friction = 0.5;
};

// Contact of hull vertices (world, with their velocities) with an obstacle field. Adds forces
// and torques about `com`. The damping of each contact is damping_ratio of critical for the
// body's mass shared over the vertices in contact (a ship on a few fenders shouldn't bounce).
// Returns the deepest penetration (m).
double contact_forces(const ocean::ObstacleField &field, const ContactSettings &s, const std::vector<Vec3> &vertices,
		const std::vector<Vec3> &velocities, const Vec3 &com, double body_mass, Vec3 &force, Vec3 &torque);

} // namespace marisim::physics
