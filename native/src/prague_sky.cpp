#include "prague_sky.h"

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
	ClassDB::bind_method(D_METHOD("bake", "sun_elevation_deg", "sun_azimuth_deg", "visibility_km", "albedo", "width"), &PragueSky::bake);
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

Dictionary PragueSky::bake(double sun_elevation_deg, double sun_azimuth_deg, double visibility_km, double albedo, int width) const {
	Dictionary d;
	ERR_FAIL_COND_V_MSG(!sky.loaded(), d, "PragueSky: no dataset loaded.");
	ERR_FAIL_COND_V_MSG(width < 8 || width > 4096, d, "PragueSky: width must be 8..4096.");
	sk::Conditions c;
	c.sun_elevation = sun_elevation_deg * DEG;
	c.sun_azimuth = sun_azimuth_deg * DEG;
	c.visibility = visibility_km;
	c.albedo = albedo;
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
	d["sun_elevation"] = sun_elevation_deg;
	d["sun_azimuth"] = sun_azimuth_deg;
	return d;
}

Vector2 PragueSky::sun_position(double latitude_deg, double day_of_year, double solar_hour) {
	double e = 0.0, a = 0.0;
	sk::sun_position(latitude_deg, day_of_year, solar_hour, e, a);
	return Vector2(float(e / DEG), float(a / DEG));
}
