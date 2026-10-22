#pragma once
// Astronomy for the sky (pure C++, deterministic): time scales, the Sun and the Moon (Meeus,
// "Astronomical Algorithms", 2nd ed.: ch. 7, 12, 21, 22, 25, 47, 48), local horizon coordinates
// with the Moon's topocentric parallax and atmospheric refraction, and the rotation that puts
// J2000 star positions (precessed to the date) into the local sky.
//
// World frame as everywhere in MariSim: x east, y up, z south. Elevation in radians above the
// horizon; azimuth as a compass bearing in radians (north 0, east pi/2).

namespace marisim::sky {

// Julian day of a Gregorian calendar date (day may carry the time of day as a fraction), UT.
double julian_day(int year, int month, double day);
// Terrestrial-minus-universal time (s) for a year (Espenak & Meeus polynomial, 2005-2050;
// a long-term parabola outside).
double delta_t(double year);
// Greenwich mean sidereal time (rad) at a UT Julian day.
double gmst(double jd_ut);

struct Equatorial {
	double ra = 0.0, dec = 0.0; // rad, apparent, equinox of date
	double distance = 0.0; // km (Moon) or AU (Sun)
};
// Apparent geocentric positions at a Julian day in terrestrial time (jd_ut + delta_t / 86400).
Equatorial sun_equatorial(double jd_tt);
Equatorial moon_equatorial(double jd_tt);
// Ecliptic longitude/latitude of the Moon (rad, apparent) and distance (km), for tests.
void moon_ecliptic(double jd_tt, double &longitude, double &latitude, double &distance_km);

struct Horizontal {
	double elevation = 0.0; // rad, apparent (refracted)
	double azimuth = 0.0; // rad, compass
};
// Local horizontal coordinates. latitude, longitude in radians (east positive).
Horizontal to_horizontal(const Equatorial &e, double jd_ut, double latitude, double longitude);
// Atmospheric refraction (rad) to add to a geometric elevation (Saemundsson; standard
// atmosphere), 0 well below the horizon.
double refraction(double geometric_elevation);

struct SkyState {
	Horizontal sun, moon;
	double moon_distance = 384400.0; // km, topocentric
	double moon_phase_angle = 0.0; // rad: Sun-Moon-observer angle (0 full, pi new)
	double moon_illuminated = 1.0; // fraction of the disc lit
	// Rows of the rotation taking a J2000 equatorial unit vector (x to RA 0, z to the north
	// celestial pole) to the world frame, precession to the date included.
	double j2000_to_world[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
};
SkyState sky_state(double jd_ut, double latitude, double longitude);

} // namespace marisim::sky
