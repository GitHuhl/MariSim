#pragma once
// Ship-generated waves (Kelvin wake, bow/stern waves, radiated rings): a linear dispersive
// height field on a square grid that scrolls with the ship. Plan step 5.
//
// Method: eWave (Tessendorf, "eWave: Using an Exponential Solver on the iWave Problem").
// State is the surface height h and velocity potential phi. Each Fourier mode is advanced
// exactly over dt:
//     dh/dt = a phi,  dphi/dt = -g h - p/rho,   a = |k| tanh(|k| depth),  omega^2 = g a
// so dispersion is exact for every resolved wavelength and the scheme is stable for any dt.
// Sources (hull pressure p = rho g d, d = immersion depth) are applied to phi in real space,
// the grid edges are a sponge that absorbs outgoing waves, and a weak viscosity damps the
// shortest waves. This is the CPU reference: the GPU runs the same algorithm for rendering
// (assets/wake/wake_waves*.glsl). Pure C++, deterministic.

#include "fft.h"
#include "obstacles.h"

#include <cstdint>
#include <vector>

namespace marisim::ocean {

struct WakeSimSettings {
	int size = 512; // cells per side (power of two)
	double cell = 0.5; // m
	double dt = 1.0 / 60.0; // s
	double depth = 200.0; // m (finite-depth dispersion)
	double gravity = 9.81;
	double sponge_fraction = 0.1; // of the grid width, on every edge
	double sponge_rate = 3.0; // 1/s damping at the very edge
	double viscosity = 1e-3; // m^2/s, damps mode k as exp(-2 nu k^2 t)
	// Obstacles (step 7): with an ObstacleField, the local depth picks the dispersion by
	// blending solutions propagated at these depths (ascending, at most MAX_DEPTH_LEVELS; empty:
	// `depth` only). Cells shallower/deeper than the range use the nearest level.
	std::vector<double> depth_levels;
};

constexpr int MAX_DEPTH_LEVELS = 4;

// Per grid cell, derived from the obstacles each step: water (1) or solid (0), shore sponge
// rate (1/s), local depth (m), and the weight of depth level `level` vs level + 1.
struct WakeCellInfo {
	float water = 1.0f;
	float damping = 0.0f;
	float depth = 0.0f;
	float blend = 0.0f; // level + fraction toward the next level
};

// Immersion depth (m) on a block of world cells: cell (x0 + c, z0 + r) holds depth[r * width + c].
// World cell (i, j) covers x in [i * cell, (i + 1) * cell), z likewise.
struct PressurePatch {
	int64_t x0 = 0, z0 = 0;
	int width = 0, height = 0;
	std::vector<float> depth;
};

// Gaussian low-pass of a patch (sigma in m; the patch grows by 3 sigma). A hull is a submerged
// body, not a pressure at the surface: smoothing over about half the draft attenuates the
// short waves roughly as exp(-k T / 2)-like depth attenuation would, keeping the total
// displaced volume (the Kelvin pattern's long waves).
PressurePatch smooth_patch(const PressurePatch &p, double sigma, double cell);

class WakeSim {
public:
	bool init(const WakeSimSettings &settings);
	const WakeSimSettings &settings() const { return s; }

	// Scroll so the grid centre is within one cell of world (x, z). New cells start at rest.
	void recenter(double x, double z);
	// World cell index of grid cell (0, 0).
	int64_t origin_x() const { return ox; }
	int64_t origin_z() const { return oz; }

	// Obstacles for the following steps (null: open water of uniform `depth`). Not owned; must
	// be finalized and outlive its use.
	void set_obstacles(const ObstacleField *field);
	const std::vector<WakeCellInfo> &cell_info() const { return info; }

	// One step of dt. Each patch adds -g * depth * source_scale to dphi/dt (p = rho g d).
	void step(const std::vector<PressurePatch> &patches, double source_scale = 1.0);

	int size() const { return n; }
	// Grid-local cell (i along x, j along z); row-major j * size + i.
	const std::vector<double> &heights() const { return h; }
	const std::vector<double> &potentials() const { return phi; }
	std::vector<double> &mutable_heights() { return h; }
	std::vector<double> &mutable_potentials() { return phi; }
	// Bilinear height at world (x, z) using cell centres; 0 outside the grid.
	double height_at(double x, double z) const;
	double time() const { return t; }

private:
	WakeSimSettings s;
	int n = 0;
	int64_t ox = 0, oz = 0;
	double t = 0.0;
	std::vector<double> h, phi, sponge;
	std::vector<Complex> z;
	const ObstacleField *obstacles = nullptr;
	std::vector<WakeCellInfo> info;
	std::vector<double> levels;
	void update_cell_info();
	void propagate(const std::vector<Complex> &spectrum, double depth, std::vector<double> &h_out, std::vector<double> &phi_out) const;
	InverseFFT2D fft;
	void forward_fft(std::vector<Complex> &g) const;
};

// Measurements on a steady wake behind a source moving at `speed` (m/s) in direction
// (dir_x, dir_z), currently at world (x, z). Used by the unit tests and the GPU test.
struct KelvinMeasurement {
	double half_angle_deg = 0.0; // half-angle of the cusp lines (Kelvin: 19.47 deg)
	double transverse_wavelength = 0.0; // on the track (theory: 2 pi U^2 / g)
	int rows = 0; // downstream stations used for the angle
};
// heights: row-major size x size grid whose cell (0, 0) is world cell (origin_x, origin_z).
KelvinMeasurement measure_kelvin(const std::vector<double> &heights, int size, double cell, int64_t origin_x,
		int64_t origin_z, double x, double z, double dir_x, double dir_z, double speed, double gravity = 9.81);

} // namespace marisim::ocean
