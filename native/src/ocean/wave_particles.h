#pragma once
// Far-field ship waves as wave particles (plan step 8; after Yuksel, House & Keyser, "Wave
// Particles", SIGGRAPH 2007, adapted to dispersive deep-water packets). The eWave grid covers
// 256 m around the focus ship; beyond it, and for every ship without a grid, each hull emits
// particles that carry its Kelvin cusp waves: short wave packets that travel at the group
// speed, spread (amplitude ~ 1/sqrt(front width), subdividing when the front gets too wide),
// fade, and bounce off coastlines and structures with the material's reflection.
//
// A particle is a packet h = A cos(k s + phase) * exp(-s^2 / 2 sl^2) * exp(-n^2 / 2 sw^2) in
// its own frame (s along its direction from its centre, n across). Phases are fixed by the
// emission geometry so that consecutive packets of a train line up into continuous crests:
// phase(x, t) = k (x - origin) . d - omega (t - t0), stationary in the ship's frame.
// Deterministic; render-side (physics doesn't read it). Pure C++.

#include "obstacles.h"

#include <cstdint>
#include <vector>

namespace marisim::ocean {

struct WaveParticle {
	double ox = 0.0, oz = 0.0; // origin (world) at t0: where this packet's phase is referenced
	double t0 = 0.0; // birth (or last reflection / subdivision), physics clock
	double dx = 1.0, dz = 0.0; // unit direction of travel
	double spread = 0.1; // rad, the front widens by spread x distance travelled
	double amplitude = 0.0; // m, at birth width
	double width = 1.0; // m, front width at t0
	double wavelength = 10.0; // m
	double length = 10.0; // m, packet envelope sigma along the direction
	double phase0 = 0.0; // rad, phase at the origin at t0
	int generation = 0; // subdivisions so far
	double overlap = 1.0; // packets of a train overlap: the wave they make is amplitude x overlap
	int bounces = 0; // reflections so far
};

struct WaveParticleSettings {
	double gravity = 9.81;
	double max_width = 40.0; // m: wider fronts subdivide into three
	int max_generation = 6;
	double min_amplitude = 0.003; // m: fainter particles are dropped
	double max_age = 900.0; // s
	double damping = 0.002; // 1/s, slow fade (air, white-capping, viscosity at these scales)
	int max_particles = 30000;
	double reflect_depth = 0.5; // m: a particle reaching water this shallow has hit the shore
};

// Kelvin far-field emitter for one hull (see emit_kelvin).
struct KelvinSource {
	double x = 0.0, z = 0.0; // bow, world
	double heading_x = 0.0, heading_z = -1.0; // unit direction of travel
	double speed = 0.0; // m/s through the water
	double length = 50.0, beam = 10.0, draft = 3.0; // m
	double amplitude_scale = 1.0;
};

class WaveParticleField {
public:
	WaveParticleSettings settings;

	void add(const WaveParticle &p);
	// Emits this step's packets of the two cusp trains (port and starboard) of a hull moving
	// at `speed`: direction heading +- 35.26 deg, wavelength (2/3) 2 pi U^2 / g, crests in
	// phase along each train; amplitude from the hull (see .cpp). Call every `dt` (any fixed
	// interval, e.g. 0.5 s).
	void emit_kelvin(const KelvinSource &src, double time, double dt);
	// Advance bookkeeping to `time`: reflect particles that reached a shore, subdivide wide
	// fronts, drop faint/old ones. Positions are closed-form, so any interval works.
	void update(double time, const ObstacleField *obstacles = nullptr);

	const std::vector<WaveParticle> &particles() const { return list; }
	void clear() { list.clear(); }

	// Particle state at `time`.
	static double group_speed(const WaveParticle &p, double gravity);
	void centre(const WaveParticle &p, double time, double &x, double &z) const;
	double front_width(const WaveParticle &p, double time) const;
	double amplitude(const WaveParticle &p, double time) const;
	double phase_at_centre(const WaveParticle &p, double time) const;
	// Summed height at world (x, z) (CPU reference for tests; the renderer splats on the GPU).
	double height(double x, double z, double time) const;

	// Amplitude reflection coefficient of a shore material (same physics as the grid's sponge:
	// a round trip through its band at the group speed).
	static double reflection(const ObstacleMaterial &m, double group_speed);

private:
	std::vector<WaveParticle> list;
};

} // namespace marisim::ocean
