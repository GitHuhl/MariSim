// Sky (native/src/sky): sun position against closed forms; with the Prague sky model dataset
// (path in argv[1] or MARISIM_SKY_DATASET), physical sanity of the baked sky: noon illuminance,
// blue zenith, red low sun, symmetry about the sun's azimuth, night, bit-identical bakes.
#include "sky/sky.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace marisim::sky;

namespace {

int failures = 0;

void check(bool ok, const char *what, double value = 0.0, double limit = 0.0) {
	std::printf("%s %-62s value=%.4g limit=%.4g\n", ok ? "PASS" : "FAIL", what, value, limit);
	if (!ok) {
		++failures;
	}
}

constexpr double DEG = M_PI / 180.0;

void test_sun_position() {
	double e, a;
	sun_position(50.0, 172.0, 12.0, e, a); // June solstice, solar noon, 50 N
	check(std::fabs(e / DEG - (90.0 - 50.0 + 23.44)) < 0.3, "solstice noon at 50 N: elevation 63.4 deg", e / DEG, 63.44);
	check(std::fabs(a / DEG - 180.0) < 0.01, "noon sun due south (north hemisphere)", a / DEG, 180.0);
	sun_position(0.0, 80.0, 12.0, e, a); // ~equinox at the equator
	check(e / DEG > 88.5, "equinox noon at the equator: overhead", e / DEG, 88.5);
	sun_position(50.0, 172.0, 9.0, e, a);
	const double morning = a;
	check(a / DEG > 45.0 && a / DEG < 135.0, "9 h solar: sun in the east-south-east", a / DEG);
	sun_position(50.0, 172.0, 15.0, e, a);
	check(std::fabs((a / DEG) - (360.0 - morning / DEG)) < 1e-6, "afternoon mirrors the morning about south", a / DEG, 360.0 - morning / DEG);
	sun_position(-35.0, 355.0, 12.0, e, a);
	check(std::fabs(a / DEG) < 0.01 || std::fabs(a / DEG - 360.0) < 0.01, "southern summer noon: sun due north", a / DEG);
	sun_position(50.0, 355.0, 0.0, e, a);
	check(e < 0.0, "midnight in winter: below the horizon", e / DEG);
}

void test_model(const char *path) {
	Sky sky;
	std::string error;
	const auto t0 = std::chrono::steady_clock::now();
	const bool ok = sky.load(path, error);
	const double load_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	check(ok, "dataset loads", load_s);
	if (!ok) {
		std::printf("  %s\n", error.c_str());
		return;
	}
	const Available av = sky.available();
	std::printf("  dataset: visibility %.1f-%.1f km, albedo %.2f-%.2f, elevation %.1f-%.1f deg, %d channels from %.0f nm by %.0f nm\n",
			av.visibility_min, av.visibility_max, av.albedo_min, av.albedo_max, av.elevation_min / DEG, av.elevation_max / DEG, av.channels,
			av.channel_start, av.channel_width);
	Sky unloaded;
	check(!unloaded.load("/nonexistent/sky.dat", error) && !error.empty(), "missing dataset: error, no crash");

	Conditions noon;
	noon.sun_elevation = 60.0 * DEG;
	noon.sun_azimuth = 180.0 * DEG;
	const auto t1 = std::chrono::steady_clock::now();
	const Bake b = sky.bake(noon, 512);
	const double bake_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
	check(b.width == 512 && b.height == 256 && b.rgb.size() == size_t(512) * 256 * 3, "bake 512 x 256", bake_s);
	std::printf("  bake 512 x 256: %.3f s\n", bake_s);
	const double sun_lux = 683.0 * b.sun_irradiance.luminance() * std::sin(noon.sun_elevation);
	const double sky_lux = 683.0 * b.sky_irradiance.luminance();
	std::printf("  noon (60 deg): sun %.0f lux on the ground, sky %.0f lux, zenith %.0f cd/m2 (%.3f %.3f %.3f), horizon %.0f cd/m2\n", sun_lux,
			sky_lux, 683.0 * b.zenith.luminance(), b.zenith.r, b.zenith.g, b.zenith.b, 683.0 * b.horizon.luminance());
	check(sun_lux > 60000.0 && sun_lux < 115000.0, "noon direct sun 60-115 klux", sun_lux);
	check(sky_lux > 8000.0 && sky_lux < 40000.0, "noon diffuse sky 8-40 klux", sky_lux);
	check(b.zenith.b > b.zenith.g && b.zenith.g > b.zenith.r, "noon zenith is blue", b.zenith.b / std::max(1e-9, b.zenith.r));
	check(b.horizon.luminance() > b.zenith.luminance(), "horizon brighter than zenith", b.horizon.luminance() / b.zenith.luminance());

	// Symmetric about the sun's azimuth (south): 60 degrees either side, 20 degrees up.
	const double el = 20.0 * DEG;
	auto dir = [&](double compass, double &x, double &y, double &z) {
		x = std::sin(compass) * std::cos(el);
		y = std::sin(el);
		z = -std::cos(compass) * std::cos(el); // north = -z
	};
	double x1, y1, z1, x2, y2, z2;
	dir(120.0 * DEG, x1, y1, z1);
	dir(240.0 * DEG, x2, y2, z2);
	const Rgb l1 = sky.radiance(noon, x1, y1, z1), l2 = sky.radiance(noon, x2, y2, z2);
	check(std::fabs(l1.luminance() - l2.luminance()) < 1e-6 * l1.luminance(), "symmetric about the sun's azimuth",
			std::fabs(l1.luminance() - l2.luminance()) / l1.luminance(), 1e-6);
	// Brighter toward the sun than away from it (aureole), same elevation.
	double xs, ys, zs, xa, ya, za;
	dir(180.0 * DEG, xs, ys, zs);
	dir(0.0, xa, ya, za);
	check(sky.radiance(noon, xs, ys, zs).luminance() > sky.radiance(noon, xa, ya, za).luminance(), "brighter toward the sun");

	Conditions low = noon;
	low.sun_elevation = 2.0 * DEG;
	const Bake s = sky.bake(low, 128);
	check(s.sun_radiance.r > 1.5 * s.sun_radiance.b, "low sun is red", s.sun_radiance.r / std::max(1e-12, s.sun_radiance.b), 1.5);
	check(s.sun_irradiance.luminance() < 0.3 * b.sun_irradiance.luminance(), "low sun much dimmer",
			s.sun_irradiance.luminance() / b.sun_irradiance.luminance(), 0.3);

	for (double e : { 30.0, 10.0, 5.0, 2.0, 0.5 }) {
		Conditions c = noon;
		c.sun_elevation = e * DEG;
		const Bake k = sky.bake(c, 32);
		const double m = std::max({ k.sun_radiance.r, k.sun_radiance.g, k.sun_radiance.b, 1e-30 });
		std::printf("  sun at %4.1f deg: %.0f lux, colour %.3f %.3f %.3f; sky %.0f lux, horizon %.0f cd/m2\n", e,
				683.0 * k.sun_irradiance.luminance() * std::sin(c.sun_elevation), k.sun_radiance.r / m, k.sun_radiance.g / m, k.sun_radiance.b / m,
				683.0 * k.sky_irradiance.luminance(), 683.0 * k.horizon.luminance());
	}
	Conditions night = noon;
	night.sun_elevation = -12.0 * DEG;
	const Bake n = sky.bake(night, 64);
	check(683.0 * n.zenith.luminance() < 0.05 && n.sun_irradiance.luminance() == 0.0, "nautical night: dark, no sun",
			683.0 * n.zenith.luminance(), 0.05);
	Conditions dusk = noon;
	dusk.sun_elevation = -5.0 * DEG; // just below the dataset's range: fading, not cut off
	const Bake d = sky.bake(dusk, 64);
	check(d.zenith.luminance() > n.zenith.luminance() && d.zenith.luminance() < s.zenith.luminance(), "dusk between sunset and night");

	const Bake b2 = sky.bake(noon, 512, 3);
	check(b2.rgb == b.rgb, "bit-identical bakes (any thread count)");
	bool finite = true;
	for (float v : b.rgb) {
		finite = finite && std::isfinite(v) && v >= 0.0f;
	}
	check(finite, "every texel finite and non-negative");
}

} // namespace

int main(int argc, char **argv) {
	test_sun_position();
	const char *path = argc > 1 ? argv[1] : std::getenv("MARISIM_SKY_DATASET");
	if (path != nullptr && path[0] != '\0') {
		test_model(path);
	} else {
		check(false, "dataset path given (argv[1] or MARISIM_SKY_DATASET)");
	}
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
