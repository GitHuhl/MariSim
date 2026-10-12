#include "turbulence.h"

#include <algorithm>
#include <cmath>

namespace marisim::ocean {

bool TurbulenceSim::init(const TurbulenceSettings &settings) {
	if (settings.size < 4 || settings.cell <= 0.0 || settings.dt <= 0.0) {
		return false;
	}
	s = settings;
	n = s.size;
	q.assign(size_t(n) * n * 4, 0.0);
	next.assign(q.size(), 0.0);
	ox = oz = shift_x = shift_z = 0;
	return true;
}

void TurbulenceSim::recenter(double x, double z) {
	const int64_t want_x = int64_t(std::floor(x / s.cell)) - n / 2;
	const int64_t want_z = int64_t(std::floor(z / s.cell)) - n / 2;
	shift_x += want_x - ox;
	shift_z += want_z - oz;
	ox = want_x;
	oz = want_z;
}

void TurbulenceSim::step(const std::vector<TurbulencePatch> &patches, const std::vector<double> *phi, const std::vector<double> *heights,
		const std::vector<WakeCellInfo> *cells) {
	const bool obstacles = cells != nullptr && cells->size() == size_t(n) * n;
	const bool breaking = obstacles && heights != nullptr && heights->size() == size_t(n) * n;
	const double dt = s.dt;
	const double diff = s.diffusivity * dt / (s.cell * s.cell);
	const double decay[4] = { std::exp(-dt / s.foam_life), std::exp(-dt / s.bubble_life), std::exp(-dt / s.current_life),
		std::exp(-dt / s.current_life) };
	const bool waves = phi != nullptr && phi->size() == size_t(n) * n && s.wave_advection != 0.0;

	// Previous state at old-grid cell (i, j), channel c; zero outside.
	auto old = [&](int64_t i, int64_t j, int c) {
		return (i < 0 || j < 0 || i >= n || j >= n) ? 0.0 : q[(size_t(j) * n + size_t(i)) * 4 + c];
	};
	auto ph = [&](int i, int j) {
		i = std::clamp(i, 0, n - 1);
		j = std::clamp(j, 0, n - 1);
		return (*phi)[size_t(j) * n + i];
	};

	for (int j = 0; j < n; ++j) {
		for (int i = 0; i < n; ++i) {
			const int64_t pi = i + shift_x, pj = j + shift_z;
			double ux = old(pi, pj, 2), uz = old(pi, pj, 3);
			if (waves) {
				ux += s.wave_advection * (ph(i + 1, j) - ph(i - 1, j)) / (2.0 * s.cell);
				uz += s.wave_advection * (ph(i, j + 1) - ph(i, j - 1)) / (2.0 * s.cell);
			}
			// Departure point in old-grid cell coordinates; bilinear sample.
			const double dx = double(pi) - ux * dt / s.cell, dz = double(pj) - uz * dt / s.cell;
			const double fx = std::floor(dx), fz = std::floor(dz);
			const double tx = dx - fx, tz = dz - fz;
			const int64_t i0 = int64_t(fx), j0 = int64_t(fz);
			double v[4];
			for (int c = 0; c < 4; ++c) {
				const double a = old(i0, j0, c) * (1.0 - tx) + old(i0 + 1, j0, c) * tx;
				const double b = old(i0, j0 + 1, c) * (1.0 - tx) + old(i0 + 1, j0 + 1, c) * tx;
				const double lap = old(pi + 1, pj, c) + old(pi - 1, pj, c) + old(pi, pj + 1, c) + old(pi, pj - 1, c) - 4.0 * old(pi, pj, c);
				v[c] = a * (1.0 - tz) + b * tz + diff * lap;
			}
			// Sources.
			for (const TurbulencePatch &p : patches) {
				const int64_t c = ox + i - p.x0, r = oz + j - p.z0;
				if (c < 0 || r < 0 || c >= p.width || r >= p.height) {
					continue;
				}
				const float *d = &p.data[(size_t(r) * p.width + size_t(c)) * TurbulencePatch::STRIDE];
				v[0] += double(d[0]) * dt;
				v[1] += double(d[1]) * dt;
				const double k = 1.0 - std::exp(-double(d[2]) * dt);
				v[2] += (double(d[3]) - v[2]) * k;
				v[3] += (double(d[4]) - v[3]) * k;
			}
			if (breaking) {
				const WakeCellInfo &ci = (*cells)[size_t(j) * n + i];
				const double limit = 0.4 * double(ci.depth);
				if (limit > 0.0) {
					const double hh = std::abs((*heights)[size_t(j) * n + i]);
					const double over = std::max(std::clamp(hh / limit - 1.0, 0.0, 1.0), std::clamp(double(ci.damping) * hh * hh / s.absorbed_power, 0.0, 1.0));
					v[0] += s.breaking_foam * over * dt;
					v[1] += s.breaking_foam * over * dt;
				}
			}
			if (obstacles && (*cells)[size_t(j) * n + i].water == 0.0f) {
				v[0] = v[1] = v[2] = v[3] = 0.0;
			}
			double *out = &next[(size_t(j) * n + i) * 4];
			out[0] = std::clamp(v[0] * decay[0], 0.0, s.max_foam);
			out[1] = std::clamp(v[1] * decay[1], 0.0, s.max_foam);
			out[2] = v[2] * decay[2];
			out[3] = v[3] * decay[3];
		}
	}
	q.swap(next);
	shift_x = shift_z = 0;
}

double TurbulenceSim::foam_at(double x, double z) const {
	const int64_t i = int64_t(std::floor(x / s.cell)) - ox, j = int64_t(std::floor(z / s.cell)) - oz;
	return (i < 0 || j < 0 || i >= n || j >= n) ? 0.0 : q[(size_t(j) * n + size_t(i)) * 4];
}

} // namespace marisim::ocean
