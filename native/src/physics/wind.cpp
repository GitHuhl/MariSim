#include "wind.h"

#include <cmath>

namespace marisim::physics {

namespace {

constexpr int COUNT = 32;
constexpr double TAU = 6.283185307179586;

double uniform(uint64_t &state) { // SplitMix64, [0, 1)
	uint64_t z = (state += 0x9e3779b97f4a7c15ull);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
	z ^= z >> 31;
	return double(z >> 11) * (1.0 / 9007199254740992.0);
}

} // namespace

Gusts::Gusts(uint64_t seed) {
	// Equal steps in log f, each wave somewhere inside its own step, so the sum doesn't repeat.
	const double low = std::log(1.0 / LONGEST), step = (std::log(1.0 / SHORTEST) - low) / COUNT;
	for (int i = 0; i < COUNT; ++i) {
		Wave w;
		w.omega = TAU * std::exp(low + step * (i + uniform(seed)));
		w.bandwidth = std::exp(low + step * (i + 1)) - std::exp(low + step * i);
		w.phase_along = TAU * uniform(seed);
		w.phase_across = TAU * uniform(seed);
		waves.push_back(w);
	}
}

double Gusts::spectrum(double f, double mean_speed) {
	const double u = mean_speed / 10.0;
	if (u <= 0.0) {
		return 0.0;
	}
	const double n = 0.468;
	return 320.0 * u * u * std::pow(1.0 + std::pow(172.0 * f * std::pow(u, -0.75), n), -5.0 / (3.0 * n));
}

void Gusts::set_mean(const Vec3 &m) {
	if (m.x == mean.x && m.z == mean.z) {
		return;
	}
	mean = { m.x, 0.0, m.z };
	speed = std::hypot(m.x, m.z);
	along = speed > 0.0 ? mean * (1.0 / speed) : Vec3{};
	for (Wave &w : waves) {
		w.amplitude = std::sqrt(2.0 * spectrum(w.omega / TAU, speed) * w.bandwidth);
	}
}

Vec3 Gusts::at(const Vec3 &place, double time) const {
	if (strength <= 0.0 || speed < 0.1) {
		return mean;
	}
	const double t = time - dot(place, along) / speed; // when this air passed the origin
	double u = 0.0, v = 0.0;
	for (const Wave &w : waves) {
		const double phase = w.omega * t;
		u += w.amplitude * std::sin(phase + w.phase_along);
		v += w.amplitude * std::sin(phase + w.phase_across);
	}
	u *= strength;
	v *= strength * ACROSS;
	return { mean.x + along.x * u - along.z * v, 0.0, mean.z + along.z * u + along.x * v };
}

} // namespace marisim::physics
