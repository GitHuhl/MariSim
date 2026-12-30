#pragma once
// Coastline, structures and bathymetry for the ship-wave grid (plan step 7). A world-aligned
// raster: per cell the water depth (m; <= 0 is land or a structure above the water), the
// signed distance to the shoreline (m; > 0 in water) and a material. Water cells take the
// material of the nearest solid, so the shoreline's material decides how waves arriving there
// behave:
//   - reflective (quay wall, rock face): solid cells pin h = phi = 0, waves bounce;
//   - absorbing (rubble, beach): additionally a sponge band seaward of the shore.
// Depth sets the local dispersion (WakeSim blends solutions for a few depths).
// Pure C++, deterministic.

#include <cstdint>
#include <vector>

namespace marisim::ocean {

struct ObstacleMaterial {
	double absorption = 0.0; // 1/s, sponge rate at the shoreline
	double band = 8.0; // m, the sponge fades out this far seaward
};

// What the wave grid needs at one point.
struct ObstacleSample {
	float depth = 1e4f; // m of water (<= 0: solid)
	float distance = 1e4f; // m to the shoreline, > 0 in water
	int material = 0;
	float cell_depth = 1e4f; // depth of the nearest cell (not interpolated): a solid's top is -cell_depth
};

class ObstacleField {
public:
	// width x height cells of size `cell`, cell (0, 0) covering world [x0, x0 + cell) x [z0, ...).
	bool init(double x0, double z0, double cell, int width, int height, double depth);

	// Built-in materials: 0 open water/default (reflective, no absorption), 1 quay (reflective),
	// 2 rubble (absorbs most), 3 beach (absorbs all), 4 rock (partly). Editable.
	std::vector<ObstacleMaterial> materials;

	// Fill a polygon (world x, z pairs) with land/structure of `material`, top `height` m above
	// the water (depth = -height).
	void add_polygon(const std::vector<double> &xz, int material, double height);
	// Water cells inside a polygon get this depth (a dredged basin or channel); solids stay.
	void set_depth_polygon(const std::vector<double> &xz, double depth);
	void set_cell(int i, int j, float depth, int material);
	float cell_depth(int i, int j) const { return depth[size_t(j) * w + i]; }

	// Signed distances and nearest-shore materials (exact Euclidean distance transform).
	// Call after editing.
	void finalize();

	// Sloping seabed: water cells within `run` m of a shore of `material` get depth at most
	// depth_at_run * distance / run (>= 0.2 m), e.g. a beach. Needs finalize() first; finalizes again.
	void slope_shore(int material, double run, double depth_at_run);

	// Bilinear depth and distance, nearest-cell material; outside the raster: open deep water.
	ObstacleSample sample(double x, double z) const;

	// sample().depth in double with its gradient (m per m); `inside` is false off the raster.
	double depth_with_gradient(double x, double z, double &dx, double &dz, bool &inside) const;

	double origin_x() const { return ox; }
	double origin_z() const { return oz; }
	double cell_size() const { return c; }
	int width() const { return w; }
	int height() const { return h; }
	bool finalized() const { return done; }
	const std::vector<float> &depths() const { return depth; }
	const std::vector<float> &distances() const { return dist; }
	const std::vector<uint8_t> &material_ids() const { return mat; }

private:
	double ox = 0.0, oz = 0.0, c = 1.0;
	int w = 0, h = 0;
	double open_depth = 1e4;
	bool done = false;
	std::vector<float> depth, dist;
	std::vector<uint8_t> mat;
};

} // namespace marisim::ocean
