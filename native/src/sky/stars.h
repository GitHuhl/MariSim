#pragma once
// Stars for the sky: catalogue entries (J2000 RA/Dec, V magnitude, colour temperature) splatted
// into an equirectangular HDR map in the J2000 equatorial frame (u = RA / 2pi, v = (pi/2 - Dec) /
// pi; the sky shader rotates the view into this frame, precession included: astro.h). Each star
// is a small Gaussian whose integral over solid angle is exactly its irradiance above the air
// (V magnitude -> lux -> CIE Y W/m^2) in its blackbody colour; extinction is applied when drawn.
// Pure C++, deterministic.

#include "sky.h"

#include <vector>

namespace marisim::sky {

struct Star {
	double ra = 0.0, dec = 0.0; // rad, J2000
	double vmag = 6.0;
	double temperature = 6000.0; // K
};

// Linear sRGB of a blackbody at `temperature` (K), normalised to Y = 1.
Rgb blackbody_rgb(double temperature);
// CIE Y irradiance (W/m^2) of a source of V magnitude `vmag` above the air.
double star_irradiance(double vmag);
// width x width/2 x 3 floats, row 0 = north celestial pole.
std::vector<float> star_map(const std::vector<Star> &stars, int width);
// Correlated colour temperature (K, McCamy) of a linear sRGB colour.
double cct(const Rgb &c);

} // namespace marisim::sky
