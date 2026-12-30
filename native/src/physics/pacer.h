#pragma once
// How fast simulated time runs against real time: the game's one speed control. It scales the
// clock that ships, sea and sky all share, so they speed up, slow down and pause together.
// When the computer can't keep up it lowers the speed, for everything at once; steps are never
// skipped or lengthened, so the physics is the same at every speed.
//
// Smooth motion comes first: the speed changes gradually, and is held at what the measured cost
// of a step allows instead of doing as many steps as fit in each frame, which would make things
// jerk whenever the load varies. Pure C++.

#include <algorithm>
#include <cmath>

namespace marisim::physics {

class Pacer {
public:
	// Longest frame (s) that is caught up on. After a longer one simulated time is dropped.
	static constexpr double MAX_FRAME = 0.1;
	// Fast-forward may fill this share of real time with physics; the rest is for drawing. As a
	// share below 1 it can't spiral: a frame made longer by its steps earns less than it cost.
	static constexpr double LOAD = 0.5;
	static constexpr double COST_SMOOTHING = 1.0; // s
	static constexpr double RAMP = 0.3; // s

	// Off: exactly the speed asked for, however long that takes (tests).
	bool limited = true;

	void set_speed(double s) { wanted = std::max(0.0, s); }
	double speed() const { return wanted; }
	// Simulated seconds per real second lately (MAX_FRAME counted in).
	double reached() const { return achieved; }

	// Simulated time to run for a frame that took `real` seconds.
	double frame(double real, double fixed_dt) {
		real = std::max(0.0, real);
		if (!limited || wanted == 0.0) {
			now = wanted;
		} else {
			double target = wanted;
			if (wanted > 1.0 && step_cost > 0.0) {
				target = std::clamp(LOAD * fixed_dt / step_cost, 1.0, wanted);
			}
			if (now == 0.0) {
				now = achieved = std::min(1.0, target); // out of a pause
			}
			now += (target - now) * (1.0 - std::exp(-real / RAMP));
			if (std::abs(target - now) < 0.005 * target) {
				now = target;
			}
		}
		const double run = std::min(real, MAX_FRAME) * now;
		if (real > 0.0) {
			achieved = wanted == 0.0 ? 0.0 : achieved + (run / real - achieved) * (1.0 - std::exp(-real / RAMP));
		}
		return run;
	}

	// What those steps took (s, real).
	void ran(int steps, double seconds) {
		if (steps <= 0) {
			return;
		}
		const double cost = seconds / steps;
		// Weighted by the time spent, so single slow steps don't count for much.
		step_cost = step_cost == 0.0 ? cost : step_cost + (cost - step_cost) * (1.0 - std::exp(-seconds / (LOAD * COST_SMOOTHING)));
	}

private:
	double wanted = 1.0, now = 1.0, achieved = 1.0;
	double step_cost = 0.0; // s
};

} // namespace marisim::physics
