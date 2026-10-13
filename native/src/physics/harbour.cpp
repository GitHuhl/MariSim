#include "harbour.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

double contact_forces(const ocean::ObstacleField &field, const ContactSettings &s, const std::vector<Vec3> &vertices,
		const std::vector<Vec3> &velocities, const Vec3 &com, double body_mass, Vec3 &force, Vec3 &torque) {
	struct Contact {
		size_t i;
		Vec3 n;
		double pen, k, mu;
	};
	std::vector<Contact> contacts;
	const double e = field.cell_size();
	for (size_t i = 0; i < vertices.size(); ++i) {
		const Vec3 &p = vertices[i];
		const ocean::ObstacleSample o = field.sample(p.x, p.z);
		// Inside a quay/rock footprint (exact signed distance; the interpolated depth would put
		// the face up to a cell late) and below its top: push out toward the water.
		const double top = o.cell_depth <= 0.0f ? -double(o.cell_depth) : 2.0;
		if (o.distance < 0.0f && p.y < top) {
			const double nx = field.sample(p.x + e, p.z).distance - field.sample(p.x - e, p.z).distance;
			const double nz = field.sample(p.x, p.z + e).distance - field.sample(p.x, p.z - e).distance;
			const double nn = std::hypot(nx, nz);
			if (nn > 0.0) {
				contacts.push_back({ i, { nx / nn, 0.0, nz / nn }, -double(o.distance), o.material == 1 ? s.fender_stiffness : s.stiffness, s.friction });
			}
		} else if (o.distance >= 0.0f && o.depth > 0.0f && p.y < -double(o.depth)) {
			// Below the seabed: grounding.
			contacts.push_back({ i, { 0.0, 1.0, 0.0 }, -double(o.depth) - p.y, s.seabed_stiffness, s.seabed_friction });
		}
	}
	double deepest = 0.0;
	const double mass_share = body_mass / std::max<size_t>(1, contacts.size());
	for (const Contact &c : contacts) {
		const Vec3 &p = vertices[c.i];
		const Vec3 &v = velocities[c.i];
		deepest = std::max(deepest, c.pen);
		const double vn = dot(v, c.n);
		const double damping = 2.0 * s.damping_ratio * std::sqrt(c.k * mass_share);
		const double fn = std::max(0.0, c.k * c.pen - damping * vn);
		Vec3 f = c.n * fn;
		const Vec3 vt = v - c.n * vn;
		const double vtl = length(vt);
		if (vtl > 1e-9) {
			// Coulomb friction, regularised below 5 cm/s so a resting hull doesn't chatter.
			f -= vt * (c.mu * fn * std::min(1.0, vtl / 0.05) / vtl);
		}
		force += f;
		torque += cross(p - com, f);
	}
	return deepest;
}

} // namespace marisim::physics
