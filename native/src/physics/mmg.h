#pragma once
// Manoeuvring forces (plan step 9): the MMG standard method (Yasukawa & Yoshimura, "Introduction
// of MMG standard method for ship maneuvering predictions", J. Mar. Sci. Technol. 20, 2015).
// Surge, sway and yaw forces of the hull, propeller and rudder from the horizontal motion
// (u, v, r) in the hull's frame, plus the added masses m_x, m_y and added yaw inertia J_z.
// Default coefficients: KVLCC2 (the paper's Table 2/3), non-dimensional, so they scale to any
// hull's L, B, d; a generic fallback until vessel packs give their own.
//
// Conventions here: hull frame +x starboard, +z aft (bow toward -z), yaw r positive turning to
// starboard (bow toward +x). MMG's own frame (x forward, y starboard) is mapped internally.
// Pure C++, deterministic.

#include "math.h"

#include <vector>

namespace marisim::physics {

struct MmgCoefficients {
	// Hull (non-dimensional, forces / (0.5 rho L d U^2), moments / (0.5 rho L^2 d U^2)).
	double R0 = 0.022; // resistance at v = r = 0
	double Xvv = -0.040, Xvr = 0.002, Xrr = 0.011, Xvvvv = 0.771;
	double Yv = -0.315, Yr = 0.083, Yvvv = -1.607, Yvvr = 0.379, Yvrr = -0.391, Yrrr = 0.008;
	double Nv = -0.137, Nr = -0.049, Nvvv = -0.030, Nvvr = -0.294, Nvrr = 0.055, Nrrr = -0.013;
	// Added masses (/ 0.5 rho L^2 d) and added yaw inertia (/ 0.5 rho L^4 d).
	double mx = 0.022, my = 0.223, Jz = 0.011;
	// Propeller.
	double tP = 0.220; // thrust deduction
	double wP0 = 0.40; // wake fraction at the propeller in straight motion
	// (1 - wP) / (1 - wP0) = 1 + (1 - exp(-C1 |beta_P|)) (C2 - 1), C2 by the sign of beta_P.
	double C1 = 2.0, C2_pos = 1.6, C2_neg = 1.1;
	double k0 = 0.2931, k1 = -0.2753, k2 = -0.1385; // K_T(J) = k0 + k1 J + k2 J^2
	double xP = -0.48; // propeller position / L (from midship, + forward)
	// Rudder.
	double tR = 0.387, aH = 0.312, xH = -0.464;
	double epsilon = 1.09, kappa = 0.50, lR = -0.710;
	double gamma_neg = 0.395, gamma_pos = 0.640; // flow straightening for beta_R < 0, > 0
	double xR = -0.5; // rudder position / L
	double aspect = 1.827; // rudder aspect ratio (lift slope f_alpha = 6.13 L / (L + 2.25))
	double rudder_area = 1.0 / 46.8; // A_R / (L d)
	double prop_diameter = 0.0308; // D_P / L
	double hub_ratio = 0.626; // eta = D_P / rudder span
	// Large drift (tug work, berthing, a ship pushed sideways): the hull polynomials hold for
	// drift angles up to ~30 deg; beyond, the hull forces blend (over 20..40 deg) into strip-
	// theory crossflow drag: Y, N = -1/2 rho d Cd integral (v + x r)|v + x r| (1, x) dx.
	double crossflow_cd = 0.9;
	// Linear floor of the crossflow drag, v (|v| + v0): radiation and viscous damping that make a
	// barely-moving hull's sway and yaw creep die out.
	double crossflow_v0 = 0.1; // m/s
};

// One of several rudders: its share of the rudder area, and the propeller whose wash it stands in.
struct RudderFlow {
	double share = 1.0;
	double rpm = 0.0;
	double diameter = 0.0; // m; 0: no propeller in front of it
};

struct MmgInput {
	double u = 0.0; // surge speed, m/s (+ forward)
	double v = 0.0; // sway speed, m/s (+ starboard)
	double r = 0.0; // yaw rate, rad/s (+ bow to starboard)
	double rpm = 0.0; // propeller revolutions per minute (+ ahead)
	double rudder = 0.0; // rad (+ trailing edge to starboard: turns the bow to starboard)
	std::vector<RudderFlow> rudders; // empty: one, in the wash of the propeller at rpm
	double length = 100.0, draft = 5.0; // m
	double rho = 1025.0;
};

struct MmgOutput {
	double X = 0.0, Y = 0.0, N = 0.0; // surge (+fwd), sway (+stbd) N, yaw (+stbd) N m, about midship
	double thrust = 0.0; // N (propeller, before thrust deduction)
	double rudder_force = 0.0; // N normal to the rudder
};

// Adds a fixed fin under the stern, `area` / (L d), to the hull coefficients. Short, beamy hulls
// need one to hold a course: boats with outboards have a skeg or a V-shaped bottom that does this.
void add_skeg(MmgCoefficients &c, double area);

MmgOutput mmg_forces(const MmgCoefficients &c, const MmgInput &in);

// Thrust (N) of one propeller of the coefficients' diameter at `rpm`, advancing at surge `u`
// (straight-ahead wake fraction): for twin screws, each shaft on its own.
double shaft_thrust(const MmgCoefficients &c, double u, double rpm, double length, double rho);

// Power (W) it takes to turn that propeller, from its torque. K_Q follows K_T closely (Wageningen B4
// at pitch ratio 0.8: K_Q = 0.0066 + 0.089 K_T).
double shaft_power(const MmgCoefficients &c, double u, double rpm, double length, double rho);

// Added masses (kg) and added yaw inertia (kg m^2) of a hull of length L and draft d.
void mmg_added_mass(const MmgCoefficients &c, double length, double draft, double rho, double &mx, double &my, double &jz);

} // namespace marisim::physics
