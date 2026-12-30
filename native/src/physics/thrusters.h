#pragma once
// Thrusters beyond the MMG main propeller and rudder (pure C++, deterministic):
//  - tunnel (bow/stern) thrusters: thrust across the hull at their position, + to starboard;
//    they lose effect with way on (the flow past the hull bends the jet: ~1/2 at 1 m/s,
//    ~1/5 at 2 m/s, cf. Brix, "Manoeuvring Technical Manual");
//  - azimuth drives (pods, Z-drives): thrust along a direction that turns at a finite rate
//    (angle 0 = ahead, + toward starboard), a little less with inflow. An outboard motor is one
//    that full helm turns less far;
// Each one's thrust follows its command at a finite rate (engine/pitch response). Forces act at
// the thruster's hull point, so they turn the ship as well as push it.

#include "math.h"

#include <vector>

namespace marisim::physics {

struct Thruster {
	enum Type { TUNNEL, AZIMUTH };
	Type type = TUNNEL;
	Vec3 position_hull; // hull frame
	double max_thrust = 1e5; // N
	double rate = 0.25; // command fraction per s the thrust can change by
	double command = 0.0; // -1..1 target
	double level = 0.0; // -1..1 current
	double angle = 0.0; // rad, azimuth: current direction (0 ahead, + to starboard)
	double angle_target = 0.0;
	double turn_rate = 10.0 * M_PI / 180.0; // rad/s azimuth slew
	double helm_angle = 45.0 * M_PI / 180.0; // rad, azimuth: how far full helm turns it
	bool outboard = false; // an outboard motor, for whoever names it on the screen
	double force = 0.0; // N, last step (after speed losses)
};

// Advances the thruster (rate limits) by dt and returns its force (world) at its world point.
// `forward`, `stbd`: horizontal hull axes; `u` surge speed (m/s); `rotation`, `origin`: hull pose.
Vec3 thruster_force(Thruster &t, double dt, const Vec3 &forward, const Vec3 &stbd, double u);

} // namespace marisim::physics
