#include "stars.h"

#include "cie.h"

#include <algorithm>
#include <cmath>

namespace marisim::sky {

namespace {

constexpr double LUX_MAG0 = 2.54e-6; // V = 0 above the air, lux
constexpr double SIGMA = 0.5; // texels (at the equator): ~0.05 deg, about a screen pixel at 1080p

} // namespace

Rgb blackbody_rgb(double temperature) {
	const double t = std::clamp(temperature, 1000.0, 40000.0);
	double x = 0.0, y = 0.0, z = 0.0;
	for (int k = 0; k < CIE_COUNT; ++k) {
		const double l = (CIE_START + k * CIE_STEP) * 1e-9;
		const double b = 1.0 / (std::pow(l, 5.0) * (std::exp(1.438777e-2 / (l * t)) - 1.0)); // Planck, unscaled
		x += CIE_XYZ[k][0] * b;
		y += CIE_XYZ[k][1] * b;
		z += CIE_XYZ[k][2] * b;
	}
	x /= y;
	z /= y;
	Rgb c{ 3.2404542 * x - 1.5371385 - 0.4985314 * z, -0.9692660 * x + 1.8760108 + 0.0415560 * z, 0.0556434 * x - 0.2040259 + 1.0572252 * z };
	c.r = std::max(0.0, c.r);
	c.g = std::max(0.0, c.g);
	c.b = std::max(0.0, c.b);
	const double l = c.luminance();
	return { c.r / l, c.g / l, c.b / l };
}

double star_irradiance(double vmag) {
	return LUX_MAG0 * std::pow(10.0, -0.4 * vmag) / 683.0;
}

double cct(const Rgb &c) {
	const double x = 0.4124564 * c.r + 0.3575761 * c.g + 0.1804375 * c.b;
	const double y = 0.2126729 * c.r + 0.7151522 * c.g + 0.0721750 * c.b;
	const double z = 0.0193339 * c.r + 0.1191920 * c.g + 0.9503041 * c.b;
	const double s = x + y + z;
	if (s <= 0.0) {
		return 0.0;
	}
	const double n = (x / s - 0.3320) / (0.1858 - y / s);
	return 449.0 * n * n * n + 3525.0 * n * n + 6823.3 * n + 5520.33;
}

std::vector<float> star_map(const std::vector<Star> &stars, int width) {
	const int w = width, h = width / 2;
	std::vector<float> map(size_t(w) * h * 3, 0.0f);
	const double du = 2.0 * M_PI / w, dv = M_PI / h; // rad per texel
	std::vector<double> weights;
	for (const Star &s : stars) {
		const double e = star_irradiance(s.vmag);
		const Rgb col = blackbody_rgb(s.temperature);
		double ra = std::fmod(s.ra, 2.0 * M_PI);
		if (ra < 0.0) {
			ra += 2.0 * M_PI;
		}
		const double fu = ra / du - 0.5, fv = (M_PI / 2.0 - s.dec) / dv - 0.5;
		const double cd = std::max(std::cos(s.dec), 0.02);
		const int ru = std::min(w / 2, int(std::ceil(3.0 * SIGMA / cd))), rv = int(std::ceil(3.0 * SIGMA));
		const int iu = int(std::floor(fu)), iv = int(std::floor(fv));
		// Gaussian in angle (the u spacing shrinks by cos(dec)), normalised over the footprint.
		weights.clear();
		double total = 0.0;
		for (int j = iv - rv; j <= iv + rv + 1; ++j) {
			for (int i = iu - ru; i <= iu + ru + 1; ++i) {
				const double a = (i - fu) * cd, b = j - fv;
				const double g = (j < 0 || j >= h) ? 0.0 : std::exp(-(a * a + b * b) / (2.0 * SIGMA * SIGMA));
				weights.push_back(g);
				total += g;
			}
		}
		if (total <= 0.0) {
			continue;
		}
		size_t k = 0;
		for (int j = iv - rv; j <= iv + rv + 1; ++j) {
			for (int i = iu - ru; i <= iu + ru + 1; ++i, ++k) {
				if (weights[k] <= 0.0) {
					continue;
				}
				const double theta = (j + 0.5) * dv; // from the pole
				const double omega = du * dv * std::sin(theta); // texel solid angle
				const double l = e * weights[k] / total / omega;
				const int ii = ((i % w) + w) % w;
				float *o = &map[(size_t(j) * w + ii) * 3];
				o[0] += float(l * col.r);
				o[1] += float(l * col.g);
				o[2] += float(l * col.b);
			}
		}
	}
	return map;
}

} // namespace marisim::sky
