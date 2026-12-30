#include "wake_sim.h"

#include <algorithm>
#include <cmath>

namespace marisim::ocean {

bool WakeSim::init(const WakeSimSettings &settings) {
	if (!is_power_of_two(settings.size) || settings.cell <= 0.0 || settings.dt <= 0.0) {
		return false;
	}
	s = settings;
	n = s.size;
	fft.resize(n);
	h.assign(size_t(n) * n, 0.0);
	phi.assign(size_t(n) * n, 0.0);
	z.assign(size_t(n) * n, Complex());
	sponge.assign(size_t(n) * n, 1.0);
	// exp(-rate * ramp^2 * dt) inside a border of sponge_fraction * n cells.
	const double border = std::max(1.0, s.sponge_fraction * n);
	for (int j = 0; j < n; ++j) {
		for (int i = 0; i < n; ++i) {
			const double e = std::min({ double(i) + 0.5, double(j) + 0.5, n - i - 0.5, n - j - 0.5 });
			const double ramp = std::max(0.0, 1.0 - e / border);
			sponge[size_t(j) * n + i] = std::exp(-s.sponge_rate * ramp * ramp * s.dt);
		}
	}
	t = 0.0;
	ox = oz = 0;
	levels = s.depth_levels.empty() ? std::vector<double>{ s.depth } : s.depth_levels;
	if (levels.size() > size_t(MAX_DEPTH_LEVELS)) {
		levels.resize(MAX_DEPTH_LEVELS);
	}
	info.assign(size_t(n) * n, WakeCellInfo{ 1.0f, 0.0f, float(s.depth), 0.0f });
	return true;
}

void WakeSim::set_obstacles(const ObstacleField *field) {
	obstacles = field;
}

// Blend coordinate of a depth among the levels: level index + fraction (log-depth).
static float depth_blend(const std::vector<double> &levels, double d) {
	if (levels.size() < 2 || d <= levels.front()) {
		return 0.0f;
	}
	for (size_t k = 0; k + 1 < levels.size(); ++k) {
		if (d < levels[k + 1]) {
			return float(double(k) + std::log(d / levels[k]) / std::log(levels[k + 1] / levels[k]));
		}
	}
	return float(levels.size() - 1);
}

void WakeSim::update_cell_info() {
	if (obstacles == nullptr) {
		const float b = depth_blend(levels, s.depth);
		for (WakeCellInfo &c : info) {
			c = { 1.0f, 0.0f, float(s.depth), b };
		}
		return;
	}
	for (int j = 0; j < n; ++j) {
		for (int i = 0; i < n; ++i) {
			const ObstacleSample o = obstacles->sample((ox + i + 0.5) * s.cell, (oz + j + 0.5) * s.cell);
			WakeCellInfo &c = info[size_t(j) * n + i];
			c.water = o.depth > 0.0f ? 1.0f : 0.0f;
			c.depth = std::max(o.depth, 0.0f);
			c.damping = 0.0f;
			if (o.depth > 0.0f && o.material >= 0 && size_t(o.material) < obstacles->materials.size()) {
				const ObstacleMaterial &m = obstacles->materials[o.material];
				const double r = std::clamp(1.0 - double(o.distance) / std::max(m.band, 1e-6), 0.0, 1.0);
				c.damping = float(m.absorption * r * r);
			}
			c.blend = depth_blend(levels, std::max(double(o.depth), 1e-3));
		}
	}
}

void WakeSim::recenter(double x, double zc) {
	const int64_t want_x = int64_t(std::floor(x / s.cell)) - n / 2;
	const int64_t want_z = int64_t(std::floor(zc / s.cell)) - n / 2;
	const int64_t dx = want_x - ox, dz = want_z - oz;
	if (dx == 0 && dz == 0) {
		return;
	}
	auto shift = [&](std::vector<double> &f) {
		std::vector<double> out(f.size(), 0.0);
		for (int j = 0; j < n; ++j) {
			const int64_t sj = j + dz;
			if (sj < 0 || sj >= n) {
				continue;
			}
			for (int i = 0; i < n; ++i) {
				const int64_t si = i + dx;
				if (si >= 0 && si < n) {
					out[size_t(j) * n + i] = f[size_t(sj) * n + size_t(si)];
				}
			}
		}
		f.swap(out);
	};
	shift(h);
	shift(phi);
	ox = want_x;
	oz = want_z;
}

void WakeSim::forward_fft(std::vector<Complex> &g) const {
	// Unnormalized forward DFT via the inverse one: F(x) = conj(IFFT(conj(x))).
	for (Complex &c : g) {
		c = std::conj(c);
	}
	fft.transform(g);
	for (Complex &c : g) {
		c = std::conj(c);
	}
}

void WakeSim::step(const std::vector<PressurePatch> &patches, double source_scale) {
	const double dt = s.dt;
	// Sources: dphi/dt += -p / rho = -g d.
	for (const PressurePatch &p : patches) {
		for (int r = 0; r < p.height; ++r) {
			const int64_t j = p.z0 + r - oz;
			if (j < 0 || j >= n) {
				continue;
			}
			for (int c = 0; c < p.width; ++c) {
				const int64_t i = p.x0 + c - ox;
				if (i >= 0 && i < n) {
					phi[size_t(j) * n + size_t(i)] -= s.gravity * double(p.depth[size_t(r) * p.width + c]) * source_scale * dt;
				}
			}
		}
	}
	update_cell_info();
	for (size_t k = 0; k < h.size(); ++k) {
		const double keep = sponge[k] * std::exp(-double(info[k].damping) * dt) * info[k].water;
		h[k] *= keep;
		phi[k] *= keep;
		z[k] = Complex(h[k], phi[k]);
	}
	forward_fft(z);

	const int nl = int(levels.size());
	if (nl == 1) {
		propagate(z, levels[0], h, phi);
	} else {
		std::vector<double> hl(size_t(nl) * h.size()), pl(size_t(nl) * h.size());
		std::vector<double> hk(h.size()), pk(h.size());
		for (int l = 0; l < nl; ++l) {
			propagate(z, levels[l], hk, pk);
			std::copy(hk.begin(), hk.end(), hl.begin() + size_t(l) * h.size());
			std::copy(pk.begin(), pk.end(), pl.begin() + size_t(l) * h.size());
		}
		for (size_t k = 0; k < h.size(); ++k) {
			const float b = info[k].blend;
			const int l0 = std::min(int(b), nl - 1), l1 = std::min(l0 + 1, nl - 1);
			const double f = double(b) - l0;
			h[k] = hl[size_t(l0) * h.size() + k] * (1.0 - f) + hl[size_t(l1) * h.size() + k] * f;
			phi[k] = pl[size_t(l0) * h.size() + k] * (1.0 - f) + pl[size_t(l1) * h.size() + k] * f;
		}
	}
	for (size_t k = 0; k < h.size(); ++k) {
		h[k] *= info[k].water;
		phi[k] *= info[k].water;
	}
	t += dt;
}

void WakeSim::propagate(const std::vector<Complex> &spectrum, double depth, std::vector<double> &h_out, std::vector<double> &phi_out) const {
	const std::vector<Complex> &z = spectrum;
	const double dt = s.dt;
	// Exact propagation of each mode. Z = H + i Phi with H, Phi the spectra of the real fields.
	std::vector<Complex> out(z.size());
	const double dk = 2.0 * M_PI / (n * s.cell);
	for (int j = 0; j < n; ++j) {
		const int fj = j < n / 2 ? j : j - n;
		const int mj = (n - j) % n;
		for (int i = 0; i < n; ++i) {
			const int fi = i < n / 2 ? i : i - n;
			const int mi = (n - i) % n;
			const Complex zk = z[size_t(j) * n + i];
			const Complex zm = std::conj(z[size_t(mj) * n + mi]);
			const Complex H = 0.5 * (zk + zm);
			const Complex P = Complex(0.0, -0.5) * (zk - zm);
			const double kx = fi * dk, kz = fj * dk;
			const double k = std::sqrt(kx * kx + kz * kz);
			Complex h2 = H, p2 = Complex();
			if (k > 0.0) {
				const double a = k * std::tanh(k * depth);
				const double w = std::sqrt(s.gravity * a);
				const double c = std::cos(w * dt), sn = std::sin(w * dt);
				const double damp = std::exp(-2.0 * s.viscosity * k * k * dt);
				h2 = (H * c + P * (a / w * sn)) * damp;
				p2 = (P * c - H * (s.gravity / w * sn)) * damp;
			}
			out[size_t(j) * n + i] = h2 + Complex(0.0, 1.0) * p2;
		}
	}
	fft.transform(out);
	const double norm = 1.0 / (double(n) * n);
	for (size_t k = 0; k < out.size(); ++k) {
		h_out[k] = out[k].real() * norm;
		phi_out[k] = out[k].imag() * norm;
	}
}

PressurePatch smooth_patch(const PressurePatch &p, double sigma, double cell) {
	if (sigma <= 0.0 || p.width <= 0 || p.height <= 0) {
		return p;
	}
	const int r = int(std::ceil(3.0 * sigma / cell));
	std::vector<double> kernel(2 * r + 1);
	double sum = 0.0;
	for (int k = -r; k <= r; ++k) {
		kernel[k + r] = std::exp(-0.5 * (k * cell / sigma) * (k * cell / sigma));
		sum += kernel[k + r];
	}
	for (double &k : kernel) {
		k /= sum;
	}
	PressurePatch out;
	out.x0 = p.x0 - r;
	out.z0 = p.z0 - r;
	out.width = p.width + 2 * r;
	out.height = p.height + 2 * r;
	// Rows, then columns (separable).
	std::vector<double> tmp(size_t(out.width) * p.height, 0.0);
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < p.width; ++i) {
			const double v = p.depth[size_t(j) * p.width + i];
			if (v == 0.0) {
				continue;
			}
			for (int k = 0; k <= 2 * r; ++k) {
				tmp[size_t(j) * out.width + i + k] += v * kernel[k];
			}
		}
	}
	out.depth.assign(size_t(out.width) * out.height, 0.0f);
	std::vector<double> acc(out.depth.size(), 0.0);
	for (int j = 0; j < p.height; ++j) {
		for (int i = 0; i < out.width; ++i) {
			const double v = tmp[size_t(j) * out.width + i];
			if (v == 0.0) {
				continue;
			}
			for (int k = 0; k <= 2 * r; ++k) {
				acc[size_t(j + k) * out.width + i] += v * kernel[k];
			}
		}
	}
	for (size_t k = 0; k < acc.size(); ++k) {
		out.depth[k] = float(acc[k]);
	}
	return out;
}

double WakeSim::height_at(double x, double zc) const {
	const double fx = x / s.cell - 0.5 - double(ox);
	const double fz = zc / s.cell - 0.5 - double(oz);
	const double i0 = std::floor(fx), j0 = std::floor(fz);
	const double tx = fx - i0, tz = fz - j0;
	auto at = [&](double i, double j) {
		return (i < 0 || j < 0 || i >= n || j >= n) ? 0.0 : h[size_t(j) * n + size_t(i)];
	};
	return (1 - tz) * ((1 - tx) * at(i0, j0) + tx * at(i0 + 1, j0)) + tz * ((1 - tx) * at(i0, j0 + 1) + tx * at(i0 + 1, j0 + 1));
}

KelvinMeasurement measure_kelvin(const std::vector<double> &heights, int size, double cell, int64_t origin_x,
		int64_t origin_z, double x, double z, double dir_x, double dir_z, double speed, double gravity) {
	KelvinMeasurement m;
	const double len = std::hypot(dir_x, dir_z);
	dir_x /= len;
	dir_z /= len;
	const double side_x = -dir_z, side_z = dir_x;
	auto sample = [&](double s_back, double y) {
		const double wx = x - dir_x * s_back + side_x * y;
		const double wz = z - dir_z * s_back + side_z * y;
		const double fx = wx / cell - 0.5 - double(origin_x), fz = wz / cell - 0.5 - double(origin_z);
		const double i0 = std::floor(fx), j0 = std::floor(fz);
		const double tx = fx - i0, tz = fz - j0;
		auto at = [&](double i, double j) {
			return (i < 0 || j < 0 || i >= size || j >= size) ? 0.0 : heights[size_t(j) * size + size_t(i)];
		};
		return (1 - tz) * ((1 - tx) * at(i0, j0) + tx * at(i0 + 1, j0)) + tz * ((1 - tx) * at(i0, j0 + 1) + tx * at(i0 + 1, j0 + 1));
	};

	const double lambda = 2.0 * M_PI * speed * speed / gravity;
	// Stay clear of the source's local dent and of the sponge border.
	const double reach = 0.5 * size * cell * (1.0 - 0.15); // distance from the centre kept clear of the sponge
	const double step = 0.25 * cell;

	// Transverse wavelength: the dominant periodic component of the centreline profile
	// (Hann-windowed spectral peak over candidate wavelengths), which ignores short ripples
	// riding on the transverse waves.
	std::vector<double> prof;
	const double s0 = 2.0 * lambda, s1 = std::min(s0 + 6.0 * lambda, reach);
	for (double sb = s0; sb <= s1; sb += step) {
		prof.push_back(sample(sb, 0.0));
	}
	if (prof.size() > 8) {
		double mean = 0.0;
		for (double v : prof) {
			mean += v;
		}
		mean /= prof.size();
		const double span = (prof.size() - 1) * step;
		auto power = [&](double wl) {
			double re = 0.0, im = 0.0;
			for (size_t i = 0; i < prof.size(); ++i) {
				const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / (prof.size() - 1));
				const double ph = 2.0 * M_PI * (i * step) / wl;
				re += w * (prof[i] - mean) * std::cos(ph);
				im += w * (prof[i] - mean) * std::sin(ph);
			}
			return re * re + im * im;
		};
		// Coarse scan from 4 cells to half the window, then refine around the peak.
		double best = 0.0, best_wl = 0.0;
		for (double wl = 4.0 * cell; wl <= 0.5 * span; wl *= 1.01) {
			const double p = power(wl);
			if (p > best) {
				best = p;
				best_wl = wl;
			}
		}
		for (double wl = best_wl * 0.98; wl <= best_wl * 1.02; wl += best_wl * 0.0005) {
			const double p = power(wl);
			if (p > best) {
				best = p;
				m.transverse_wavelength = wl;
			}
		}
		if (m.transverse_wavelength == 0.0) {
			m.transverse_wavelength = best_wl;
		}
	}

	// Kelvin angle: the cusp lines bounding the wake. At each downstream station, build the
	// lateral amplitude profile (max |h| over one wavelength along the track) on each side and
	// take its outermost local maximum that reaches 20 % of the station's peak: the cusp ridge,
	// (a hull makes two such ridges, off the bow and off the stern, and the bow's is about 30 %
	// of the peak at Fr 0.2: a limit there picks one ridge at some stations and the other elsewhere),
	// whatever transverse or diverging waves lie inside it. The angle is the slope of a straight
	// line fitted (robustly) through the ridge points, so it doesn't depend on where along a long
	// hull the V starts (the bow, not the hull's centre).
	std::vector<double> fs, fy;
	for (double sb = 3.0 * lambda; sb < reach; sb += 0.25 * lambda) {
		const double y_max = std::min(sb * 0.6, reach);
		for (int side = -1; side <= 1; side += 2) {
			std::vector<double> amp, ys;
			for (double y = step; y <= y_max; y += step * 2) {
				double a = 0.0;
				for (double d = -0.5 * lambda; d <= 0.5 * lambda; d += step * 2) {
					a = std::max(a, std::abs(sample(sb + d, side * y)));
				}
				amp.push_back(a);
				ys.push_back(y);
			}
			const double peak = amp.empty() ? 0.0 : *std::max_element(amp.begin(), amp.end());
			double cusp = 0.0;
			for (size_t k = 1; k + 1 < amp.size(); ++k) {
				if (amp[k] >= amp[k - 1] && amp[k] >= amp[k + 1] && amp[k] >= 0.2 * peak) {
					cusp = ys[k];
				}
			}
			if (cusp > 0.0) {
				fs.push_back(sb);
				fy.push_back(cusp);
			}
		}
		++m.rows;
	}
	if (fs.size() >= 4) {
		// Least squares, then drop ridge points far off the line (stations whose outermost
		// ridge is something else: start-up rings, a faint arc) and refit.
		std::vector<bool> keep(fs.size(), true);
		double slope = 0.0, icpt = 0.0;
		for (int pass = 0; pass < 2; ++pass) {
			double ms = 0.0, my = 0.0, n = 0.0;
			for (size_t k = 0; k < fs.size(); ++k) {
				if (keep[k]) {
					ms += fs[k];
					my += fy[k];
					n += 1.0;
				}
			}
			ms /= n;
			my /= n;
			double sxy = 0.0, sxx = 0.0;
			for (size_t k = 0; k < fs.size(); ++k) {
				if (keep[k]) {
					sxy += (fs[k] - ms) * (fy[k] - my);
					sxx += (fs[k] - ms) * (fs[k] - ms);
				}
			}
			slope = sxy / sxx;
			icpt = my - slope * ms;
			if (pass == 0) {
				std::vector<double> res(fs.size());
				for (size_t k = 0; k < fs.size(); ++k) {
					res[k] = std::abs(fy[k] - (icpt + slope * fs[k]));
				}
				std::vector<double> sorted = res;
				std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
				const double limit = std::max(3.0 * sorted[sorted.size() / 2], 0.5 * lambda);
				int kept = 0;
				for (size_t k = 0; k < fs.size(); ++k) {
					keep[k] = res[k] <= limit;
					kept += keep[k] ? 1 : 0;
				}
				if (kept < 4) {
					break;
				}
			}
		}
		m.half_angle_deg = std::atan(slope) * 180.0 / M_PI;
	}
	return m;
}

} // namespace marisim::ocean
