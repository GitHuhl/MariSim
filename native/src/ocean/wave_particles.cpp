#include "wave_particles.h"

#include <algorithm>
#include <cmath>

namespace marisim::ocean {

namespace {

constexpr double TWO_PI = 6.283185307179586;
// Kelvin cusp: waves whose crests make 54.74 deg with the track travel at 35.26 deg to it.
const double CUSP_COS = std::sqrt(2.0 / 3.0);
const double CUSP_SIN = std::sqrt(1.0 / 3.0);

} // namespace

double WaveParticleField::group_speed(const WaveParticle &p, double gravity) {
	// Deep water: c = sqrt(g / k), group speed c / 2.
	return 0.5 * std::sqrt(gravity * p.wavelength / TWO_PI);
}

void WaveParticleField::centre(const WaveParticle &p, double time, double &x, double &z) const {
	const double s = group_speed(p, settings.gravity) * (time - p.t0);
	x = p.ox + p.dx * s;
	z = p.oz + p.dz * s;
}

double WaveParticleField::front_width(const WaveParticle &p, double time) const {
	return p.width + p.spread * group_speed(p, settings.gravity) * std::max(0.0, time - p.t0);
}

double WaveParticleField::amplitude(const WaveParticle &p, double time) const {
	const double age = std::max(0.0, time - p.t0);
	return p.amplitude * std::sqrt(p.width / front_width(p, time)) * std::exp(-settings.damping * age);
}

double WaveParticleField::phase_at_centre(const WaveParticle &p, double time) const {
	// phase(x, t) = phase0 + k (x - o) . d - omega (t - t0); at the centre (x - o) . d = cg age
	// with k cg = omega / 2 in deep water.
	const double k = TWO_PI / p.wavelength, omega = std::sqrt(settings.gravity * k);
	return p.phase0 - 0.5 * omega * (time - p.t0);
}

double WaveParticleField::reflection(const ObstacleMaterial &m, double cg) {
	return std::exp(-m.absorption * (2.0 / 3.0) * m.band / std::max(cg, 1e-6));
}

void WaveParticleField::add(const WaveParticle &p) {
	if (int(list.size()) < settings.max_particles) {
		list.push_back(p);
	}
}

void WaveParticleField::emit_kelvin(const KelvinSource &src, double time, double dt) {
	const double u = src.speed;
	if (u < 0.5 || dt <= 0.0) {
		return;
	}
	const double g = settings.gravity;
	const double c = u * CUSP_COS; // phase speed of the cusp waves
	const double k = g / (c * c);
	const double wavelength = TWO_PI / k;
	const double cg = 0.5 * c;
	// Cusp wave amplitude near the hull: thin-ship scaling (draft x beam / length) growing
	// with the Froude number; calibrated against the eWave grid at Fr 0.28 and checked at 0.37
	// (unit test).
	const double fr = u / std::sqrt(g * std::max(src.length, 1.0));
	const double target = 4.6 * src.draft * (src.beam / std::max(src.length, 1.0)) * fr * src.amplitude_scale;
	// Consecutive packets of a train sit dt * cg apart along their direction; Gaussian
	// envelopes of sigma `length` overlapping at that spacing sum to length sqrt(2 pi) / spacing.
	const double length = wavelength;
	const double spacing = cg * dt;
	const double per_packet = target * spacing / (length * std::sqrt(TWO_PI));
	for (int side = -1; side <= 1; side += 2) {
		WaveParticle p;
		p.ox = src.x;
		p.oz = src.z;
		p.t0 = time;
		// Rotate the heading by +-35.26 deg in the horizontal plane (outward on each side).
		p.dx = src.heading_x * CUSP_COS - side * src.heading_z * CUSP_SIN;
		p.dz = src.heading_z * CUSP_COS + side * src.heading_x * CUSP_SIN;
		p.spread = 0.25;
		p.width = std::max(0.5 * src.length, 2.0 * wavelength);
		p.amplitude = per_packet;
		p.wavelength = wavelength;
		p.length = length;
		p.phase0 = 0.0; // crest at the bow: the pattern is stationary in the ship's frame
		p.overlap = length * std::sqrt(TWO_PI) / spacing;
		add(p);
	}
}

void WaveParticleField::update(double time, const ObstacleField *obstacles) {
	std::vector<WaveParticle> next;
	next.reserve(list.size());
	for (const WaveParticle &p : list) {
		const double age = time - p.t0;
		const double a = amplitude(p, time);
		if (age > settings.max_age || a * p.overlap < settings.min_amplitude) {
			continue;
		}
		double cx, cz;
		centre(p, time, cx, cz);
		if (obstacles != nullptr && obstacles->finalized()) {
			const ObstacleSample o = obstacles->sample(cx, cz);
			if (o.depth < settings.reflect_depth) {
				// Shore normal: gradient of the signed distance (points into the water).
				const double e = obstacles->cell_size();
				const double nx = obstacles->sample(cx + e, cz).distance - obstacles->sample(cx - e, cz).distance;
				const double nz = obstacles->sample(cx, cz + e).distance - obstacles->sample(cx, cz - e).distance;
				const double nn = std::hypot(nx, nz);
				const double dn = nn > 0.0 ? (p.dx * nx + p.dz * nz) / nn : -1.0;
				if (dn < 0.0 && nn > 0.0) {
					const double r = (o.material >= 0 && size_t(o.material) < obstacles->materials.size())
							? reflection(obstacles->materials[o.material], group_speed(p, settings.gravity))
							: 1.0;
					if (a * r * p.overlap < settings.min_amplitude) {
						continue; // absorbed
					}
					WaveParticle q = p;
					q.dx = p.dx - 2.0 * dn * nx / nn;
					q.dz = p.dz - 2.0 * dn * nz / nn;
					q.ox = cx;
					q.oz = cz;
					q.t0 = time;
					q.phase0 = phase_at_centre(p, time);
					q.width = front_width(p, time);
					q.amplitude = a * r;
					q.bounces = p.bounces + 1;
					next.push_back(q);
					continue;
				}
			}
		}
		const double w = front_width(p, time);
		if (w > settings.max_width && p.generation < settings.max_generation && int(next.size()) + 3 < settings.max_particles) {
			// Three children side by side along the front, fanning out over the parent's spread.
			const double px = -p.dz, pz = p.dx; // across the front
			for (int c = -1; c <= 1; ++c) {
				WaveParticle q = p;
				const double turn = c * p.spread / 3.0;
				q.dx = p.dx * std::cos(turn) - p.dz * std::sin(turn);
				q.dz = p.dz * std::cos(turn) + p.dx * std::sin(turn);
				q.ox = cx + px * c * w / 3.0;
				q.oz = cz + pz * c * w / 3.0;
				q.t0 = time;
				q.phase0 = phase_at_centre(p, time);
				q.width = w / 3.0;
				q.spread = p.spread / 3.0;
				q.amplitude = a; // energy A^2 w is shared: 3 x A^2 (w / 3)
				q.generation = p.generation + 1;
				next.push_back(q);
			}
			continue;
		}
		next.push_back(p);
	}
	list.swap(next);
}

double WaveParticleField::height(double x, double z, double time) const {
	double h = 0.0;
	for (const WaveParticle &p : list) {
		double cx, cz;
		centre(p, time, cx, cz);
		const double rx = x - cx, rz = z - cz;
		const double s = rx * p.dx + rz * p.dz, n = -rx * p.dz + rz * p.dx;
		const double sw = 0.5 * front_width(p, time);
		if (std::abs(s) > 4.0 * p.length || std::abs(n) > 4.0 * sw) {
			continue;
		}
		const double k = TWO_PI / p.wavelength;
		h += amplitude(p, time) * std::cos(k * s + phase_at_centre(p, time)) * std::exp(-0.5 * s * s / (p.length * p.length)) *
				std::exp(-0.5 * n * n / (sw * sw));
	}
	return h;
}

} // namespace marisim::ocean
