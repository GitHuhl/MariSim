#include "spray.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

namespace {

// (1 - e^-kt) / k, and its k -> 0 limit t.
double relax(double k, double t) {
	return k > 1e-9 ? -std::expm1(-k * t) / k : t;
}

// Height above the launch point of a particle launched upward at vy0.
double rise(double vy0, double k, double g, double t) {
	const double e = relax(k, t);
	return k > 1e-9 ? vy0 * e - g * (t - e) / k : vy0 * t - 0.5 * g * t * t;
}

// Time after launch at which a particle launched upward at vy0 > 0 turns.
double apex_time(double vy0, double k, double g) {
	return k > 1e-9 ? std::log1p(k * vy0 / g) / k : vy0 / g;
}

} // namespace

double SprayField::wind_profile(double height) {
	const double roughness = 3e-4; // m, open sea in a fresh breeze (Charnock)
	return std::log(std::max(height, 0.1) / roughness) / std::log(10.0 / roughness);
}

double SprayField::uniform() {
	uint64_t z = (rng += 0x9e3779b97f4a7c15ull);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
	z ^= z >> 31;
	return double(z >> 11) * (1.0 / 9007199254740992.0);
}

double SprayField::flight_time(double vy0, double k, double max_life) const {
	if (vy0 <= 0.0) {
		return 0.0;
	}
	if (rise(vy0, k, gravity, max_life) > 0.0) {
		return max_life;
	}
	// Bisection on the descending root (the height is concave in t).
	double lo = 0.0, hi = max_life;
	// Start lo at the apex so only the descending root is bracketed.
	lo = std::min(apex_time(vy0, k, gravity), max_life);
	for (int i = 0; i < 48; ++i) {
		const double mid = 0.5 * (lo + hi);
		(rise(vy0, k, gravity, mid) > 0.0 ? lo : hi) = mid;
	}
	return 0.5 * (lo + hi);
}

Vec3 SprayField::position(const SprayParticle &p, double time) const {
	const double t = std::clamp(time - p.t0, 0.0, p.life);
	const double e = relax(p.drag, t);
	const Vec3 h = p.v0 * e + p.wind * (t - e);
	return p.p0 + Vec3{ h.x, rise(p.v0.y, p.drag, gravity, t), h.z };
}

double SprayField::opacity(const SprayParticle &p, double time) const {
	if (p.fade_height <= 0.0) {
		return 1.0;
	}
	const double t = std::clamp(time - p.t0, 0.0, std::min(p.life, p.apex_time));
	return std::exp(-std::max(0.0, rise(p.v0.y, p.drag, gravity, t)) / p.fade_height);
}

void SprayField::emit(const SpraySettings &st, const std::vector<WaterlineSegment> &segments, const Vec3 &com, const Vec3 &velocity,
		const Vec3 &omega, double time, double dt, double &accumulator) {
	if (!st.enabled || segments.empty() || dt <= 0.0) {
		return;
	}
	std::vector<double> cumulative(segments.size());
	std::vector<double> drive(segments.size());
	double total = 0.0;
	for (size_t i = 0; i < segments.size(); ++i) {
		const WaterlineSegment &s = segments[i];
		const Vec3 m = (s.a + s.b) * 0.5;
		const Vec3 v = velocity + cross(omega, m - com);
		drive[i] = std::max(0.0, dot(v, s.normal)) + st.plunge * std::max(0.0, s.immersion_rate);
		const double e = drive[i] - st.threshold_speed;
		if (e > 0.0) {
			const double x = e / st.reference_speed;
			total += st.rate * length(s.b - s.a) * x * x * dt;
		}
		cumulative[i] = total;
	}
	if (total <= 0.0) {
		return;
	}
	accumulator += total;
	int count = int(std::floor(accumulator));
	accumulator -= count;
	count = std::min(count, max_particles - int(list.size()));
	for (int c = 0; c < count; ++c) {
		const double pick = uniform() * total;
		const size_t i = std::min(size_t(std::upper_bound(cumulative.begin(), cumulative.end(), pick) - cumulative.begin()), segments.size() - 1);
		const WaterlineSegment &s = segments[i];
		const Vec3 p = s.a + (s.b - s.a) * uniform();
		const Vec3 v = velocity + cross(omega, p - com);
		// Thrown outward (horizontal normal, or away from the hull centre for flat bottoms) and up.
		double ox = s.normal.x, oz = s.normal.z;
		double on = std::hypot(ox, oz);
		if (on < 0.3) {
			ox = p.x - com.x;
			oz = p.z - com.z;
			on = std::hypot(ox, oz);
		}
		if (on > 1e-9) {
			ox /= on;
			oz /= on;
		} else {
			ox = oz = 0.0;
		}
		const double e = drive[i];
		const double up = st.launch * e * (1.0 + st.scatter * (2.0 * uniform() - 1.0));
		const double out = 0.6 * st.launch * e * (1.0 + st.scatter * (2.0 * uniform() - 1.0));
		const double jx = st.scatter * e * (2.0 * uniform() - 1.0), jz = st.scatter * e * (2.0 * uniform() - 1.0);
		SprayParticle q;
		q.p0 = p;
		q.v0 = { ox * out + st.carry * v.x + jx, up, oz * out + st.carry * v.z + jz };
		q.t0 = time - dt * uniform(); // spread emission over the step
		q.drag = st.drag;
		q.size = st.min_size + (st.max_size - st.min_size) * uniform() * std::min(1.0, e / st.reference_speed);
		q.life = flight_time(q.v0.y, q.drag, st.max_life);
		if (q.life > 0.0) {
			q.fade_height = st.fade_height;
			q.apex_time = apex_time(q.v0.y, q.drag, gravity);
			// The air at the mean height of the flight, 2/3 of the top.
			const double air = wind_profile(2.0 / 3.0 * rise(q.v0.y, q.drag, gravity, q.apex_time));
			q.wind = { wind.x * air, 0.0, wind.z * air };
			list.push_back(q);
		}
	}
}

void SprayField::expire(double time) {
	list.erase(std::remove_if(list.begin(), list.end(), [&](const SprayParticle &p) { return time - p.t0 >= p.life; }), list.end());
}

} // namespace marisim::physics
