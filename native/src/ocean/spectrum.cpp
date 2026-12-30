#include "spectrum.h"

#include <algorithm>
#include <cmath>

namespace marisim::ocean {

namespace {

constexpr double PI = 3.141592653589793;
constexpr int HASH_CENTRE = 512; // k = 0 in a 1024 map; must match spectrum_compute.glsl

// Each function below mirrors the GLSL function of the same name in spectrum_compute.glsl.

double longuet_higgins_normalization(double s) {
	const double a = std::sqrt(s);
	return (s < 0.4) ? (0.5 / PI) + s * (0.220636 + s * (-0.109 + s * 0.090))
					 : (1.0 / std::sqrt(PI)) * (a * 0.5 + (1.0 / a) * 0.0625);
}

double longuet_higgins_function(double s, double theta) {
	return longuet_higgins_normalization(s) * std::pow(std::abs(std::cos(theta * 0.5)), 2.0 * s);
}

double hasselmann_directional_spread(const SpectrumInputs &in, double w, double w_p, double theta) {
	const double p = w / w_p;
	const double s = (w <= w_p) ? 6.97 * std::pow(std::abs(p), 4.06)
								: 9.77 * std::pow(std::abs(p), -2.33 - 1.45 * (double(in.wind_speed) * w_p / G - 1.17));
	const double s_xi = 16.0 * std::tanh(w_p / w) * double(in.swell) * double(in.swell);
	return longuet_higgins_function(s + s_xi, theta - double(in.angle));
}

double tma_spectrum(const SpectrumInputs &in, double w, double w_p, double alpha) {
	const double beta = 1.25;
	const double gamma = 3.3;

	const double sigma = (w <= w_p) ? 0.07 : 0.09;
	const double r = std::exp(-(w - w_p) * (w - w_p) / (2.0 * sigma * sigma * w_p * w_p));
	const double jonswap = (alpha * G * G) / std::pow(w, 5) * std::exp(-beta * std::pow(w_p / w, 4)) * std::pow(gamma, r);

	const double w_h = std::min(w * std::sqrt(double(in.depth) / G), 2.0);
	const double kitaigorodskii = (w_h <= 1.0) ? 0.5 * w_h * w_h : 1.0 - 0.5 * (2.0 - w_h) * (2.0 - w_h);
	return jonswap * kitaigorodskii;
}

} // namespace

double jonswap_alpha(double wind_speed, double fetch_length_m) {
	return 0.076 * std::pow(wind_speed * wind_speed / (fetch_length_m * G), 0.22);
}

double jonswap_peak_angular_frequency(double wind_speed, double fetch_length_m) {
	return 22.0 * std::pow(G * G / (wind_speed * fetch_length_m), 1.0 / 3.0);
}

SpectrumInputs make_spectrum_inputs(const CascadeParams &p) {
	// Same expressions as WaveGenerator._update() (GDScript doubles), then narrowed to the
	// 32-bit floats the push constant carries.
	const double fetch_m = p.fetch_length_km * 1e3;
	SpectrumInputs in;
	in.seed_x = p.seed_x;
	in.seed_y = p.seed_y;
	in.tile_length_x = float(p.tile_length_x);
	in.tile_length_y = float(p.tile_length_y);
	in.alpha = float(jonswap_alpha(p.wind_speed, fetch_m));
	in.peak_omega = float(jonswap_peak_angular_frequency(p.wind_speed, fetch_m));
	in.wind_speed = float(p.wind_speed);
	in.angle = float(p.wind_direction_deg * (PI / 180.0));
	in.depth = float(p.depth);
	in.swell = float(p.swell);
	in.detail = float(p.detail);
	in.spread = float(p.spread);
	return in;
}

void hash_uniform(uint32_t x, uint32_t y, float &u0, float &u1) {
	// Source: https://www.shadertoy.com/view/Xt3cDn (as in spectrum_compute.glsl)
	uint32_t h32 = y + 374761393U + x * 3266489917U;
	h32 = 2246822519U * (h32 ^ (h32 >> 15));
	h32 = 3266489917U * (h32 ^ (h32 >> 13));
	const uint32_t n = h32 ^ (h32 >> 16);
	const uint32_t r0 = n;
	const uint32_t r1 = n * 48271U;
	const float denom = float(0x7FFFFFFF);
	u0 = float((r0 >> 1) & 0x7FFFFFFFU) / denom;
	u1 = float((r1 >> 1) & 0x7FFFFFFFU) / denom;
}

Complex spectrum_amplitude(const SpectrumInputs &in, int ix, int iy, int map_size) {
	const double dk_x = 2.0 * PI / double(in.tile_length_x);
	const double dk_y = 2.0 * PI / double(in.tile_length_y);
	const double kx = (ix - map_size * 0.5) * dk_x;
	const double ky = (iy - map_size * 0.5) * dk_y;
	const double k = std::sqrt(kx * kx + ky * ky) + 1e-6;
	const double theta = std::atan2(kx, ky); // GLSL atan(k_vec.x, k_vec.y)

	// dispersion_relation()
	const double a = k * double(in.depth);
	const double b = std::tanh(a);
	const double w = std::sqrt(G * k * b);
	const double dw = 0.5 * G * (b + a * (1.0 - b * b)) / w;

	const double w_norm = dw / k * dk_x * dk_y;
	const double s = tma_spectrum(in, w, double(in.peak_omega), double(in.alpha));
	const double spread = double(in.spread);
	const double detail = double(in.detail);
	const double d = ((0.5 / PI) * spread + hasselmann_directional_spread(in, w, double(in.peak_omega), theta) * (1.0 - spread)) * std::exp(-(1.0 - detail) * (1.0 - detail) * k * k);

	// gaussian(hash(uvec2(id - map_size/2 + HASH_CENTRE + seed))): keyed by the wave vector, not
	// the texel, so every map size has the same waves. ivec2 -> uvec2 wraps like two's complement.
	const int hx = ix - map_size / 2 + HASH_CENTRE, hy = iy - map_size / 2 + HASH_CENTRE;
	float u0, u1;
	hash_uniform(uint32_t(int32_t(hx + in.seed_x)), uint32_t(int32_t(hy + in.seed_y)), u0, u1);
	// The hash can return exactly 0 (2 in 2^32 per texel); the shader then produces inf. Keep
	// physics finite instead: substitute the smallest nonzero value the hash can produce.
	const double r = std::sqrt(-2.0 * std::log(u0 > 0.0f ? double(u0) : 1.0 / 2147483648.0));
	const double phi = 2.0 * PI * double(u1);
	const double amp = std::sqrt(2.0 * s * d * w_norm);
	return Complex(r * std::cos(phi) * amp, r * std::sin(phi) * amp);
}

SpectrumTexel spectrum_texel(const SpectrumInputs &in, int ix, int iy, int map_size) {
	const int mx = (map_size - ix) % map_size; // ivec2(mod(-id0, dims))
	const int my = (map_size - iy) % map_size;
	return { spectrum_amplitude(in, ix, iy, map_size), std::conj(spectrum_amplitude(in, mx, my, map_size)) };
}

} // namespace marisim::ocean
