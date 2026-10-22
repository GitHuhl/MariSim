#pragma once

#include "sky/sky.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

// The Prague sky model (sky/sky.h) for Godot: load the dataset once, then bake the sky for a sun
// position and air clarity into an HDR equirectangular Image (Godot panorama layout) plus the
// sun and sky colours lighting needs. bake() may run on a worker thread (the loaded model is
// read-only); don't call load() while a bake is running.
//
//   var sky := PragueSky.new()
//   if sky.load(path):
//       var b := sky.bake(30.0, 135.0, 59.4, 0.1, 512)   # elevation, compass azimuth (deg), km, albedo
//       b.image                     # Image FORMAT_RGBF, radiance (W m^-2 sr^-1, CIE-weighted)
//       b.sun_radiance, b.sun_irradiance, b.sky_irradiance, b.horizon, b.zenith   # linear Colors
//   PragueSky.sun_position(50.0, 172.0, 12.0)   # -> Vector2(elevation, compass azimuth) in degrees
//   var st := PragueSky.sky_state(PragueSky.julian_day(2026, 6, 21.5), 50.0, -20.0)   # sun, moon, stars
class PragueSky : public godot::RefCounted {
	GDCLASS(PragueSky, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	bool load(const godot::String &path);
	bool is_loaded() const;
	godot::String get_error() const;
	godot::Dictionary get_available() const;
	// moon: {elevation, azimuth (deg), phase_angle (deg), distance (km)} from sky_state(), or {}.
	godot::Dictionary bake(double sun_elevation_deg, double sun_azimuth_deg, double visibility_km, double albedo, int width,
			const godot::Dictionary &moon) const;
	static godot::Vector2 sun_position(double latitude_deg, double day_of_year, double solar_hour);
	// Astronomy (sky/astro.h): Julian day (UT) of a calendar date; Sun, Moon and the star
	// rotation for a UT Julian day and a place. Degrees; azimuths are compass bearings.
	static double julian_day(int year, int month, double day);
	static godot::Dictionary sky_state(double jd_ut, double latitude_deg, double longitude_deg);
	// Star map (sky/stars.h) from a flat array of (ra_deg, dec_deg, v_mag, temperature_K), values
	// multiplied by `scale` (keeps faint stars out of half-float underflow).
	static godot::Ref<godot::Image> build_star_map(const godot::PackedFloat32Array &stars, int width, double scale);

private:
	marisim::sky::Sky sky;
	godot::String error;
};
