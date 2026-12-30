#pragma once
// CPU ocean surface for physics ("the ocean you feel").
//
// Each cascade keeps the GPU's spectrum bins up to a band limit (the long waves that move
// ships), evolves them in time exactly as spectrum_modulate.glsl does, and inverse-FFTs them
// onto a small periodic grid. Sampling uses Catmull-Rom interpolation of that grid.
//
// Coordinates are absolute world metres in double precision (floating origin: callers never
// pass rebased positions). Pure C++ (no Godot), deterministic.

#include "fft.h"
#include "obstacles.h"
#include "spectrum.h"

#include <vector>

namespace marisim::ocean {

struct Vec3d {
	double x = 0.0, y = 0.0, z = 0.0;
};

class CascadeField {
public:
	// band < 0: every GPU bin, grid == map_size (reference mode, reproduces the GPU texture).
	// band >= 0: bins with |index - map_size/2| <= band on both axes, on a grid x grid FFT.
	// Returns false (and leaves the field empty) on invalid parameters.
	bool init(const CascadeParams &params, int band, int grid);

	// Recompute the grid for this cascade's wave time (the `time` the GPU pipeline uses).
	void evaluate(double time);

	// Unscaled displacement (x, height, z) at grid node (col a -> world x, row b -> world z).
	Vec3d node(int a, int b) const;
	// Displacement of the surface point whose rest position is world (x, z), scaled by
	// displacement_scale; matches what water.gdshader adds to a vertex at (x, z).
	Vec3d sample(double x, double z) const;
	// Same as sample() but by direct summation over the kept bins at the last evaluated time:
	// exact, O(bins) per call. For tests and debugging.
	Vec3d sample_exact(double x, double z) const;
	// sample() plus its derivatives along world x and z (of the same interpolant).
	void sample_with_gradient(double x, double z, Vec3d &d, Vec3d &d_dx, Vec3d &d_dz) const;

	// Fraction of the cascade's height variance carried by the kept bins (computed on demand,
	// costs a pass over all map_size^2 bins).
	double variance_fraction() const;

	const CascadeParams &params() const { return p; }
	int band() const { return band_limit; }
	int grid_size() const { return m; }
	double min_wavelength() const;

private:
	// Grid coordinates (fractional col, row) of world (x, z), see sample().
	void grid_coords(double x, double z, double &fa, double &fb) const;

	struct Bin {
		int cell; // index into the grid (row = x' mod m, col = y' mod m)
		int freq_row, freq_col; // signed frequencies x', y'
		SpectrumTexel h0;
		double k_vec_x, k_vec_y; // GPU k_vec (shader axes)
		double k_unit_x, k_unit_y;
		double omega;
	};

	CascadeParams p;
	SpectrumInputs in{};
	int band_limit = -1;
	int m = 0;
	std::vector<Bin> bins;
	std::vector<int> nonzero_rows;
	InverseFFT2D fft;
	std::vector<Complex> layer0, layer1; // packed exactly like FFT_DATA layers 0 and 1
	std::vector<Complex> coeff0, coeff1; // per-bin layer coefficients at the last evaluate()
	std::vector<double> disp_x, disp_y, disp_z;
};

// Waves flatten toward the shore: the whole displacement is scaled by
// smoothstep(0, wave_depth, depth at the rest position), 0 on land, 1 off the raster. Part of
// the sea surface's definition: water.gdshader's shore_at()/vertex() must do exactly the same.
struct ShoreFade {
	const ObstacleField *field = nullptr; // not owned; null: open sea
	double wave_depth = 6.0; // m, = the shader's shore_wave_depth
	double factor(double x, double z, double &dx, double &dz) const; // and its gradient
};

class WaveField {
public:
	struct Settings {
		double min_wavelength = 4.0; // shortest wave kept for physics (m)
		int oversample = 2; // grid nodes per Nyquist sample of the shortest kept wave
	};

	void set_settings(const Settings &s) { settings = s; }
	const Settings &get_settings() const { return settings; }

	// Coastline and depths the waves flatten over; `field` must outlive its use here.
	void set_shore(const ObstacleField *field) { shore.field = field; }
	const ShoreFade &shore_fade() const { return shore; }

	// Returns the cascade index, or -1 on invalid parameters. Cascades with
	// displacement_scale == 0 are kept (so indices match the renderer) but contribute nothing
	// and cost nothing.
	int add_cascade(const CascadeParams &params);
	void clear() { cascades.clear(); }
	int cascade_count() const { return int(cascades.size()); }
	const CascadeField &cascade(int i) const { return cascades[i]; }

	// times[i] is cascade i's wave time. Returns false if the count doesn't match.
	bool evaluate(const std::vector<double> &times);

	// Lagrangian: displacement of the surface point with rest position (x, z).
	Vec3d displacement(double x, double z) const;
	void displacement_with_gradient(double x, double z, Vec3d &d, Vec3d &d_dx, Vec3d &d_dz) const;
	// Eulerian: surface height above world (x, z). FFT waves move points horizontally, so
	// first solve rest + D_xz(rest) = (x, z) for the rest position (safeguarded Newton).
	// `residual` (optional) receives |rest + D_xz(rest) - (x, z)| in metres.
	double height(double x, double z, int iterations = 5, double *residual = nullptr) const;
	// Same, warm-started: (offset_x, offset_z) is the horizontal displacement found last time
	// for a nearby query (e.g. the same hull vertex one physics step ago) and is updated.
	double height_warm(double x, double z, double &offset_x, double &offset_z, int iterations = 5, double *residual = nullptr) const;

private:
	Settings settings;
	ShoreFade shore;
	std::vector<CascadeField> cascades;
};

} // namespace marisim::ocean
