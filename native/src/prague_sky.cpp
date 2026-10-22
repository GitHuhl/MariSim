#include "prague_sky.h"

#include "sky/astro.h"
#include "sky/stars.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include <cmath>
#include <cstring>

using namespace godot;
namespace sk = marisim::sky;

namespace {

Color to_color(const sk::Rgb &c) {
	return Color(float(std::max(0.0, c.r)), float(std::max(0.0, c.g)), float(std::max(0.0, c.b)));
}

constexpr double DEG = M_PI / 180.0;

} // namespace

void PragueSky::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load", "path"), &PragueSky::load);
	ClassDB::bind_method(D_METHOD("is_loaded"), &PragueSky::is_loaded);
	ClassDB::bind_method(D_METHOD("get_error"), &PragueSky::get_error);
	ClassDB::bind_method(D_METHOD("get_available"), &PragueSky::get_available);
	ClassDB::bind_method(D_METHOD("bake", "sun_elevation_deg", "sun_azimuth_deg", "visibility_km", "albedo", "width", "moon"), &PragueSky::bake,
			DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PragueSky", D_METHOD("julian_day", "year", "month", "day"), &PragueSky::julian_day);
	ClassDB::bind_static_method("PragueSky", D_METHOD("sky_state", "jd_ut", "latitude_deg", "longitude_deg"), &PragueSky::sky_state);
	ClassDB::bind_static_method("PragueSky", D_METHOD("build_star_map", "stars", "width", "scale"), &PragueSky::build_star_map, DEFVAL(1.0));
	ClassDB::bind_static_method("PragueSky", D_METHOD("sun_position", "latitude_deg", "day_of_year", "solar_hour"), &PragueSky::sun_position);
}

bool PragueSky::load(const String &path) {
	std::string e;
	const bool ok = sky.load(path.utf8().get_data(), e);
	error = ok ? String() : String::utf8(e.c_str());
	return ok;
}

bool PragueSky::is_loaded() const {
	return sky.loaded();
}

String PragueSky::get_error() const {
	return error;
}

Dictionary PragueSky::get_available() const {
	Dictionary d;
	if (!sky.loaded()) {
		return d;
	}
	const sk::Available a = sky.available();
	d["visibility_min"] = a.visibility_min;
	d["visibility_max"] = a.visibility_max;
	d["albedo_min"] = a.albedo_min;
	d["albedo_max"] = a.albedo_max;
	d["elevation_min"] = a.elevation_min / DEG;
	d["elevation_max"] = a.elevation_max / DEG;
	d["channels"] = a.channels;
	return d;
}

Dictionary PragueSky::bake(double sun_elevation_deg, double sun_azimuth_deg, double visibility_km, double albedo, int width,
		const Dictionary &moon) const {
	Dictionary d;
	ERR_FAIL_COND_V_MSG(!sky.loaded(), d, "PragueSky: no dataset loaded.");
	ERR_FAIL_COND_V_MSG(width < 8 || width > 4096, d, "PragueSky: width must be 8..4096.");
	sk::Conditions c;
	c.sun_elevation = sun_elevation_deg * DEG;
	c.sun_azimuth = sun_azimuth_deg * DEG;
	c.visibility = visibility_km;
	c.albedo = albedo;
	if (!moon.is_empty()) {
		c.moon_elevation = double(moon.get("elevation", -90.0)) * DEG;
		c.moon_azimuth = double(moon.get("azimuth", 0.0)) * DEG;
		c.moon_phase_angle = double(moon.get("phase_angle", 180.0)) * DEG;
		c.moon_distance = double(moon.get("distance", 384400.0));
	}
	const sk::Bake b = sky.bake(c, width);
	PackedByteArray bytes;
	bytes.resize(int64_t(b.rgb.size() * sizeof(float)));
	std::memcpy(bytes.ptrw(), b.rgb.data(), b.rgb.size() * sizeof(float));
	d["image"] = Image::create_from_data(b.width, b.height, false, Image::FORMAT_RGBF, bytes);
	d["sun_radiance"] = to_color(b.sun_radiance);
	d["sun_irradiance"] = to_color(b.sun_irradiance);
	d["sky_irradiance"] = to_color(b.sky_irradiance);
	d["horizon"] = to_color(b.horizon);
	d["zenith"] = to_color(b.zenith);
	d["moon_irradiance"] = to_color(b.moon_irradiance);
	d["moon_radiance"] = to_color(b.moon_radiance);
	d["moon_angular_radius"] = b.moon_angular_radius;
	d["sun_elevation"] = sun_elevation_deg;
	d["sun_azimuth"] = sun_azimuth_deg;
	return d;
}

Vector2 PragueSky::sun_position(double latitude_deg, double day_of_year, double solar_hour) {
	double e = 0.0, a = 0.0;
	sk::sun_position(latitude_deg, day_of_year, solar_hour, e, a);
	return Vector2(float(e / DEG), float(a / DEG));
}

double PragueSky::julian_day(int year, int month, double day) {
	return sk::julian_day(year, month, day);
}

Dictionary PragueSky::sky_state(double jd_ut, double latitude_deg, double longitude_deg) {
	const sk::SkyState s = sk::sky_state(jd_ut, latitude_deg * DEG, longitude_deg * DEG);
	Dictionary d;
	d["sun_elevation"] = s.sun.elevation / DEG;
	d["sun_azimuth"] = s.sun.azimuth / DEG;
	d["moon_elevation"] = s.moon.elevation / DEG;
	d["moon_azimuth"] = s.moon.azimuth / DEG;
	d["moon_distance"] = s.moon_distance;
	d["moon_phase_angle"] = s.moon_phase_angle / DEG;
	d["moon_illuminated"] = s.moon_illuminated;
	const auto &m = s.j2000_to_world;
	// Basis columns are the images of the J2000 axes.
	d["star_basis"] = Basis(Vector3(float(m[0][0]), float(m[1][0]), float(m[2][0])), Vector3(float(m[0][1]), float(m[1][1]), float(m[2][1])),
			Vector3(float(m[0][2]), float(m[1][2]), float(m[2][2])));
	return d;
}

Ref<Image> PragueSky::build_star_map(const PackedFloat32Array &stars, int width, double scale) {
	ERR_FAIL_COND_V_MSG(width < 64 || width > 8192, Ref<Image>(), "PragueSky: star map width must be 64..8192.");
	std::vector<sk::Star> list;
	for (int64_t i = 0; i + 3 < stars.size(); i += 4) {
		list.push_back({ stars[i] * DEG, stars[i + 1] * DEG, stars[i + 2], stars[i + 3] });
	}
	std::vector<float> map = sk::star_map(list, width);
	for (float &v : map) {
		v = float(v * scale);
	}
	PackedByteArray bytes;
	bytes.resize(int64_t(map.size() * sizeof(float)));
	std::memcpy(bytes.ptrw(), map.data(), map.size() * sizeof(float));
	return Image::create_from_data(width, width / 2, false, Image::FORMAT_RGBF, bytes);
}
