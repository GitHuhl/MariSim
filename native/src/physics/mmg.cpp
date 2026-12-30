#include "mmg.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

void mmg_added_mass(const MmgCoefficients &c, double length, double draft, double rho, double &mx, double &my, double &jz) {
	const double q = 0.5 * rho * length * length * draft;
	mx = c.mx * q;
	my = c.my * q;
	jz = c.Jz * q * length * length;
}

void add_skeg(MmgCoefficients &c, double area) {
	const double f = 2.5 * area; // lift slope of a low fin
	const double x = -0.5; // at the stern: it meets the water at v + x r
	c.Yv -= f;
	c.Yr -= f * x;
	c.Nv -= f * x;
	c.Nr -= f * x * x;
}

double shaft_thrust(const MmgCoefficients &c, double u, double rpm, double length, double rho) {
	const double n = rpm / 60.0, D = c.prop_diameter * length;
	if (std::abs(n) < 1e-6) {
		return 0.0;
	}
	const double j = std::abs(u * (1.0 - c.wP0)) / (std::abs(n) * D);
	const double kt = std::max(0.0, c.k0 + c.k1 * j + c.k2 * j * j);
	return (n > 0.0 ? 1.0 : -0.7) * rho * n * n * D * D * D * D * kt;
}

double shaft_power(const MmgCoefficients &c, double u, double rpm, double length, double rho) {
	const double n = std::abs(rpm) / 60.0, D = c.prop_diameter * length;
	if (n < 1e-6) {
		return 0.0;
	}
	const double j = std::abs(u * (1.0 - c.wP0)) / (n * D);
	const double kt = std::max(0.0, c.k0 + c.k1 * j + c.k2 * j * j);
	return 2.0 * M_PI * (0.0066 + 0.089 * kt) * rho * n * n * n * D * D * D * D * D;
}

MmgOutput mmg_forces(const MmgCoefficients &c, const MmgInput &in) {
	MmgOutput out;
	const double L = in.length, d = in.draft, rho = in.rho;
	const double u = in.u, v = in.v, r = in.r;
	const double rl = r * L;
	// Speed scale. MMG is a cruising-speed model; at very low speed (turning on the spot with
	// tugs) keep U above the yaw-induced speed so the polynomial terms stay bounded.
	const double U = std::max({ std::hypot(u, v), 0.5 * std::abs(rl), 0.05 });
	const double beta = std::atan2(-v, std::max(std::abs(u), 1e-6)); // drift angle
	const double rp = rl / U;

	// Hull, in dimensional form (U^2 v'^a r'^b = v^a (rL)^b U^(2-a-b)).
	const double qf = 0.5 * rho * L * d, qm = qf * L;
	double X = qf * (-c.R0 * u * std::abs(u) + c.Xvv * v * v + c.Xvr * v * rl + c.Xrr * rl * rl + c.Xvvvv * v * v * v * v / (U * U));
	double Y = qf * (c.Yv * v * U + c.Yr * rl * U + (c.Yvvv * v * v * v + c.Yvvr * v * v * rl + c.Yvrr * v * rl * rl + c.Yrrr * rl * rl * rl) / U);
	double N = qm * (c.Nv * v * U + c.Nr * rl * U + (c.Nvvv * v * v * v + c.Nvvr * v * v * rl + c.Nvrr * v * rl * rl + c.Nrrr * rl * rl * rl) / U);
	// Large drift or yaw-dominated motion: crossflow drag (16 strips, midship x in [-L/2, L/2],
	// + forward).
	const double drift = std::atan2(std::max(std::abs(v), 0.5 * std::abs(rl)), std::abs(u));
	const double t = std::clamp((drift - 0.35) / 0.35, 0.0, 1.0);
	const double blend = t * t * (3.0 - 2.0 * t);
	if (blend > 0.0) {
		double yc = 0.0, nc = 0.0;
		constexpr int STRIPS = 16;
		const double dx = L / STRIPS;
		for (int k = 0; k < STRIPS; ++k) {
			const double x = -0.5 * L + (k + 0.5) * dx;
			const double vl = v + x * r;
			yc += vl * (std::abs(vl) + c.crossflow_v0) * dx;
			nc += vl * (std::abs(vl) + c.crossflow_v0) * x * dx;
		}
		const double q = 0.5 * rho * d * c.crossflow_cd;
		X = (1.0 - blend) * X + blend * (-qf * c.R0 * u * std::abs(u));
		Y = (1.0 - blend) * Y + blend * (-q * yc);
		N = (1.0 - blend) * N + blend * (-q * nc);
	}
	out.X = X;
	out.Y = Y;
	out.N = N;

	// Propeller.
	const double D = c.prop_diameter * L;
	const double n = in.rpm / 60.0; // rev/s
	const double beta_p = beta - c.xP * rp;
	const double c2 = beta_p > 0.0 ? c.C2_pos : c.C2_neg;
	const double wp = 1.0 - (1.0 - c.wP0) * (1.0 + (1.0 - std::exp(-c.C1 * std::abs(beta_p))) * (c2 - 1.0));
	const double up = u * (1.0 - wp); // advance speed
	double kt = 0.0;
	if (std::abs(n) > 1e-6) {
		const double j = std::abs(up) / (std::abs(n) * D);
		kt = std::max(0.0, c.k0 + c.k1 * j + c.k2 * j * j);
		// Astern (n < 0): a fixed-pitch propeller gives roughly 70 % of its ahead thrust.
		out.thrust = (n > 0.0 ? 1.0 : -0.7) * rho * n * n * D * D * D * D * kt;
	}
	out.X += (1.0 - c.tP) * out.thrust;

	// Rudder: inflow from the propeller slipstream (ahead only) and the hull's drift/yaw.
	const double eta = c.hub_ratio;
	const double beta_r = beta - c.lR * rp;
	const double gamma = beta_r < 0.0 ? c.gamma_neg : c.gamma_pos;
	const double vr = U * gamma * beta_r;
	const double f_alpha = 6.13 * c.aspect / (c.aspect + 2.25);
	const double area = c.rudder_area * L * d;
	const auto normal_force = [&](double rps, double diameter, double thrust_coefficient) {
		double ur = c.epsilon * up;
		if (rps > 0.0 && diameter > 0.0) {
			const double slip = std::sqrt(std::max(0.0, up * up + 8.0 * thrust_coefficient * rps * rps * diameter * diameter / M_PI));
			const double a = up + c.kappa * (slip - up);
			ur = c.epsilon * std::sqrt(eta * a * a + (1.0 - eta) * up * up);
		}
		// The water's speed across the blade, times its speed: against the blade's own motion, ahead or astern.
		return 0.5 * rho * area * f_alpha * std::hypot(ur, vr) * (ur * std::sin(in.rudder) - vr * std::cos(in.rudder));
	};
	double fn = 0.0;
	if (in.rudders.empty()) {
		fn = normal_force(n, D, kt);
	}
	for (const RudderFlow &r_flow : in.rudders) {
		const double rps = r_flow.rpm / 60.0;
		double k = 0.0;
		if (rps > 1e-6 && r_flow.diameter > 0.0) {
			const double j = std::abs(up) / (rps * r_flow.diameter);
			k = std::max(0.0, c.k0 + c.k1 * j + c.k2 * j * j);
		}
		fn += r_flow.share * normal_force(rps, r_flow.diameter, k);
	}
	out.rudder_force = fn;
	out.X += -(1.0 - c.tR) * fn * std::sin(in.rudder);
	out.Y += -(1.0 + c.aH) * fn * std::cos(in.rudder);
	out.N += -(c.xR * L + c.aH * c.xH * L) * fn * std::cos(in.rudder);
	return out;
}

} // namespace marisim::physics
