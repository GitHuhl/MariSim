#pragma once
// Near-field turbulent wake (plan step 6): white foam, entrained bubbles and the currents a
// hull and its propeller induce, as advected scalars on the same scrolling grid as the ship
// waves (wake_sim.h). Not waves: foam is carried by the induced current plus the ship waves'
// surface velocity (grad phi, optional), diffuses (eddy diffusivity) and decays. The far field is the
// ribbon (physics/wake.h); this channel gives the detail near the ship: bow-wave foam, the
// churned stern, propwash boils.
//
// Per step and cell (one pass on the GPU, assets/wake/shaders/wake_turbulence.glsl):
//   1. scroll by whole cells (pending shift from recenter),
//   2. semi-Lagrangian advection: sample the previous state at x - (u + grad phi) dt,
//   3. explicit diffusion of the previous state (5-point Laplacian),
//   4. sources (TurbulencePatch): add foam/bubbles, relax the current toward a target,
//   5. exponential decay of each channel.
// This is the CPU reference; render-side only (physics never reads it). Pure C++.

#include "wake_sim.h"

#include <cstdint>
#include <vector>

namespace marisim::ocean {

struct TurbulenceSettings {
	int size = 512; // cells per side; same grid as the ship waves
	double cell = 0.5; // m
	double dt = 1.0 / 60.0; // s
	double foam_life = 10.0; // s, e-folding time of white foam
	double bubble_life = 30.0; // s, entrained bubbles (turquoise)
	double current_life = 8.0; // s, induced currents
	double diffusivity = 0.05; // m^2/s eddy diffusion
	// Weight of the ship waves' surface velocity (grad phi). Off by default: the pressure-patch
	// source puts the whole draft at the surface, and its near field drives steady outward
	// surface currents that blow the foam path into a wide fan (docs/PLAN.md, step 6).
	double wave_advection = 0.0;
	double max_foam = 3.0; // saturation of foam and bubbles
	// Breaking (step 7): foam where ship waves exceed H ~ 0.8 x depth (|h| > 0.4 depth; the rate
	// ramps to breaking_foam (1/s) at twice that), and where a shore sponge absorbs them (the
	// sponge stands in for breaking on rubble and beaches): ramps with the dissipation
	// damping x h^2 up to absorbed_power (5 cm ship waves leave a trace, 0.3 m ones full surf).
	double breaking_foam = 3.0;
	double absorbed_power = 0.2; // m^2/s
};

// Sources on a block of world cells (same indexing as PressurePatch). Per cell, 5 floats:
// foam rate (1/s), bubble rate (1/s), current relaxation rate (1/s), target current x, z (m/s).
struct TurbulencePatch {
	static constexpr int STRIDE = 5;
	int64_t x0 = 0, z0 = 0;
	int width = 0, height = 0;
	std::vector<float> data;
};

class TurbulenceSim {
public:
	bool init(const TurbulenceSettings &settings);
	const TurbulenceSettings &settings() const { return s; }

	// Same rule as WakeSim::recenter; the shift is applied by the next step (as on the GPU).
	void recenter(double x, double z);
	int64_t origin_x() const { return ox; }
	int64_t origin_z() const { return oz; }

	// One step. phi, heights: the ship waves' potential and height on the same grid (current
	// origin), or null; cells: their obstacle info (solid cells hold nothing; shallow cells break).
	void step(const std::vector<TurbulencePatch> &patches, const std::vector<double> *phi = nullptr,
			const std::vector<double> *heights = nullptr, const std::vector<WakeCellInfo> *cells = nullptr);

	int size() const { return n; }
	// Row-major, 4 per cell: foam, bubbles, current x, current z.
	const std::vector<double> &state() const { return q; }
	std::vector<double> &mutable_state() { return q; }
	double foam_at(double x, double z) const; // nearest cell, 0 outside

private:
	TurbulenceSettings s;
	int n = 0;
	int64_t ox = 0, oz = 0;
	int64_t shift_x = 0, shift_z = 0;
	std::vector<double> q, next;
};

} // namespace marisim::ocean
