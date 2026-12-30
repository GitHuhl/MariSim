#pragma once
// Gusts and shifts: how the true wind varies about its mean over open sea.
//
// Along the mean wind, the spectrum measured at Frøya off Norway (NORSOK N-003, ISO 19901-1) at
// 10 m,
//   S(f) = 320 (U/10)^2 / (1 + (172 f (U/10)^-0.75)^0.468)^3.561  (m^2/s^2 per Hz, U in m/s),
// from half an hour down to 8 s: shorter gusts are smaller than a ship and average out over her.
// Across it, the same spectrum at 0.77 of the strength (measured at the FINO 1 platform,
// Cheynet et al. 2018), which is what makes the wind veer and back.
//
// The gusts travel with the mean wind, so a ship downwind gets the same gust later. The wind is a
// sum of sines with seeded phases: a function of place and time alone, the same however time is
// stepped. Pure C++.

#include "math.h"

#include <cstdint>
#include <vector>

namespace marisim::physics {

class Gusts {
public:
	// 1: as measured; 0: a steady wind.
	double strength = 0.0;

	explicit Gusts(uint64_t seed = 0x5ca1ab1e);

	// Make ready for a mean wind (velocity the air moves with, m/s, horizontal). Cheap when it
	// hasn't changed.
	void set_mean(const Vec3 &mean);
	// True wind 10 m up at a place (world, m) and time (s).
	Vec3 at(const Vec3 &place, double time) const;

	// Spectral density (m^2/s^2 per Hz) of the wind speed 10 m up at frequency f (Hz).
	static double spectrum(double f, double mean_speed);

	static constexpr double LONGEST = 1800.0, SHORTEST = 8.0; // s
	static constexpr double ACROSS = 0.77; // sigma_v / sigma_u

private:
	struct Wave {
		double omega; // rad/s
		double bandwidth; // Hz
		double phase_along, phase_across;
		double amplitude = 0.0; // m/s
	};
	std::vector<Wave> waves;
	Vec3 mean, along; // m/s; unit vector
	double speed = 0.0;
};

} // namespace marisim::physics
