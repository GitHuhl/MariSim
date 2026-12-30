#pragma once
// Exhaust smoke. It leaves a ship at her smoke outlets (funnels, exhaust pipes) in proportion to
// the power her engines are making, is blown along by the wind, rises while it is hot, and thins
// out as it spreads. Emitted in the physics step with its own seeded RNG, so it is deterministic;
// physics never reads it back.
//
// A puff's path is a formula from the moment it leaves, so puffs cost nothing per step and are
// drawn smoothly at any frame time and simulation speed:
//   - the jet from the pipe and the ship's own speed die away, leaving the wind's;
//   - it rises as a bent-over plume (Briggs 1975): 1.6 F^1/3 u^-1/3 t^2/3, with F the buoyancy
//     flux of the hot gas and u the wind relative to the outlet;
//   - it widens with that rise and with the wind's turbulence.
// Pure C++.

#include "math.h"

#include <cstdint>
#include <vector>

namespace marisim::physics {

struct SmokeOutlet {
	Vec3 position_hull;
	Vec3 direction_hull{ 0.0, 1.0, 0.0 }; // unit, the way the exhaust blows
};

struct SmokeSettings {
	double amount = 1.0; // smoke per unit of power, 1 = a well-run diesel; 0: none
	double width = 0.0; // m, each outlet's bore; 0: from the engines' full power
};

struct SmokePuff {
	Vec3 p0;
	Vec3 drift; // m/s, where the air takes it
	Vec3 jet; // m/s, its launch velocity relative to that
	double t0 = 0.0;
	double drag = 1.0; // 1/s, how fast the jet dies away
	double rise = 0.0; // m / s^2/3
	double radius0 = 0.0, spread = 0.0; // m, m/s
	Vec3 outlet_velocity; // m/s, at launch
	double interval = 0.0; // s until the outlet's next puff
	double area = 0.0; // m^2, light it blocks altogether while thin
};

class SmokeField {
public:
	static constexpr double INTERVAL = 0.1; // s between an outlet's puffs
	static constexpr double LIFE = 14.0; // s
	static constexpr int MAX_PUFFS = 512; // with many outlets, puffs come less often but thicker

	// One step ending at `time` for one body making `power` of its `full_power` (W), shared
	// equally between its outlets. `velocity` and `omega` are the hull's, `wind` the air's.
	// `accumulator` carries the time since its last puffs; `all_outlets` is every body's count.
	void emit(const SmokeSettings &settings, const std::vector<SmokeOutlet> &outlets, double power, double full_power,
			const Vec3 &hull_origin, const Mat3 &rotation, const Vec3 &centre_of_mass, const Vec3 &velocity, const Vec3 &omega,
			const Vec3 &wind, double time, double dt, int all_outlets, double &accumulator);
	void expire(double time);

	const std::vector<SmokePuff> &puffs() const { return list; }
	static Vec3 position(const SmokePuff &p, double time);
	static double radius(const SmokePuff &p, double time);
	// From this puff toward the next older one, as far as the next one will be behind it. Drawn out
	// along it, puffs join into one plume.
	static Vec3 stretch(const SmokePuff &p, double time);
	// Optical depth through the middle of the puff: it hides 1 - exp(-this) of what's behind.
	static double thickness(const SmokePuff &p, double time);

private:
	uint64_t rng = 0x5310c35310c3ull;
	std::vector<SmokePuff> list;
	double uniform();
};

} // namespace marisim::physics
