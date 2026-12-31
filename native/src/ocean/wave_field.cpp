#include "wave_field.h"

#include <algorithm>
#include <cmath>

namespace marisim::ocean {

namespace {

constexpr double PI = 3.141592653589793;

int wrap(int i, int n) {
	const int r = i % n;
	return r < 0 ? r + n : r;
}

// Catmull-Rom weights for nodes at offsets -1, 0, 1, 2 from floor(t).
void catmull_rom_weights(double t, double w[4]) {
	const double t2 = t * t;
	const double t3 = t2 * t;
	w[0] = -0.5 * t3 + t2 - 0.5 * t;
	w[1] = 1.5 * t3 - 2.5 * t2 + 1.0;
	w[2] = -1.5 * t3 + 2.0 * t2 + 0.5 * t;
	w[3] = 0.5 * t3 - 0.5 * t2;
}

// d/dt of catmull_rom_weights().
void catmull_rom_derivative_weights(double t, double w[4]) {
	const double t2 = t * t;
	w[0] = -1.5 * t2 + 2.0 * t - 0.5;
	w[1] = 4.5 * t2 - 5.0 * t;
	w[2] = -4.5 * t2 + 4.0 * t + 0.5;
	w[3] = 1.5 * t2 - t;
}

// Linear wave theory over a flat seabed: what is left of a wave's pressure (as head) and
// vertical motion `depth` m down.
void depth_factors(double k, double depth, double seabed, double &head, double &rise) {
	const double above_bed = std::max(0.0, seabed - depth);
	if (k * seabed > 20.0) { // deep water, where cosh would overflow
		head = rise = std::exp(-k * depth);
		return;
	}
	head = std::cosh(k * above_bed) / std::cosh(k * seabed);
	rise = std::sinh(k * above_bed) / std::sinh(k * seabed);
}

Vec3d add(const Vec3d &a, const Vec3d &b) {
	return { a.x + b.x, a.y + b.y, a.z + b.z };
}

} // namespace

bool CascadeField::init(const CascadeParams &params, int band, int grid, bool below_surface) {
	bins.clear();
	levels.clear();
	nonzero_rows.clear();
	const int n = params.map_size;
	const bool valid = is_power_of_two(n) && params.tile_length_x > 0.0 && params.tile_length_y > 0.0 &&
			(band < 0 || (band < n / 2 && is_power_of_two(grid) && grid >= 2 * band + 1));
	if (!valid) {
		return false;
	}
	p = params;
	in = make_spectrum_inputs(p);
	band_limit = band;
	m = band < 0 ? n : grid;

	fft.resize(m);
	layer0.assign(size_t(m) * m, Complex());
	layer1.assign(size_t(m) * m, Complex());
	disp_x.assign(size_t(m) * m, 0.0);
	disp_y.assign(size_t(m) * m, 0.0);
	disp_z.assign(size_t(m) * m, 0.0);

	const int half = n / 2;
	const int lo = band < 0 ? 0 : half - band;
	const int hi = band < 0 ? n - 1 : half + band;
	for (int ix = lo; ix <= hi; ++ix) {
		nonzero_rows.push_back(wrap(ix - half, m));
		for (int iy = lo; iy <= hi; ++iy) {
			Bin b;
			b.freq_row = ix - half;
			b.freq_col = iy - half;
			b.cell = wrap(b.freq_row, m) * m + wrap(b.freq_col, m);
			b.h0 = spectrum_texel(in, ix, iy, n);
			// spectrum_modulate.glsl
			b.k_vec_x = (ix - n * 0.5) * 2.0 * PI / double(in.tile_length_x);
			b.k_vec_y = (iy - n * 0.5) * 2.0 * PI / double(in.tile_length_y);
			const double k = std::sqrt(b.k_vec_x * b.k_vec_x + b.k_vec_y * b.k_vec_y) + 1e-6;
			b.k_unit_x = b.k_vec_x / k;
			b.k_unit_y = b.k_vec_y / k;
			b.omega = std::sqrt(G * k * std::tanh(k * double(in.depth)));
			bins.push_back(b);
		}
	}
	has_below = below_surface && p.displacement_scale != 0.0 && band > 0;
	if (has_below) {
		surface_rise.assign(size_t(m) * m, 0.0);
		// The seabed is a level too: the waves feel it, and nothing lies deeper.
		for (const double depth : { 2.0, 5.0, 12.0, 30.0 }) {
			if (depth >= 0.75 * p.depth) {
				break;
			}
			add_level(depth);
		}
		add_level(std::min(p.depth, 60.0));
	}
	return true;
}

void CascadeField::add_level(double depth) {
	// Waves with k * depth > 2.2 have less than 11 % of their amplitude left: leave them out, so
	// deeper levels fit on smaller grids.
	const double shortest_tile = std::min(p.tile_length_x, p.tile_length_y);
	const int band = std::clamp(int(2.2 / depth * shortest_tile / (2.0 * PI)), 1, band_limit);
	DepthLevel l;
	l.depth = depth;
	// One node per Nyquist sample is enough here (about 1.5 % interpolation error).
	l.m = std::min(m, std::max(8, next_power_of_two(2 * band + 1)));
	l.fft.resize(l.m);
	l.grid.assign(size_t(l.m) * l.m, Complex());
	for (int row = -band; row <= band; ++row) {
		l.nonzero_rows.push_back(wrap(row, l.m));
	}
	for (size_t i = 0; i < bins.size(); ++i) {
		const Bin &b = bins[i];
		if (std::abs(b.freq_row) > band || std::abs(b.freq_col) > band || (b.freq_row == 0 && b.freq_col == 0)) {
			continue;
		}
		const double k = std::hypot(b.k_vec_x, b.k_vec_y);
		double head, rise;
		depth_factors(k, depth, p.depth, head, rise);
		l.bins.push_back({ int(i), wrap(b.freq_row, l.m) * l.m + wrap(b.freq_col, l.m), head, rise });
	}
	levels.push_back(std::move(l));
}

void CascadeField::evaluate(double time) {
	std::fill(layer0.begin(), layer0.end(), Complex());
	std::fill(layer1.begin(), layer1.end(), Complex());
	coeff0.resize(bins.size());
	coeff1.resize(bins.size());
	height_now.resize(has_below ? bins.size() : 0);
	rise_now.resize(height_now.size());

	// Same algebra and packing as spectrum_modulate.glsl, so the reference mode reproduces the
	// GPU's leakage at Nyquist bins too.
	for (size_t bi = 0; bi < bins.size(); ++bi) {
		const Bin &b = bins[bi];
		// -omega t: with the transform's exp(+i k x) that makes h0(k) travel along +k.
		const double phase = -b.omega * time;
		const Complex mod(std::cos(phase), std::sin(phase));
		const Complex h = cmul(b.h0.h0, mod) + cmul(b.h0.h0_minus_conj, std::conj(mod));
		const Complex h_inv(-h.imag(), h.real());

		const Complex hx = h_inv * b.k_unit_y;
		const Complex hy = h;
		const Complex hz = h_inv * b.k_unit_x;
		// The slot beside hz carries dhy/dx on the GPU. Physics doesn't use it, so with
		// has_below it carries the surface's vertical speed instead.
		Complex beside_hz = h_inv * b.k_vec_y;
		if (has_below) {
			const Complex d = cmul(b.h0.h0, mod) - cmul(b.h0.h0_minus_conj, std::conj(mod));
			height_now[bi] = h;
			rise_now[bi] = Complex(d.imag() * b.omega, -d.real() * b.omega); // d/dt h
			beside_hz = rise_now[bi];
		}

		coeff0[bi] = Complex(hx.real() - hy.imag(), hx.imag() + hy.real());
		coeff1[bi] = Complex(hz.real() - beside_hz.imag(), hz.imag() + beside_hz.real());
		layer0[b.cell] = coeff0[bi];
		layer1[b.cell] = coeff1[bi];
	}

	fft.transform(layer0, nonzero_rows);
	fft.transform(layer1, nonzero_rows);

	for (size_t i = 0; i < layer0.size(); ++i) {
		disp_x[i] = layer0[i].real();
		disp_y[i] = layer0[i].imag();
		disp_z[i] = layer1[i].real();
	}
	if (!has_below) {
		return;
	}
	for (size_t i = 0; i < layer1.size(); ++i) {
		surface_rise[i] = layer1[i].imag();
	}
	for (DepthLevel &l : levels) {
		std::fill(l.grid.begin(), l.grid.end(), Complex());
		for (const DepthLevel::LevelBin &lb : l.bins) {
			const Complex a = height_now[lb.bin] * lb.head;
			const Complex b = rise_now[lb.bin] * lb.rise;
			l.grid[lb.cell] = Complex(a.real() - b.imag(), a.imag() + b.real());
		}
		l.fft.transform(l.grid, l.nonzero_rows);
	}
}

WaterMotion CascadeField::sample_level(int level, double ux, double uz) const {
	const int n = level < 0 ? m : levels[level].m;
	const double fa = ux * n, fb = uz * n;
	const double a0 = std::floor(fa);
	const double b0 = std::floor(fb);
	double wa[4], wb[4];
	catmull_rom_weights(fa - a0, wa);
	catmull_rom_weights(fb - b0, wb);
	int cols[4];
	for (int i = 0; i < 4; ++i) {
		cols[i] = wrap(int(a0) - 1 + i, n);
	}
	WaterMotion out;
	for (int j = 0; j < 4; ++j) {
		const size_t row = size_t(wrap(int(b0) - 1 + j, n)) * n;
		for (int i = 0; i < 4; ++i) {
			const size_t idx = row + cols[i];
			const double w = wa[i] * wb[j];
			out.head += w * (level < 0 ? disp_y[idx] : levels[level].grid[idx].real());
			out.rise += w * (level < 0 ? surface_rise[idx] : levels[level].grid[idx].imag());
		}
	}
	return out;
}

WaterMotion CascadeField::below(double x, double z, double depth) const {
	if (!has_below) {
		return {};
	}
	double ux = x / p.tile_length_x;
	double uz = z / p.tile_length_y;
	ux -= std::floor(ux);
	uz -= std::floor(uz);
	int next = 0;
	while (next < int(levels.size()) && levels[next].depth <= depth) {
		++next;
	}
	const double s = p.displacement_scale;
	WaterMotion a = sample_level(next - 1, ux, uz);
	if (next < int(levels.size())) {
		// Between levels, follow an exponential that falls by e across the gap.
		const double top = next > 0 ? levels[next - 1].depth : 0.0;
		const double t = (1.0 - std::exp(-(std::max(0.0, depth) - top) / (levels[next].depth - top))) / (1.0 - std::exp(-1.0));
		const WaterMotion b = sample_level(next, ux, uz);
		a.head += (b.head - a.head) * t;
		a.rise += (b.rise - a.rise) * t;
	}
	return { a.head * s, a.rise * s };
}

WaterMotion CascadeField::below_exact(double x, double z, double depth) const {
	if (!has_below) {
		return {};
	}
	double fa, fb;
	grid_coords(x, z, fa, fb);
	WaterMotion out;
	for (size_t i = 0; i < bins.size(); ++i) {
		const Bin &b = bins[i];
		if (b.freq_row == 0 && b.freq_col == 0) {
			continue;
		}
		double head, rise;
		depth_factors(std::hypot(b.k_vec_x, b.k_vec_y), depth, p.depth, head, rise);
		const double phase = 2.0 * PI * (b.freq_row * fb + b.freq_col * fa) / m;
		const Complex e(std::cos(phase), std::sin(phase));
		out.head += cmul(height_now[i], e).real() * head;
		out.rise += cmul(rise_now[i], e).real() * rise;
	}
	return { out.head * p.displacement_scale, out.rise * p.displacement_scale };
}

Vec3d CascadeField::node(int a, int b) const {
	const size_t i = size_t(wrap(b, m)) * m + wrap(a, m);
	return { disp_x[i], disp_y[i], disp_z[i] };
}

void CascadeField::grid_coords(double x, double z, double &fa, double &fb) const {
	// Node i sits at i / m of the tile whatever the resolution; water.gd's map_offsets carry the
	// half texel that puts the GPU's texel centres on the same points. Wrap in double before
	// scaling so large absolute coordinates keep full precision.
	double ux = x / p.tile_length_x;
	double uz = z / p.tile_length_y;
	ux -= std::floor(ux);
	uz -= std::floor(uz);
	fa = ux * m;
	fb = uz * m;
}

Vec3d CascadeField::sample(double x, double z) const {
	if (p.displacement_scale == 0.0 || bins.empty()) {
		return {};
	}
	double fa, fb;
	grid_coords(x, z, fa, fb);
	const double a0 = std::floor(fa);
	const double b0 = std::floor(fb);
	double wa[4], wb[4];
	catmull_rom_weights(fa - a0, wa);
	catmull_rom_weights(fb - b0, wb);

	Vec3d out;
	for (int j = 0; j < 4; ++j) {
		const int row = wrap(int(b0) - 1 + j, m);
		Vec3d acc;
		for (int i = 0; i < 4; ++i) {
			const size_t idx = size_t(row) * m + wrap(int(a0) - 1 + i, m);
			acc.x += wa[i] * disp_x[idx];
			acc.y += wa[i] * disp_y[idx];
			acc.z += wa[i] * disp_z[idx];
		}
		out.x += wb[j] * acc.x;
		out.y += wb[j] * acc.y;
		out.z += wb[j] * acc.z;
	}
	const double s = p.displacement_scale;
	return { out.x * s, out.y * s, out.z * s };
}

Vec3d CascadeField::sample_exact(double x, double z) const {
	if (p.displacement_scale == 0.0 || bins.empty()) {
		return {};
	}
	double fa, fb;
	grid_coords(x, z, fa, fb);
	Complex sum0, sum1;
	for (size_t bi = 0; bi < bins.size(); ++bi) {
		const double phase = 2.0 * PI * (bins[bi].freq_row * fb + bins[bi].freq_col * fa) / m;
		const Complex e(std::cos(phase), std::sin(phase));
		sum0 += cmul(coeff0[bi], e);
		sum1 += cmul(coeff1[bi], e);
	}
	const double s = p.displacement_scale;
	return { sum0.real() * s, sum0.imag() * s, sum1.real() * s };
}

void CascadeField::sample_with_gradient(double x, double z, Vec3d &d, Vec3d &d_dx, Vec3d &d_dz) const {
	d = d_dx = d_dz = Vec3d();
	if (p.displacement_scale == 0.0 || bins.empty()) {
		return;
	}
	double fa, fb;
	grid_coords(x, z, fa, fb);
	const double a0 = std::floor(fa);
	const double b0 = std::floor(fb);
	double wa[4], wb[4], da[4], db[4];
	catmull_rom_weights(fa - a0, wa);
	catmull_rom_weights(fb - b0, wb);
	catmull_rom_derivative_weights(fa - a0, da);
	catmull_rom_derivative_weights(fb - b0, db);

	for (int j = 0; j < 4; ++j) {
		const int row = wrap(int(b0) - 1 + j, m);
		Vec3d acc, acc_da;
		for (int i = 0; i < 4; ++i) {
			const size_t idx = size_t(row) * m + wrap(int(a0) - 1 + i, m);
			const Vec3d v{ disp_x[idx], disp_y[idx], disp_z[idx] };
			acc = add(acc, { wa[i] * v.x, wa[i] * v.y, wa[i] * v.z });
			acc_da = add(acc_da, { da[i] * v.x, da[i] * v.y, da[i] * v.z });
		}
		d = add(d, { wb[j] * acc.x, wb[j] * acc.y, wb[j] * acc.z });
		d_dx = add(d_dx, { wb[j] * acc_da.x, wb[j] * acc_da.y, wb[j] * acc_da.z });
		d_dz = add(d_dz, { db[j] * acc.x, db[j] * acc.y, db[j] * acc.z });
	}
	// Grid units -> world metres (fa = x / tile_length_x * m + const).
	const double s = p.displacement_scale;
	const double sx = s * m / p.tile_length_x;
	const double sz = s * m / p.tile_length_y;
	d = { d.x * s, d.y * s, d.z * s };
	d_dx = { d_dx.x * sx, d_dx.y * sx, d_dx.z * sx };
	d_dz = { d_dz.x * sz, d_dz.y * sz, d_dz.z * sz };
}

double CascadeField::variance_fraction() const {
	const int n = p.map_size;
	const int half = n / 2;
	double kept = 0.0, total = 0.0;
	for (int ix = 0; ix < n; ++ix) {
		for (int iy = 0; iy < n; ++iy) {
			const SpectrumTexel t = spectrum_texel(in, ix, iy, n);
			const double e = std::norm(t.h0) + std::norm(t.h0_minus_conj);
			total += e;
			if (band_limit < 0 || (std::abs(ix - half) <= band_limit && std::abs(iy - half) <= band_limit)) {
				kept += e;
			}
		}
	}
	return total > 0.0 ? kept / total : 1.0;
}

double CascadeField::min_wavelength() const {
	const int b = band_limit < 0 ? p.map_size / 2 : band_limit;
	return b > 0 ? std::min(p.tile_length_x, p.tile_length_y) / b : 0.0;
}

double ShoreFade::factor(double x, double z, double &dx, double &dz) const {
	dx = dz = 0.0;
	if (field == nullptr || !field->finalized()) {
		return 1.0;
	}
	double gx, gz;
	bool inside;
	const double t = field->depth_with_gradient(x, z, gx, gz, inside) / wave_depth;
	if (!inside || t >= 1.0) {
		return 1.0;
	}
	if (t <= 0.0) {
		return 0.0;
	}
	const double slope = 6.0 * t * (1.0 - t) / wave_depth;
	dx = slope * gx;
	dz = slope * gz;
	return t * t * (3.0 - 2.0 * t);
}

void WaveField::add_bands(const CascadeField &cascade) {
	// Four bands per octave, from 200 m waves down.
	constexpr double LONGEST = 2.0 * PI / 200.0;
	band_energy.resize(24, { 0.0, 0.0 });
	cascade.each_variance([&](double k, double variance) {
		const int i = std::clamp(int(4.0 * std::log2(k / LONGEST)), 0, int(band_energy.size()) - 1);
		band_energy[i].k += variance * k;
		band_energy[i].share += variance;
	});
	double total = 0.0;
	for (const WaveBand &b : band_energy) {
		total += b.share;
	}
	wave_bands.clear();
	for (const WaveBand &b : band_energy) {
		if (b.share > 0.0) {
			wave_bands.push_back({ b.k / b.share, b.share / total });
		}
	}
}

int WaveField::add_cascade(const CascadeParams &params) {
	CascadeField field;
	const double shortest_tile = std::min(params.tile_length_x, params.tile_length_y);
	int band = int(std::floor(shortest_tile / settings.min_wavelength));
	band = std::clamp(band, 0, params.map_size / 2 - 1);
	if (params.displacement_scale == 0.0) {
		band = 0;
	}
	const int grid = std::max(4, next_power_of_two(2 * std::max(1, settings.oversample) * band + 1));
	if (!field.init(params, band, grid, settings.below_surface)) {
		return -1;
	}
	add_bands(field);
	cascades.push_back(std::move(field));
	return int(cascades.size()) - 1;
}

bool WaveField::evaluate(const std::vector<double> &times) {
	if (times.size() != cascades.size()) {
		return false;
	}
	for (size_t i = 0; i < cascades.size(); ++i) {
		cascades[i].evaluate(times[i]);
	}
	return true;
}

Vec3d WaveField::displacement(double x, double z) const {
	Vec3d d;
	for (const CascadeField &c : cascades) {
		const Vec3d s = c.sample(x, z);
		d.x += s.x;
		d.y += s.y;
		d.z += s.z;
	}
	double fx, fz;
	const double f = shore.factor(x, z, fx, fz);
	return { d.x * f, d.y * f, d.z * f };
}

void WaveField::displacement_with_gradient(double x, double z, Vec3d &d, Vec3d &d_dx, Vec3d &d_dz) const {
	d = d_dx = d_dz = Vec3d();
	for (const CascadeField &c : cascades) {
		Vec3d cd, cx, cz;
		c.sample_with_gradient(x, z, cd, cx, cz);
		d = add(d, cd);
		d_dx = add(d_dx, cx);
		d_dz = add(d_dz, cz);
	}
	double fx, fz;
	const double f = shore.factor(x, z, fx, fz);
	if (f != 1.0) { // product rule
		d_dx = { d_dx.x * f + d.x * fx, d_dx.y * f + d.y * fx, d_dx.z * f + d.z * fx };
		d_dz = { d_dz.x * f + d.x * fz, d_dz.y * f + d.y * fz, d_dz.z * f + d.z * fz };
		d = { d.x * f, d.y * f, d.z * f };
	}
}

WaterMotion WaveField::below(double x, double z, double depth) const {
	WaterMotion out;
	for (const CascadeField &c : cascades) {
		const WaterMotion s = c.below(x, z, depth);
		out.head += s.head;
		out.rise += s.rise;
	}
	double fx, fz;
	const double f = shore.factor(x, z, fx, fz);
	return { out.head * f, out.rise * f };
}

double WaveField::height(double x, double z, int iterations, double *residual) const {
	double ox = 0.0, oz = 0.0;
	return height_warm(x, z, ox, oz, iterations, residual);
}

double WaveField::height_warm(double x, double z, double &offset_x, double &offset_z, int iterations, double *residual) const {
	// Solve F(q) = q + D_xz(q) - (x, z) = 0. Newton on the interpolant converges quadratically
	// where the surface is not folding; where the Jacobian det(I + dD) is near zero (steep,
	// nearly breaking crests) take a plain fixed-point step instead. Steps are clamped and the
	// best iterate is kept, so the result is always the closest point found. Fixed iteration
	// count and evaluation order keep it deterministic.
	constexpr double min_det = 0.05;
	constexpr double max_step = 2.0; // m
	double qx = x - offset_x, qz = z - offset_z;
	double best_r = 1e300, best_h = 0.0, best_ox = offset_x, best_oz = offset_z;
	for (int i = 0;; ++i) {
		Vec3d d, d_dx, d_dz;
		displacement_with_gradient(qx, qz, d, d_dx, d_dz);
		const double rx = qx + d.x - x;
		const double rz = qz + d.z - z;
		const double r = std::hypot(rx, rz);
		if (r < best_r) {
			best_r = r;
			best_h = d.y;
			best_ox = d.x;
			best_oz = d.z;
		}
		if (i == iterations || r < 1e-9) {
			break;
		}
		const double a = 1.0 + d_dx.x, b = d_dz.x;
		const double c = d_dx.z, e = 1.0 + d_dz.z;
		const double det = a * e - b * c;
		double sx, sz;
		if (det > min_det) {
			sx = (e * rx - b * rz) / det;
			sz = (-c * rx + a * rz) / det;
		} else {
			sx = rx;
			sz = rz;
		}
		const double len = std::hypot(sx, sz);
		if (len > max_step) {
			sx *= max_step / len;
			sz *= max_step / len;
		}
		qx -= sx;
		qz -= sz;
	}
	offset_x = best_ox;
	offset_z = best_oz;
	if (residual) {
		*residual = best_r;
	}
	return best_h;
}

} // namespace marisim::ocean
