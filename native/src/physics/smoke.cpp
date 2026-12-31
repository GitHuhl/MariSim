#include "smoke.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

namespace {

// Four-stroke diesel at the funnel: about 7 kg of exhaust per kWh at 600 K.
constexpr double GAS_PER_JOULE = 3.4e-6; // m^3
constexpr double BUOYANCY = 9.81 * (1.0 - 288.0 / 600.0); // m/s^2, g (T - T_air) / T
constexpr double EXIT_SPEED = 25.0; // m/s at full power
// Light blocked per joule of fuel work (m^2): set by eye, for a plume that is plain to see at full
// power and gone within a few ship lengths.
constexpr double SMOKE_PER_JOULE = 1.2e-5;
constexpr double THIN = 0.004; // optical depth no longer worth drawing

double rise_at(const SmokePuff &p, double t) {
	return p.rise * std::cbrt(t * t);
}

} // namespace

double SmokeField::uniform() { // SplitMix64
	uint64_t z = (rng += 0x9e3779b97f4a7c15ull);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
	z ^= z >> 31;
	return double(z >> 11) * (1.0 / 9007199254740992.0);
}

Vec3 SmokeField::position(const SmokePuff &p, double time) {
	const double t = std::max(0.0, time - p.t0);
	return p.p0 + p.drift * t + p.jet * (-std::expm1(-p.drag * t) / p.drag) + Vec3{ 0.0, rise_at(p, t), 0.0 };
}

double SmokeField::radius(const SmokePuff &p, double time) {
	const double t = std::max(0.0, time - p.t0);
	return p.radius0 + 0.4 * rise_at(p, t) + p.spread * t;
}

Vec3 SmokeField::stretch(const SmokePuff &p, double time) {
	time = std::max(time, p.t0);
	return position(p, time + p.interval) - position(p, time) - p.outlet_velocity * p.interval;
}

double SmokeField::thickness(const SmokePuff &p, double time) {
	const double t = time - p.t0;
	if (t < 0.0 || t >= LIFE) {
		return 0.0;
	}
	const double r = radius(p, time);
	return p.area / (M_PI * r * (r + length(stretch(p, time)))) * std::min(1.0, 4.0 * (1.0 - t / LIFE)); // gone by the end of its life
}

void SmokeField::emit(const SmokeSettings &st, const std::vector<SmokeOutlet> &outlets, double power, double full_power,
		const Vec3 &origin, const Mat3 &rotation, const Vec3 &com, const Vec3 &velocity, const Vec3 &omega, const Vec3 &wind,
		double time, double dt, int all_outlets, double &accumulator) {
	if (outlets.empty() || st.amount <= 0.0 || full_power <= 0.0) {
		return;
	}
	const double interval = std::max(INTERVAL, LIFE * std::max(all_outlets, 1) / MAX_PUFFS);
	accumulator += dt;
	if (accumulator < interval) {
		return;
	}
	accumulator = std::fmod(accumulator, interval);
	if (power <= 0.0) {
		return;
	}
	const double share = 1.0 / double(outlets.size());
	const double bore = st.width > 0.0 ? st.width : 2.0 * std::sqrt(full_power * share * GAS_PER_JOULE / (M_PI * EXIT_SPEED));
	const double gas = power * share * GAS_PER_JOULE; // m^3/s
	const double speed = std::min(gas / (0.25 * M_PI * bore * bore), 2.0 * EXIT_SPEED);
	const double air = length(wind);
	for (const SmokeOutlet &o : outlets) {
		if (int(list.size()) >= MAX_PUFFS) {
			return;
		}
		SmokePuff q;
		q.p0 = origin + rotation * o.position_hull;
		const Vec3 v = velocity + cross(omega, q.p0 - com);
		// Gusts carry each puff a little differently.
		const double gust = 0.1 + 0.05 * air;
		q.drift = wind + Vec3{ 2.0 * uniform() - 1.0, 0.6 * (2.0 * uniform() - 1.0), 2.0 * uniform() - 1.0 } * gust;
		q.jet = v + rotation * o.direction_hull * speed - q.drift;
		const double relative = std::max(length(wind - v), 1.5);
		q.drag = std::max(relative, 3.0) / (3.0 * bore); // the jet reaches about 3 bores x speed / wind
		q.rise = 1.6 * std::cbrt(BUOYANCY * gas / M_PI / relative);
		q.radius0 = 0.5 * bore;
		q.outlet_velocity = v;
		q.interval = interval;
		q.spread = (0.1 + 0.05 * air) * (0.8 + 0.4 * uniform());
		q.area = st.amount * SMOKE_PER_JOULE * power * share * interval;
		q.t0 = time;
		list.push_back(q);
	}
}

void SmokeField::expire(double time) {
	list.erase(std::remove_if(list.begin(), list.end(), [&](const SmokePuff &p) { return thickness(p, time) < THIN; }), list.end());
}

} // namespace marisim::physics
