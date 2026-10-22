#include "astro.h"

#include <algorithm>
#include <cmath>

namespace marisim::sky {

namespace {

constexpr double DEG = M_PI / 180.0;
constexpr double ARCSEC = DEG / 3600.0;
constexpr double EARTH_RADIUS = 6378.14; // km
constexpr double AU = 149597870.7; // km

double norm_deg(double d) {
	d = std::fmod(d, 360.0);
	return d < 0.0 ? d + 360.0 : d;
}

double centuries(double jd) {
	return (jd - 2451545.0) / 36525.0;
}

// Nutation in longitude and obliquity (rad), Meeus 22 (low accuracy, ~0.5").
void nutation(double t, double &dpsi, double &deps) {
	const double omega = (125.04452 - 1934.136261 * t) * DEG;
	const double ls = (280.4665 + 36000.7698 * t) * DEG; // Sun
	const double lm = (218.3165 + 481267.8813 * t) * DEG; // Moon
	dpsi = (-17.20 * std::sin(omega) - 1.32 * std::sin(2 * ls) - 0.23 * std::sin(2 * lm) + 0.21 * std::sin(2 * omega)) * ARCSEC;
	deps = (9.20 * std::cos(omega) + 0.57 * std::cos(2 * ls) + 0.10 * std::cos(2 * lm) - 0.09 * std::cos(2 * omega)) * ARCSEC;
}

// Mean obliquity of the ecliptic (rad), Meeus 22.2.
double mean_obliquity(double t) {
	return (23.0 + 26.0 / 60.0 + 21.448 / 3600.0) * DEG + (-46.8150 * t - 0.00059 * t * t + 0.001813 * t * t * t) * ARCSEC;
}

Equatorial ecliptic_to_equatorial(double lon, double lat, double eps) {
	Equatorial e;
	e.ra = std::atan2(std::sin(lon) * std::cos(eps) - std::tan(lat) * std::sin(eps), std::cos(lon));
	if (e.ra < 0.0) {
		e.ra += 2.0 * M_PI;
	}
	e.dec = std::asin(std::sin(lat) * std::cos(eps) + std::cos(lat) * std::sin(eps) * std::sin(lon));
	return e;
}

// Moon periodic terms, Meeus tables 47.A (longitude 1e-6 deg, distance 1e-3 km) and 47.B
// (latitude 1e-6 deg): the largest terms, D M M' F multipliers.
struct LrTerm {
	int d, m, mp, f;
	double l, r;
};
constexpr LrTerm LR[] = {
	{ 0, 0, 1, 0, 6288774, -20905355 }, { 2, 0, -1, 0, 1274027, -3699111 }, { 2, 0, 0, 0, 658314, -2955968 },
	{ 0, 0, 2, 0, 213618, -569925 }, { 0, 1, 0, 0, -185116, 48888 }, { 0, 0, 0, 2, -114332, -3149 },
	{ 2, 0, -2, 0, 58793, 246158 }, { 2, -1, -1, 0, 57066, -152138 }, { 2, 0, 1, 0, 53322, -170733 },
	{ 2, -1, 0, 0, 45758, -204586 }, { 0, 1, -1, 0, -40923, -129620 }, { 1, 0, 0, 0, -34720, 108743 },
	{ 0, 1, 1, 0, -30383, 104755 }, { 2, 0, 0, -2, 15327, 10321 }, { 0, 0, 1, 2, -12528, 0 },
	{ 0, 0, 1, -2, 10980, 79661 }, { 4, 0, -1, 0, 10675, -34782 }, { 0, 0, 3, 0, 10034, -23210 },
	{ 4, 0, -2, 0, 8548, -21636 }, { 2, 1, -1, 0, -7888, 24208 }, { 2, 1, 0, 0, -6766, 30824 },
	{ 1, 0, -1, 0, -5163, -8379 }, { 1, 1, 0, 0, 4987, -16675 }, { 2, -1, 1, 0, 4036, -12831 },
	{ 2, 0, 2, 0, 3994, -10445 }, { 4, 0, 0, 0, 3861, -11650 }, { 2, 0, -3, 0, 3665, 14403 },
	{ 0, 1, -2, 0, -2689, -7003 }, { 2, 0, -1, 2, -2602, 0 }, { 2, -1, -2, 0, 2390, 10056 },
	{ 1, 0, 1, 0, -2348, 6322 }, { 2, -2, 0, 0, 2236, -9884 },
};
struct BTerm {
	int d, m, mp, f;
	double b;
};
constexpr BTerm B[] = {
	{ 0, 0, 0, 1, 5128122 }, { 0, 0, 1, 1, 280602 }, { 0, 0, 1, -1, 277693 }, { 2, 0, 0, -1, 173237 },
	{ 2, 0, -1, 1, 55413 }, { 2, 0, -1, -1, 46271 }, { 2, 0, 0, 1, 32573 }, { 0, 0, 2, 1, 17198 },
	{ 2, 0, 1, -1, 9266 }, { 0, 0, 2, -1, 8822 }, { 2, -1, 0, -1, 8216 }, { 2, 0, -2, -1, 4324 },
	{ 2, 0, 1, 1, 4200 }, { 2, 1, 0, -1, -3359 }, { 2, -1, -1, 1, 2463 }, { 2, -1, 0, 1, 2211 },
	{ 2, -1, -1, -1, 2065 }, { 0, 1, -1, -1, -1870 }, { 4, 0, -1, -1, 1828 }, { 0, 1, 0, 1, -1794 },
};

} // namespace

double julian_day(int year, int month, double day) {
	if (month <= 2) {
		year -= 1;
		month += 12;
	}
	const int a = year / 100;
	const int b = 2 - a + a / 4;
	return std::floor(365.25 * (year + 4716)) + std::floor(30.6001 * (month + 1)) + day + b - 1524.5;
}

double delta_t(double year) {
	if (year >= 2005.0 && year <= 2050.0) {
		const double t = year - 2000.0;
		return 62.92 + 0.32217 * t + 0.005589 * t * t;
	}
	const double u = (year - 1820.0) / 100.0;
	return -20.0 + 32.0 * u * u;
}

double gmst(double jd_ut) {
	const double t = centuries(jd_ut);
	const double d = 280.46061837 + 360.98564736629 * (jd_ut - 2451545.0) + 0.000387933 * t * t - t * t * t / 38710000.0;
	return norm_deg(d) * DEG;
}

Equatorial sun_equatorial(double jd_tt) {
	// Meeus 25 (low accuracy, ~0.01 degrees), apparent.
	const double t = centuries(jd_tt);
	const double l0 = 280.46646 + 36000.76983 * t + 0.0003032 * t * t;
	const double m = (357.52911 + 35999.05029 * t - 0.0001537 * t * t) * DEG;
	const double e = 0.016708634 - 0.000042037 * t - 0.0000001267 * t * t;
	const double c = (1.914602 - 0.004817 * t - 0.000014 * t * t) * std::sin(m) + (0.019993 - 0.000101 * t) * std::sin(2 * m) +
			0.000289 * std::sin(3 * m);
	const double true_long = l0 + c;
	const double nu = m + c * DEG;
	const double omega = (125.04 - 1934.136 * t) * DEG;
	const double lambda = (true_long - 0.00569 - 0.00478 * std::sin(omega)) * DEG;
	const double eps = mean_obliquity(t) + 0.00256 * DEG * std::cos(omega);
	Equatorial out = ecliptic_to_equatorial(lambda, 0.0, eps);
	out.distance = 1.000001018 * (1.0 - e * e) / (1.0 + e * std::cos(nu));
	return out;
}

void moon_ecliptic(double jd_tt, double &longitude, double &latitude, double &distance_km) {
	const double t = centuries(jd_tt);
	const double lp = 218.3164477 + 481267.88123421 * t - 0.0015786 * t * t + t * t * t / 538841.0 - t * t * t * t / 65194000.0;
	const double d = 297.8501921 + 445267.1114034 * t - 0.0018819 * t * t + t * t * t / 545868.0 - t * t * t * t / 113065000.0;
	const double m = 357.5291092 + 35999.0502909 * t - 0.0001536 * t * t + t * t * t / 24490000.0;
	const double mp = 134.9633964 + 477198.8675055 * t + 0.0087414 * t * t + t * t * t / 69699.0 - t * t * t * t / 14712000.0;
	const double f = 93.2720950 + 483202.0175233 * t - 0.0036539 * t * t - t * t * t / 3526000.0 + t * t * t * t / 863310000.0;
	const double a1 = (119.75 + 131.849 * t) * DEG, a2 = (53.09 + 479264.290 * t) * DEG, a3 = (313.45 + 481266.484 * t) * DEG;
	const double ecc = 1.0 - 0.002516 * t - 0.0000074 * t * t;
	double sl = 0.0, sr = 0.0, sb = 0.0;
	for (const LrTerm &k : LR) {
		const double arg = (k.d * d + k.m * m + k.mp * mp + k.f * f) * DEG;
		const double e = std::abs(k.m) == 1 ? ecc : (std::abs(k.m) == 2 ? ecc * ecc : 1.0);
		sl += k.l * e * std::sin(arg);
		sr += k.r * e * std::cos(arg);
	}
	for (const BTerm &k : B) {
		const double arg = (k.d * d + k.m * m + k.mp * mp + k.f * f) * DEG;
		const double e = std::abs(k.m) == 1 ? ecc : (std::abs(k.m) == 2 ? ecc * ecc : 1.0);
		sb += k.b * e * std::sin(arg);
	}
	const double lpr = lp * DEG, mpr = mp * DEG, fr = f * DEG;
	sl += 3958.0 * std::sin(a1) + 1962.0 * std::sin(lpr - fr) + 318.0 * std::sin(a2);
	sb += -2235.0 * std::sin(lpr) + 382.0 * std::sin(a3) + 175.0 * std::sin(a1 - fr) + 175.0 * std::sin(a1 + fr) + 127.0 * std::sin(lpr - mpr) -
			115.0 * std::sin(lpr + mpr);
	double dpsi, deps;
	nutation(t, dpsi, deps);
	longitude = norm_deg(lp + sl / 1e6 + dpsi / DEG) * DEG; // apparent
	latitude = sb / 1e6 * DEG;
	distance_km = 385000.56 + sr / 1000.0;
}

Equatorial moon_equatorial(double jd_tt) {
	double lon, lat, dist;
	moon_ecliptic(jd_tt, lon, lat, dist);
	const double t = centuries(jd_tt);
	double dpsi, deps;
	nutation(t, dpsi, deps);
	Equatorial e = ecliptic_to_equatorial(lon, lat, mean_obliquity(t) + deps);
	e.distance = dist;
	return e;
}

double refraction(double h) {
	const double hd = h / DEG;
	if (hd < -2.0) {
		return 0.0;
	}
	const double r = 1.02 / std::tan((hd + 10.3 / (hd + 5.11)) * DEG); // arcmin
	return std::max(0.0, r) / 60.0 * DEG;
}

namespace {

// Local apparent sidereal time (rad).
double local_sidereal(double jd_ut, double longitude) {
	const double t = centuries(jd_ut);
	double dpsi, deps;
	nutation(t, dpsi, deps);
	return gmst(jd_ut) + dpsi * std::cos(mean_obliquity(t) + deps) + longitude;
}

// Unit vector of an equatorial position in the world frame (x east, y up, z south).
void equatorial_to_world(double ra, double dec, double lst, double lat, double out[3]) {
	const double h = lst - ra;
	const double ex = std::cos(dec) * std::cos(h), ey = -std::cos(dec) * std::sin(h), ez = std::sin(dec);
	out[0] = ey; // east
	out[1] = std::cos(lat) * ex + std::sin(lat) * ez; // up
	out[2] = std::sin(lat) * ex - std::cos(lat) * ez; // south
}

Horizontal from_world(const double v[3], bool refract) {
	Horizontal h;
	const double geometric = std::asin(std::clamp(v[1], -1.0, 1.0));
	h.elevation = refract ? geometric + refraction(geometric) : geometric;
	h.azimuth = std::atan2(v[0], -v[2]);
	if (h.azimuth < 0.0) {
		h.azimuth += 2.0 * M_PI;
	}
	return h;
}

} // namespace

Horizontal to_horizontal(const Equatorial &e, double jd_ut, double latitude, double longitude) {
	double v[3];
	equatorial_to_world(e.ra, e.dec, local_sidereal(jd_ut, longitude), latitude, v);
	return from_world(v, true);
}

SkyState sky_state(double jd_ut, double latitude, double longitude) {
	SkyState s;
	const double year = 2000.0 + (jd_ut - 2451545.0) / 365.25;
	const double jd_tt = jd_ut + delta_t(year) / 86400.0;
	const double lst = local_sidereal(jd_ut, longitude);
	const Equatorial sun = sun_equatorial(jd_tt);
	const Equatorial moon = moon_equatorial(jd_tt);
	double vs[3], vm[3];
	equatorial_to_world(sun.ra, sun.dec, lst, latitude, vs);
	equatorial_to_world(moon.ra, moon.dec, lst, latitude, vm);
	s.sun = from_world(vs, true);
	// Moon: topocentric (parallax up to ~1 degree), then refraction.
	const double geo_el = std::asin(std::clamp(vm[1], -1.0, 1.0));
	const double par = std::asin(EARTH_RADIUS / moon.distance * std::cos(geo_el));
	const double topo_el = geo_el - par;
	s.moon.elevation = topo_el + refraction(topo_el);
	s.moon.azimuth = from_world(vm, false).azimuth;
	s.moon_distance = std::sqrt(moon.distance * moon.distance + EARTH_RADIUS * EARTH_RADIUS - 2.0 * moon.distance * EARTH_RADIUS * std::sin(geo_el));
	// Phase (Meeus 48): elongation, then the Sun-Moon-Earth angle.
	const double cos_psi = std::sin(sun.dec) * std::sin(moon.dec) + std::cos(sun.dec) * std::cos(moon.dec) * std::cos(sun.ra - moon.ra);
	const double psi = std::acos(std::clamp(cos_psi, -1.0, 1.0));
	const double r = sun.distance * AU;
	s.moon_phase_angle = std::atan2(r * std::sin(psi), moon.distance - r * std::cos(psi));
	s.moon_illuminated = 0.5 * (1.0 + std::cos(s.moon_phase_angle));

	// Stars: J2000 -> mean equator of date (precession, Meeus 21.2), then to the world frame.
	const double t = centuries(jd_tt);
	const double zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) * ARCSEC;
	const double z = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) * ARCSEC;
	const double theta = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) * ARCSEC;
	for (int c = 0; c < 3; ++c) {
		// Column c: the J2000 basis vector, precessed (Meeus 21.4), as RA/Dec of date.
		const double v0[3] = { c == 0 ? 1.0 : 0.0, c == 1 ? 1.0 : 0.0, c == 2 ? 1.0 : 0.0 };
		const double ra0 = std::atan2(v0[1], v0[0]), dec0 = std::asin(v0[2]);
		const double a = std::cos(dec0) * std::sin(ra0 + zeta);
		const double b = std::cos(theta) * std::cos(dec0) * std::cos(ra0 + zeta) - std::sin(theta) * std::sin(dec0);
		const double cc = std::sin(theta) * std::cos(dec0) * std::cos(ra0 + zeta) + std::cos(theta) * std::sin(dec0);
		const double ra = std::atan2(a, b) + z, dec = std::asin(std::clamp(cc, -1.0, 1.0));
		double w[3];
		equatorial_to_world(ra, dec, lst, latitude, w);
		for (int row = 0; row < 3; ++row) {
			s.j2000_to_world[row][c] = w[row];
		}
	}
	return s;
}

} // namespace marisim::sky
