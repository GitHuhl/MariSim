#pragma once
// Sky: the Prague sky model (Wilkie et al., "A fitted radiance and attenuation model for
// realistic atmospheres", SIGGRAPH 2021; Vévoda et al. 2022; reference implementation in
// native/thirdparty/pragueskymodel, Apache-2.0) evaluated spectrally and integrated against the
// CIE 1931 observer into linear sRGB (Rec. 709 primaries, D65 white), for rendering.
//
//  - bake(): sky radiance (without the sun disc) over the sphere as an equirectangular map in
//    Godot's panorama layout (u = atan2(x, z) / 2pi, v = acos(y) / pi; world x east, y up, z
//    south), plus what lighting needs: the sun disc's radiance after the atmosphere, the sun's
//    irradiance on a surface facing it, the sky's irradiance on a horizontal surface, horizon
//    and zenith colours. Rows below the horizon hold the sea/ground seen from above (albedo x
//    irradiance / pi), blended over half a degree at the horizon.
//  - Units: radiance in W m^-2 sr^-1 weighted by the CIE curves, i.e. Y x 683 is luminance in
//    cd/m^2. The renderer applies its own exposure.
//  - Below the model's lowest solar elevation (-4.2 degrees) the sky is evaluated there and fades
//    out (e-fold per 1.5 degrees, so nautical dusk at -12 degrees is ~0.02 cd/m^2); a faint
//    moonless night sky stays.
//  - Pure C++; the model is the only part compiled with exceptions, and none leave sky.cpp.
//    Deterministic: every texel is independent, threads only split the rows.

#include <cmath>
#include <memory>
#include <string>
#include <vector>

class PragueSkyModel;

namespace marisim::sky {

struct Rgb {
	double r = 0.0, g = 0.0, b = 0.0;
	double luminance() const { return 0.2126 * r + 0.7152 * g + 0.0722 * b; }
};

struct Conditions {
	double sun_elevation = 0.5; // rad above the horizon
	double sun_azimuth = 0.0; // rad, compass bearing (from north, clockwise)
	double visibility = 59.4; // km, ground-level meteorological range (dataset: 20..131.8)
	double albedo = 0.1; // ground (sea) albedo, 0..1
	// The Moon (astro.h sky_state); elevation -pi/2: no Moon.
	double moon_elevation = -M_PI / 2.0; // rad, apparent
	double moon_azimuth = 0.0; // rad, compass
	double moon_phase_angle = M_PI; // rad, Sun-Moon-observer (0 full)
	double moon_distance = 384400.0; // km
};

struct Bake {
	int width = 0, height = 0;
	std::vector<float> rgb; // width x height x 3, row 0 = zenith
	Rgb sun_radiance; // at the disc centre
	Rgb sun_irradiance; // on a surface facing the sun
	Rgb sky_irradiance; // on a horizontal surface, sky only
	Rgb horizon; // mean sky radiance 0-3 degrees above the horizon
	Rgb zenith;
	double sun_elevation = 0.0; // as baked (rad)
	// Moonlight: irradiance on a surface facing the Moon (after the atmosphere), and the
	// radiance scale of the disc for Lommel-Seeliger shading mu0 / (mu0 + mu) (the shaded disc
	// integrates to the irradiance above the air).
	Rgb moon_irradiance;
	Rgb moon_radiance;
	double moon_angular_radius = 0.0; // rad
};

struct Available {
	double visibility_min = 0.0, visibility_max = 0.0;
	double albedo_min = 0.0, albedo_max = 0.0;
	double elevation_min = 0.0, elevation_max = 0.0; // rad
	int channels = 0;
	double channel_start = 0.0, channel_width = 0.0; // nm
};

class Sky {
public:
	Sky();
	~Sky();
	Sky(const Sky &) = delete;
	Sky &operator=(const Sky &) = delete;

	// Load a dataset (.dat; e.g. PragueSkyModelGround.dat, 103 MB). On failure returns false and
	// sets `error`; the sky stays unloaded.
	bool load(const std::string &path, std::string &error);
	bool loaded() const { return model != nullptr; }
	Available available() const { return avail; }

	// Equirectangular bake, width x width/2 texels. threads <= 0: hardware concurrency.
	Bake bake(const Conditions &c, int width, int threads = 0) const;

	// Sky radiance (no sun disc) toward a world direction (x east, y up, z south; any length).
	Rgb radiance(const Conditions &c, double dx, double dy, double dz) const;

private:
	std::unique_ptr<PragueSkyModel> model;
	Available avail;
	std::vector<Rgb> channel_rgb; // linear sRGB of unit radiance in each dataset channel
	double night_fade(double elevation) const;
	Rgb sun_disc(const Conditions &c) const;
	Rgb source_sky(double elevation, double azimuth, const Conditions &c, double x, double y, double z, const double *scale) const;
	bool moonlit(const Conditions &c) const;
	double moon_toa_illuminance(const Conditions &c) const;
	std::vector<double> moon_channel_scale(const Conditions &c) const;
	std::vector<double> solar_toa; // Sun above the air on the CIE grid
	double moon_y_per_unit = 0.0; // CIE Y of solar_toa x moon reflectance
public:
	// Moonlight on a surface facing the Moon, after the atmosphere (linear sRGB, CIE-weighted).
	Rgb moon_light(const Conditions &c) const;
	// Visual illuminance of the Moon above the air (lux) for its phase and distance.
	double moon_illuminance_above_air(const Conditions &c) const { return moon_toa_illuminance(c); }
};

// Sun position for a latitude (degrees, + north), day of the year (1 = 1 January, fractional
// allowed) and local solar time (hours, 12 = solar noon). Declination and equation-of-time
// free (solar time) formulas, good to a few tenths of a degree. Returns elevation (rad above
// the horizon) and compass azimuth (rad from north, clockwise).
void sun_position(double latitude_deg, double day_of_year, double solar_hour, double &elevation, double &azimuth);

} // namespace marisim::sky
