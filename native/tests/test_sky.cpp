// Sky (native/src/sky): sun position against closed forms; with the Prague sky model dataset
// (path in argv[1] or MARISIM_SKY_DATASET), physical sanity of the baked sky: noon illuminance,
// blue zenith, red low sun, symmetry about the sun's azimuth, night, bit-identical bakes.
// --no-dataset runs only the checks that don't need the dataset.
#include "sky/astro.h"
#include "sky/sky.h"
#include "sky/stars.h"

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

void test_astro() {
	check(std::fabs(julian_day(1957, 10, 4.81) - 2436116.31) < 1e-6, "Julian day (Meeus 7.a)", julian_day(1957, 10, 4.81), 2436116.31);
	check(std::fabs(gmst(2446895.5) / DEG - 197.693195) < 1e-5, "sidereal time (Meeus 12.a)", gmst(2446895.5) / DEG, 197.693195);
	const Equatorial sun = sun_equatorial(2448908.5);
	check(std::fabs(sun.ra / DEG - 198.38083) < 0.01 && std::fabs(sun.dec / DEG + 7.78507) < 0.01, "Sun RA/Dec (Meeus 25.a)", sun.ra / DEG, 198.38083);
	double lon, lat, dist;
	moon_ecliptic(2448724.5, lon, lat, dist);
	check(std::fabs(lon / DEG - 133.167265) < 0.02, "Moon longitude (Meeus 47.a)", lon / DEG, 133.167265);
	check(std::fabs(lat / DEG + 3.229126) < 0.02, "Moon latitude (Meeus 47.a)", lat / DEG, -3.229126);
	check(std::fabs(dist - 368409.7) < 50.0, "Moon distance (Meeus 47.a)", dist, 368409.7);
	const Equatorial moon = moon_equatorial(2448724.5);
	check(std::fabs(moon.ra / DEG - 134.688470) < 0.02 && std::fabs(moon.dec / DEG - 13.768368) < 0.02, "Moon RA/Dec (Meeus 47.a)", moon.ra / DEG, 134.688470);

	// 2025 lunations (UT): full 13 Jan 22:27, new 29 Jan 12:36, first quarter 6 Jan 23:56.
	const double lat50 = 50.0 * DEG;
	SkyState full = sky_state(julian_day(2025, 1, 13.0 + (22.0 + 27.0 / 60.0) / 24.0), lat50, 0.0);
	check(full.moon_phase_angle / DEG < 6.0, "full moon: phase angle < 6 deg", full.moon_phase_angle / DEG, 6.0);
	SkyState fresh = sky_state(julian_day(2025, 1, 29.0 + (12.0 + 36.0 / 60.0) / 24.0), lat50, 0.0);
	check(fresh.moon_illuminated < 0.01, "new moon: < 1 % lit", fresh.moon_illuminated, 0.01);
	SkyState quarter = sky_state(julian_day(2025, 1, 6.0 + (23.0 + 56.0 / 60.0) / 24.0), lat50, 0.0);
	check(std::fabs(quarter.moon_illuminated - 0.5) < 0.03, "first quarter: half lit", quarter.moon_illuminated, 0.5);
	check(full.moon_distance > 350000.0 && full.moon_distance < 410000.0, "Moon distance in range", full.moon_distance);
	// Full moon near midnight in January at 50 N: high in the south.
	SkyState midnight = sky_state(julian_day(2025, 1, 14.0), lat50, 0.0);
	check(midnight.moon.elevation / DEG > 55.0 && std::fabs(midnight.moon.azimuth / DEG - 180.0) < 25.0, "January full moon at midnight high in the south",
			midnight.moon.elevation / DEG);

	// Solstice noon (UT, Greenwich) at 50 N: Sun 63.4 deg up, due south within the equation of time.
	SkyState noon = sky_state(julian_day(2026, 6, 21.5), lat50, 0.0);
	check(std::fabs(noon.sun.elevation / DEG - 63.44) < 0.15 && std::fabs(noon.sun.azimuth / DEG - 180.0) < 2.0, "solstice noon Sun at 50 N",
			noon.sun.elevation / DEG, 63.44);

	// Polaris (J2000 RA 37.9546, Dec 89.2641) stands at the latitude, near north, at any hour.
	for (double h : { 0.0, 6.0, 15.0 }) {
		SkyState st = sky_state(julian_day(2026, 3, 10.0 + h / 24.0), 35.0 * DEG, -20.0 * DEG);
		const double ra = 37.9546 * DEG, dec = 89.2641 * DEG;
		const double v[3] = { std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec) };
		double w[3];
		for (int r = 0; r < 3; ++r) {
			w[r] = st.j2000_to_world[r][0] * v[0] + st.j2000_to_world[r][1] * v[1] + st.j2000_to_world[r][2] * v[2];
		}
		const double el = std::asin(w[1]) / DEG;
		check(std::fabs(el - 35.0) < 0.8 && w[2] < 0.0 && std::fabs(w[0]) < 0.03, "Polaris at the latitude, due north", el, 35.0);
	}
	// The star rotation is a proper rotation.
	const auto &m = noon.j2000_to_world;
	const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
			m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	check(std::fabs(det - 1.0) < 1e-9, "J2000-to-world is a rotation", det, 1.0);
	// Saemundsson takes the geometric altitude: 29' at 0 (34.5' is the apparent-horizon value).
	check(std::fabs(refraction(0.0) / DEG * 60.0 - 29.0) < 1.0, "refraction at geometric 0: 29'", refraction(0.0) / DEG * 60.0, 29.0);
}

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

	// Moonlight: a full Moon 60 degrees up (sun far below), and a first quarter.
	Conditions moon = noon;
	moon.sun_elevation = -30.0 * DEG;
	moon.moon_elevation = 60.0 * DEG;
	moon.moon_azimuth = 180.0 * DEG;
	moon.moon_phase_angle = 0.0;
	const double above = sky.moon_illuminance_above_air(moon);
	const Rgb ml = sky.moon_light(moon);
	const double moon_lux = 683.0 * ml.luminance();
	const Rgb sun_ground = b.sun_irradiance;
	std::printf("  full moon: %.3f lux above the air, %.3f lux at 60 deg; CCT moon %.0f K, sun at 60 deg %.0f K\n", above, moon_lux, cct(ml),
			cct(sun_ground));
	check(above > 0.25 && above < 0.35, "full moon above the air 0.25-0.35 lux", above);
	check(moon_lux > 0.17 && moon_lux < 0.33, "full moon at 60 deg 0.17-0.33 lux", moon_lux);
	check(cct(ml) > 3800.0 && cct(ml) < 4700.0, "moonlight CCT ~4100 K (3800-4700)", cct(ml));
	check(cct(ml) < cct(sun_ground) - 500.0, "moonlight warmer than sunlight", cct(ml), cct(sun_ground));
	Conditions quarter = moon;
	quarter.moon_phase_angle = 90.0 * DEG;
	check(sky.moon_illuminance_above_air(quarter) / above > 0.07 && sky.moon_illuminance_above_air(quarter) / above < 0.11,
			"quarter moon ~1/11 of full (phase law)", sky.moon_illuminance_above_air(quarter) / above);
	const Bake mb = sky.bake(moon, 64);
	const double moonlit_zenith = 683.0 * mb.zenith.luminance();
	std::printf("  moonlit zenith %.4f cd/m2 (%.2e %.2e %.2e), moon disc radiance scale %.0f\n", moonlit_zenith, mb.zenith.r, mb.zenith.g, mb.zenith.b,
			683.0 * mb.moon_radiance.luminance());
	check(moonlit_zenith > 0.005 && moonlit_zenith < 0.2, "full-moon sky 0.005-0.2 cd/m2", moonlit_zenith);
	check(mb.zenith.b > mb.zenith.r, "moonlit sky is blue");
	check(std::fabs(mb.moon_angular_radius / DEG - 0.259) < 0.01, "moon disc 0.26 deg radius", mb.moon_angular_radius / DEG, 0.259);

	// Stars: colours and flux conservation of the map.
	const Rgb hot = blackbody_rgb(20000.0), cool = blackbody_rgb(3000.0), white = blackbody_rgb(6500.0);
	check(hot.b > hot.r && cool.r > 2.0 * cool.b && std::fabs(white.r - white.b) < 0.15, "blackbody star colours");
	check(std::fabs(cct(blackbody_rgb(5000.0)) - 5000.0) < 150.0, "CCT of a 5000 K blackbody", cct(blackbody_rgb(5000.0)), 5000.0);
	std::vector<Star> stars = { { 101.287 * DEG, -16.716 * DEG, -1.46, 9750.0 }, { 37.95 * DEG, 89.26 * DEG, 1.97, 6000.0 },
		{ 0.001, 0.0, 3.0, 4000.0 } };
	const int sw = 1024;
	const std::vector<float> map = star_map(stars, sw);
	double flux = 0.0, expect = 0.0;
	for (const Star &st : stars) {
		expect += star_irradiance(st.vmag);
	}
	for (int j = 0; j < sw / 2; ++j) {
		const double omega = (2.0 * M_PI / sw) * (M_PI / (sw / 2)) * std::sin((j + 0.5) * M_PI / (sw / 2));
		for (int i = 0; i < sw; ++i) {
			const float *o = &map[(size_t(j) * sw + i) * 3];
			flux += Rgb{ o[0], o[1], o[2] }.luminance() * omega;
		}
	}
	check(std::fabs(flux / expect - 1.0) < 0.01, "star map conserves flux (pole, equator wrap)", flux / expect, 1.0);
	check(std::fabs(683.0 * star_irradiance(-1.46) - 9.8e-6) < 1e-6, "Sirius ~1e-5 lux", 683.0 * star_irradiance(-1.46), 9.8e-6);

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
	test_astro();
	test_sun_position();
	const char *path = argc > 1 ? argv[1] : std::getenv("MARISIM_SKY_DATASET");
	if (path != nullptr && std::string(path) == "--no-dataset") {
		std::printf("  skipped: checks of the sky model (no dataset)\n");
	} else if (path != nullptr && path[0] != '\0') {
		test_model(path);
	} else {
		check(false, "dataset path given (argv[1] or MARISIM_SKY_DATASET)");
	}
	std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
