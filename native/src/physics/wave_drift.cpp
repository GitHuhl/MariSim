#include "wave_drift.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

double wave_reflection(double k, double draft) {
	const double x = 1.5 * k * draft;
	if (x > 3.75) {
		return 1.0; // within 1e-6
	}
	if (x < 1e-6) {
		return 0.0;
	}
	// Modified Bessel functions I1 and K1: Abramowitz and Stegun 9.8.3, 9.8.7 and 9.8.8.
	const double t = (x / 3.75) * (x / 3.75);
	const double i1 = x * (0.5 + t * (0.87890594 + t * (0.51498869 + t * (0.15084934 + t * (0.02658733 + t * (0.00301532 + t * 0.00032411))))));
	double k1;
	if (x <= 2.0) {
		const double s = 0.25 * x * x;
		k1 = std::log(0.5 * x) * i1 + (1.0 + s * (0.15443144 + s * (-0.67278579 + s * (-0.18156897 + s * (-0.01919402 + s * (-0.00110404 - s * 0.00004686)))))) / x;
	} else {
		const double s = 2.0 / x;
		k1 = std::exp(-x) / std::sqrt(x) * (1.25331414 + s * (0.23498619 + s * (-0.03655620 + s * (0.01504268 + s * (-0.00780353 + s * (0.00325614 - s * 0.00068245))))));
	}
	const double a = M_PI * M_PI * i1 * i1;
	return a / (a + k1 * k1);
}

void wave_drift_force(const WaveDriftInput &in, Vec3 &force, Vec3 &torque) {
	force = torque = Vec3();
	if (in.hs <= 0.0 || in.waterline == nullptr) {
		return;
	}
	// A hull rides waves more than about twice as long as she is, measured along them, and then
	// throws little back: her share in those is in the hull pressure already.
	const double along = std::abs(dot(in.direction, in.forward));
	const double across = std::sqrt(std::max(0.0, 1.0 - along * along));
	const double extent = in.length * along + in.beam * across;
	const auto thrown_back = [&](double k) {
		const double ratio = 2.0 * M_PI / (k * 2.0 * extent); // wave length / (2 x extent)
		return wave_reflection(k, in.draft) / (1.0 + ratio * ratio * ratio * ratio);
	};
	double share = 0.0;
	if (in.bands == nullptr || in.bands->empty()) {
		share = thrown_back(2.0 * M_PI / (20.0 * in.hs)); // a wind sea's typical steepness, 1/20
	} else {
		for (const ocean::WaveBand &b : *in.bands) {
			share += b.share * thrown_back(b.k);
		}
	}
	// A wave of amplitude a, met at angle t to the side, pushes with (1/2) rho g a^2 sin^2 t per
	// metre of waterline, square to it, on the sides facing the waves. For a sea, a^2 / 2 is the
	// variance Hs^2 / 16.
	const double pressure = in.rho_g * in.hs * in.hs / 16.0 * share;
	for (const WaterlineSegment &s : *in.waterline) {
		const double h = std::hypot(s.normal.x, s.normal.z);
		if (h < 0.2) {
			continue; // deck or bottom awash
		}
		const Vec3 n{ s.normal.x / h, 0.0, s.normal.z / h };
		const double facing = dot(in.direction, n);
		if (facing >= 0.0) {
			continue; // lee side
		}
		const Vec3 f = n * (-pressure * facing * facing * std::hypot(s.b.x - s.a.x, s.b.z - s.a.z));
		const Vec3 r = (s.a + s.b) * 0.5 - in.centre_of_mass;
		force += f;
		torque.y += r.z * f.x - r.x * f.z;
	}
}

} // namespace marisim::physics
