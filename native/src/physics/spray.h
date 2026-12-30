#pragma once
// Waterline spray (plan step 6): droplet sheets thrown up where the hull's waterline pushes
// into the water faster than `threshold_speed` (bow at speed, a plunging bow or flat bottom
// slamming, a rolling flank). Emitted in the physics step from the waterline segments of the
// buoyancy clipping, with a seeded RNG, so it is deterministic; physics never reads it back.
//
// Particles fly ballistically with linear air drag k toward the speed of the air, w (horizontal);
// position is closed-form,
//   p(t) = p0 + w t + (v0 - w) (1 - e^-kt) / k + g (t / k - (1 - e^-kt) / k^2),
// so they cost nothing per step and render smoothly at any frame time. Each one lives until it
// falls back to its emission height (solved once at emission), and thins out as it rises.
// Pure C++.

#include "hydro.h"
#include "math.h"

#include <cstdint>
#include <vector>

namespace marisim::physics {

struct SpraySettings {
	bool enabled = true;
	// Driving speed at a waterline segment: hull normal speed into the water plus `plunge` x the
	// rate the water climbs the hull (a plunging bow, a slamming bottom, a wave rising up it).
	double threshold_speed = 1.2; // m/s, driving speed before anything flies
	double plunge = 1.0;
	double reference_speed = 4.0; // m/s
	double rate = 120.0; // particles per metre of waterline per s at reference excess speed (driving - threshold)
	// Launch speed / driving speed (vertical; outward 0.6 of it). Water-entry jets run up faster
	// than the impact (Wagner: by ~pi / (2 tan deadrise)), so > 1.
	double launch = 2.0;
	double scatter = 0.35; // random fraction added to the launch velocity
	double carry = 0.6; // fraction of the hull's horizontal velocity the droplets keep
	double drag = 0.8; // 1/s, linear air drag
	double min_size = 0.4, max_size = 1.6; // m (a particle stands for a clump of droplets)
	double max_life = 4.0; // s
	double fade_height = 1.2; // m above the launch point where 1/e of the opacity is left; <= 0: no fading
};

struct SprayParticle {
	Vec3 p0, v0;
	double t0 = 0.0, life = 0.0, size = 0.0;
	double drag = 0.0; // 1/s
	Vec3 wind; // m/s, horizontal: the air it flies through
	double apex_time = 0.0; // s after launch
	double fade_height = 0.0; // m
};

class SprayField {
public:
	explicit SprayField(uint64_t seed = 0x5eed5eed12345678ull) :
			rng(seed) {}

	int max_particles = 4096;
	double gravity = 9.81;
	// True wind 10 m up (velocity the air moves with, world, m/s; only x and z count). Applies to
	// particles emitted from now on.
	Vec3 wind;

	// Emit for one body over one step ending at `time`, from its waterline segments (world);
	// velocities from the body's rigid motion. `accumulator` carries fractional particles.
	void emit(const SpraySettings &settings, const std::vector<WaterlineSegment> &segments, const Vec3 &centre_of_mass, const Vec3 &velocity,
			const Vec3 &angular_velocity, double time, double dt, double &accumulator);
	// Drop particles that have landed by `time`.
	void expire(double time);

	const std::vector<SprayParticle> &particles() const { return list; }
	Vec3 position(const SprayParticle &p, double time) const;
	// 1 at the water, less the higher the particle has been: a sheet of water breaks up into mist
	// on its way up and doesn't close again on its way down.
	double opacity(const SprayParticle &p, double time) const;
	void clear() { list.clear(); }

	// Deterministic generator (SplitMix64); uniform in [0, 1).
	double uniform();

	// Wind speed at `height` m above the sea / wind speed at 10 m: the logarithmic profile over
	// open water.
	static double wind_profile(double height);

private:
	uint64_t rng;
	std::vector<SprayParticle> list;
	double flight_time(double vy0, double k, double max_life) const;
};

} // namespace marisim::physics
