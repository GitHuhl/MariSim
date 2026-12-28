#include "obstacles.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace marisim::ocean {

namespace {

// Felzenszwalb & Huttenlocher 1D squared distance transform with the index of the nearest
// site. f[i] = 0 at sites, INF elsewhere (in), plus the site each came from.
void edt_1d(const std::vector<double> &f, const std::vector<int> &site_in, int n, std::vector<double> &d, std::vector<int> &site_out,
		std::vector<int> &v, std::vector<double> &z) {
	constexpr double INF = std::numeric_limits<double>::infinity();
	int k = -1;
	for (int q = 0; q < n; ++q) {
		if (f[q] == INF) {
			continue;
		}
		while (k >= 0) {
			const int p = v[k];
			const double s = ((f[q] + double(q) * q) - (f[p] + double(p) * p)) / (2.0 * q - 2.0 * p);
			if (s <= z[k]) {
				--k;
			} else {
				break;
			}
		}
		++k;
		v[k] = q;
		z[k] = k == 0 ? -INF : ((f[q] + double(q) * q) - (f[v[k - 1]] + double(v[k - 1]) * v[k - 1])) / (2.0 * q - 2.0 * v[k - 1]);
		z[k + 1] = INF;
	}
	if (k < 0) {
		for (int q = 0; q < n; ++q) {
			d[q] = INF;
			site_out[q] = -1;
		}
		return;
	}
	int j = 0;
	for (int q = 0; q < n; ++q) {
		while (z[j + 1] < q) {
			++j;
		}
		const int p = v[j];
		d[q] = double(q - p) * (q - p) + f[p];
		site_out[q] = site_in[p];
	}
}

// Exact 2D Euclidean distance (in cells) from every cell to the nearest site, and that site's
// flat index.
void edt_2d(const std::vector<bool> &is_site, int w, int h, std::vector<double> &dist, std::vector<int> &nearest) {
	constexpr double INF = std::numeric_limits<double>::infinity();
	const int m = std::max(w, h);
	std::vector<double> f(m), d(m), z(m + 1), g(size_t(w) * h);
	std::vector<int> v(m), si(m), so(m), gi(size_t(w) * h);
	// Columns (along j).
	for (int i = 0; i < w; ++i) {
		for (int j = 0; j < h; ++j) {
			const size_t k = size_t(j) * w + i;
			f[j] = is_site[k] ? 0.0 : INF;
			si[j] = int(k);
		}
		edt_1d(f, si, h, d, so, v, z);
		for (int j = 0; j < h; ++j) {
			g[size_t(j) * w + i] = d[j];
			gi[size_t(j) * w + i] = so[j];
		}
	}
	// Rows.
	dist.assign(size_t(w) * h, INF);
	nearest.assign(size_t(w) * h, -1);
	for (int j = 0; j < h; ++j) {
		for (int i = 0; i < w; ++i) {
			f[i] = g[size_t(j) * w + i];
			si[i] = gi[size_t(j) * w + i];
		}
		edt_1d(f, si, w, d, so, v, z);
		for (int i = 0; i < w; ++i) {
			dist[size_t(j) * w + i] = std::sqrt(d[i]);
			nearest[size_t(j) * w + i] = so[i];
		}
	}
}

} // namespace

bool ObstacleField::init(double x0, double z0, double cell, int width, int height, double d) {
	if (cell <= 0.0 || width < 1 || height < 1) {
		return false;
	}
	ox = x0;
	oz = z0;
	c = cell;
	w = width;
	h = height;
	open_depth = d;
	depth.assign(size_t(w) * h, float(d));
	dist.assign(size_t(w) * h, 1e4f);
	mat.assign(size_t(w) * h, 0);
	materials = {
		{ 0.0, 8.0 }, // 0 open water / default: reflective
		{ 0.0, 8.0 }, // 1 quay wall: reflective
		{ 0.25, 10.0 }, // 2 rubble breakwater: absorbs most (reflects ~10-25 % of the energy)
		{ 2.5, 30.0 }, // 3 beach: absorbs all
		{ 0.08, 6.0 }, // 4 rock: partly
	};
	done = false;
	return true;
}

void ObstacleField::set_cell(int i, int j, float d, int material) {
	if (i < 0 || j < 0 || i >= w || j >= h) {
		return;
	}
	depth[size_t(j) * w + i] = d;
	mat[size_t(j) * w + i] = uint8_t(std::clamp(material, 0, 255));
	done = false;
}

// Calls f(i, j) for every cell whose centre lies inside the polygon (even-odd rule).
template <typename F>
static void for_cells_in_polygon(const std::vector<double> &xz, double ox, double oz, double c, int w, int h, F f) {
	const size_t n = xz.size() / 2;
	if (n < 3) {
		return;
	}
	double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
	for (size_t k = 0; k < n; ++k) {
		x0 = std::min(x0, xz[2 * k]);
		x1 = std::max(x1, xz[2 * k]);
		z0 = std::min(z0, xz[2 * k + 1]);
		z1 = std::max(z1, xz[2 * k + 1]);
	}
	const int i0 = std::max(0, int(std::floor((x0 - ox) / c))), i1 = std::min(w - 1, int(std::floor((x1 - ox) / c)));
	const int j0 = std::max(0, int(std::floor((z0 - oz) / c))), j1 = std::min(h - 1, int(std::floor((z1 - oz) / c)));
	for (int j = j0; j <= j1; ++j) {
		const double pz = oz + (j + 0.5) * c;
		for (int i = i0; i <= i1; ++i) {
			const double px = ox + (i + 0.5) * c;
			bool inside = false;
			for (size_t a = 0, b = n - 1; a < n; b = a++) {
				const double ax = xz[2 * a], az = xz[2 * a + 1], bx = xz[2 * b], bz = xz[2 * b + 1];
				if ((az > pz) != (bz > pz) && px < (bx - ax) * (pz - az) / (bz - az) + ax) {
					inside = !inside;
				}
			}
			if (inside) {
				f(i, j);
			}
		}
	}
}

void ObstacleField::set_depth_polygon(const std::vector<double> &xz, double d) {
	for_cells_in_polygon(xz, ox, oz, c, w, h, [&](int i, int j) {
		float &cell = depth[size_t(j) * w + i];
		if (cell > 0.0f) {
			cell = float(d);
		}
	});
	done = false;
}

void ObstacleField::add_polygon(const std::vector<double> &xz, int material, double top) {
	for_cells_in_polygon(xz, ox, oz, c, w, h, [&](int i, int j) { set_cell(i, j, float(-top), material); });
}

void ObstacleField::finalize() {
	const size_t n = size_t(w) * h;
	std::vector<bool> solid(n), water(n);
	bool any_solid = false;
	for (size_t k = 0; k < n; ++k) {
		solid[k] = depth[k] <= 0.0f;
		water[k] = !solid[k];
		any_solid = any_solid || solid[k];
	}
	if (!any_solid) {
		std::fill(dist.begin(), dist.end(), 1e4f);
		done = true;
		return;
	}
	std::vector<double> to_solid, to_water;
	std::vector<int> nearest_solid, nearest_water;
	edt_2d(solid, w, h, to_solid, nearest_solid);
	edt_2d(water, w, h, to_water, nearest_water);
	for (size_t k = 0; k < n; ++k) {
		if (water[k]) {
			dist[k] = float((to_solid[k] - 0.5) * c);
			if (nearest_solid[k] >= 0) {
				mat[k] = mat[size_t(nearest_solid[k])];
			}
		} else {
			dist[k] = std::isinf(to_water[k]) ? -1e4f : float(-(to_water[k] - 0.5) * c);
		}
	}
	done = true;
}

void ObstacleField::slope_shore(int material, double run, double depth_at_run) {
	if (!done) {
		finalize();
	}
	for (size_t k = 0; k < depth.size(); ++k) {
		if (depth[k] > 0.0f && mat[k] == material && dist[k] < run) {
			depth[k] = std::min(depth[k], float(std::max(0.2, depth_at_run * std::max(0.0, double(dist[k])) / run)));
		}
	}
	finalize();
}

ObstacleSample ObstacleField::sample(double x, double z) const {
	ObstacleSample s;
	s.depth = float(open_depth);
	s.cell_depth = float(open_depth);
	const double fx = (x - ox) / c - 0.5, fz = (z - oz) / c - 0.5;
	if (fx < -0.5 || fz < -0.5 || fx > w - 0.5 || fz > h - 0.5) {
		return s;
	}
	const int i0 = std::clamp(int(std::floor(fx)), 0, w - 1), j0 = std::clamp(int(std::floor(fz)), 0, h - 1);
	const int i1 = std::min(i0 + 1, w - 1), j1 = std::min(j0 + 1, h - 1);
	const double tx = std::clamp(fx - i0, 0.0, 1.0), tz = std::clamp(fz - j0, 0.0, 1.0);
	auto bil = [&](const std::vector<float> &a) {
		const double top = a[size_t(j0) * w + i0] * (1 - tx) + a[size_t(j0) * w + i1] * tx;
		const double bot = a[size_t(j1) * w + i0] * (1 - tx) + a[size_t(j1) * w + i1] * tx;
		return float(top * (1 - tz) + bot * tz);
	};
	s.depth = bil(depth);
	s.distance = bil(dist);
	const int ni = std::clamp(int(std::floor(fx + 0.5)), 0, w - 1), nj = std::clamp(int(std::floor(fz + 0.5)), 0, h - 1);
	s.material = mat[size_t(nj) * w + ni];
	s.cell_depth = depth[size_t(nj) * w + ni];
	return s;
}

double ObstacleField::depth_with_gradient(double x, double z, double &dx, double &dz, bool &inside) const {
	dx = dz = 0.0;
	const double fx = (x - ox) / c - 0.5, fz = (z - oz) / c - 0.5;
	inside = !(fx < -0.5 || fz < -0.5 || fx > w - 0.5 || fz > h - 0.5);
	if (!inside) {
		return open_depth;
	}
	const int i0 = std::clamp(int(std::floor(fx)), 0, w - 1), j0 = std::clamp(int(std::floor(fz)), 0, h - 1);
	const int i1 = std::min(i0 + 1, w - 1), j1 = std::min(j0 + 1, h - 1);
	const double tx = std::clamp(fx - i0, 0.0, 1.0), tz = std::clamp(fz - j0, 0.0, 1.0);
	const double d00 = cell_depth(i0, j0), d10 = cell_depth(i1, j0), d01 = cell_depth(i0, j1), d11 = cell_depth(i1, j1);
	dx = fx < 0.0 ? 0.0 : ((d10 - d00) * (1 - tz) + (d11 - d01) * tz) / c;
	dz = fz < 0.0 ? 0.0 : ((d01 - d00) * (1 - tx) + (d11 - d10) * tx) / c;
	return (d00 * (1 - tx) + d10 * tx) * (1 - tz) + (d01 * (1 - tx) + d11 * tx) * tz;
}

} // namespace marisim::ocean
