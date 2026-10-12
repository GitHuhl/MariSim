#include "harbour.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

double contact_forces(const ocean::ObstacleField &field, const ContactSettings &s, const std::vector<Vec3> &vertices,
		const std::vector<Vec3> &velocities, const Vec3 &com, double mass_per_vertex, Vec3 &force, Vec3 &torque) {
	double deepest = 0.0;
	const double e = field.cell_size();
	for (size_t i = 0; i < vertices.size(); ++i) {
		const Vec3 &p = vertices[i];
		const Vec3 &v = velocities[i];
		const ocean::ObstacleSample o = field.sample(p.x, p.z);
		Vec3 n;
		double pen = 0.0, k = s.stiffness, mu = s.friction;
		if (o.depth <= 0.0f && p.y < -double(o.depth)) {
			// Inside a quay/rock below its top: push out toward the water.
			const double nx = field.sample(p.x + e, p.z).distance - field.sample(p.x - e, p.z).distance;
			const double nz = field.sample(p.x, p.z + e).distance - field.sample(p.x, p.z - e).distance;
			const double nn = std::hypot(nx, nz);
			if (nn <= 0.0) {
				continue;
			}
			n = { nx / nn, 0.0, nz / nn };
			pen = -double(o.distance);
			k = o.material == 1 ? s.fender_stiffness : s.stiffness;
		} else if (o.depth > 0.0f && p.y < -double(o.depth)) {
			// Below the seabed: grounding.
			n = { 0.0, 1.0, 0.0 };
			pen = -double(o.depth) - p.y;
			k = s.seabed_stiffness;
			mu = s.seabed_friction;
		}
		if (pen <= 0.0) {
			continue;
		}
		deepest = std::max(deepest, pen);
		const double vn = dot(v, n);
		const double c = 2.0 * s.damping_ratio * std::sqrt(k * mass_per_vertex);
		const double fn = std::max(0.0, k * pen - c * vn);
		Vec3 f = n * fn;
		const Vec3 vt = v - n * vn;
		const double vtl = length(vt);
		if (vtl > 1e-9) {
			// Coulomb friction, regularised below 5 cm/s so a resting hull doesn't chatter.
			f -= vt * (mu * fn * std::min(1.0, vtl / 0.05) / vtl);
		}
		force += f;
		torque += cross(p - com, f);
	}
	return deepest;
}

} // namespace marisim::physics
