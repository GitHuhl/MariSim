#include "mesh_hull.h"

#include "world.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace marisim::physics {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();

Vec3 rotate_y(const Vec3 &v, double yaw) {
	const double c = std::cos(yaw), s = std::sin(yaw);
	return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c };
}

// Triangles in a frame where the length runs along z, with fast per-ray queries.
class RayCaster {
public:
	explicit RayCaster(const std::vector<Vec3> &tris) :
			t(tris) {
		for (size_t i = 0; i + 2 < t.size(); i += 3) {
			Box b;
			b.y0 = std::min({ t[i].y, t[i + 1].y, t[i + 2].y });
			b.y1 = std::max({ t[i].y, t[i + 1].y, t[i + 2].y });
			b.z0 = std::min({ t[i].z, t[i + 1].z, t[i + 2].z });
			b.z1 = std::max({ t[i].z, t[i + 1].z, t[i + 2].z });
			boxes.push_back(b);
		}
	}

	// Outermost x where the line {y, z} (parallel to x) crosses the model. false if it misses.
	bool span(double y, double z, double &x_min, double &x_max) const {
		x_min = INF;
		x_max = -INF;
		for (size_t k = 0; k < boxes.size(); ++k) {
			const Box &b = boxes[k];
			if (y < b.y0 || y > b.y1 || z < b.z0 || z > b.z1) {
				continue;
			}
			const Vec3 &a = t[3 * k], &p = t[3 * k + 1], &c = t[3 * k + 2];
			// Barycentric coordinates of (y, z) in the triangle projected onto the yz plane.
			const double d = (p.y - a.y) * (c.z - a.z) - (c.y - a.y) * (p.z - a.z);
			if (std::abs(d) < 1e-14) {
				continue;
			}
			const double u = ((y - a.y) * (c.z - a.z) - (c.y - a.y) * (z - a.z)) / d;
			const double v = ((p.y - a.y) * (z - a.z) - (y - a.y) * (p.z - a.z)) / d;
			if (u < 0.0 || v < 0.0 || u + v > 1.0) {
				continue;
			}
			const double x = a.x + u * (p.x - a.x) + v * (c.x - a.x);
			x_min = std::min(x_min, x);
			x_max = std::max(x_max, x);
		}
		return x_min <= x_max;
	}

private:
	struct Box {
		double y0, y1, z0, z1;
	};
	const std::vector<Vec3> &t;
	std::vector<Box> boxes;
};

void bounds_of(const std::vector<Vec3> &v, Vec3 &lo, Vec3 &hi) {
	lo = { INF, INF, INF };
	hi = { -INF, -INF, -INF };
	for (const Vec3 &p : v) {
		lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) };
		hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) };
	}
}

double yaw_for_bow(BowAxis bow) {
	// Rotation about +Y taking the bow direction to -Z.
	switch (bow) {
		case BowAxis::PlusX:
			return 0.5 * M_PI;
		case BowAxis::MinusX:
			return -0.5 * M_PI;
		case BowAxis::PlusZ:
			return M_PI;
		default:
			return 0.0;
	}
}

// Mean width over a few stations at one end, sampled low on the hull (below the waterline).
double end_width(const RayCaster &rc, const Vec3 &lo, const Vec3 &hi, double y, bool at_min_z) {
	const double len = hi.z - lo.z;
	double sum = 0.0;
	for (int k = 1; k <= 3; ++k) {
		const double f = 0.03 * k;
		const double z = at_min_z ? lo.z + f * len : hi.z - f * len;
		double a, b;
		if (rc.span(y, z, a, b)) {
			sum += b - a;
		}
	}
	return sum;
}

} // namespace

MeshHullResult hull_from_triangles(const std::vector<Vec3> &triangles, const MeshHullOptions &opt) {
	MeshHullResult r;
	if (triangles.size() < 3 || triangles.size() % 3 != 0) {
		r.error = "no triangles";
		return r;
	}
	std::vector<Vec3> model(triangles.size());
	for (size_t i = 0; i < triangles.size(); ++i) {
		model[i] = triangles[i] * opt.scale;
	}
	Vec3 mlo, mhi;
	bounds_of(model, mlo, mhi);
	r.model_height = mhi.y - mlo.y;

	// Length axis and bow (see the header). Candidate: the longer horizontal axis, bow at its + end.
	BowAxis bow = opt.bow;
	if (bow == BowAxis::Auto) {
		bow = (mhi.x - mlo.x) > (mhi.z - mlo.z) ? BowAxis::PlusX : BowAxis::PlusZ;
		std::vector<Vec3> rot(model.size());
		for (size_t i = 0; i < model.size(); ++i) {
			rot[i] = rotate_y(model[i], yaw_for_bow(bow));
		}
		Vec3 lo, hi;
		bounds_of(rot, lo, hi);
		const RayCaster rc(rot);
		const double y = lo.y + 0.15 * (hi.y - lo.y);
		const double w_bow = end_width(rc, lo, hi, y, true); // candidate bow is now at -Z
		const double w_stern = end_width(rc, lo, hi, y, false);
		const bool along_x = bow == BowAxis::PlusX;
		if (std::abs(w_bow - w_stern) >= 0.05 * std::max(w_bow, w_stern)) {
			r.finer_end = w_bow < w_stern ? bow : (along_x ? BowAxis::MinusX : BowAxis::MinusZ);
		}
		if (along_x) {
			r.bow_guessed = r.finer_end == BowAxis::Auto;
			if (!r.bow_guessed) {
				bow = r.finer_end;
			}
		}
	}
	r.bow = bow;
	r.yaw = yaw_for_bow(bow);
	std::vector<Vec3> v(model.size());
	for (size_t i = 0; i < model.size(); ++i) {
		v[i] = rotate_y(model[i], r.yaw);
	}
	Vec3 lo, hi;
	bounds_of(v, lo, hi);
	const RayCaster rc(v);

	// Deck: scanning up from the level with the largest footprint, the first level where the
	// footprint falls below half of it (into the superstructure, or above an open hull).
	double deck_y = opt.deck_y >= 0.0 ? lo.y + opt.deck_y * opt.scale : hi.y;
	if (opt.deck_y < 0.0) {
		const int ny = 60, nz = 40;
		std::vector<double> area(ny, 0.0);
		for (int j = 0; j < ny; ++j) {
			const double y = lo.y + (j + 0.5) * (hi.y - lo.y) / ny;
			for (int i = 0; i < nz; ++i) {
				double a, b;
				if (rc.span(y, lo.z + (i + 0.5) * (hi.z - lo.z) / nz, a, b)) {
					area[j] += b - a;
				}
			}
		}
		const int jmax = int(std::max_element(area.begin(), area.end()) - area.begin());
		for (int j = jmax + 1; j < ny; ++j) {
			if (area[j] < 0.5 * area[jmax]) {
				deck_y = lo.y + j * (hi.y - lo.y) / ny;
				break;
			}
		}
	}
	const double keel_y = lo.y;
	if (deck_y - keel_y < 1e-3) {
		r.error = "could not find a hull below the deck";
		return r;
	}

	// Length of the hull part (below the deck).
	double z0 = INF, z1 = -INF, x0 = INF, x1 = -INF;
	for (size_t i = 0; i + 2 < v.size(); i += 3) {
		const double ylo = std::min({ v[i].y, v[i + 1].y, v[i + 2].y });
		if (ylo > deck_y) {
			continue;
		}
		for (int k = 0; k < 3; ++k) {
			z0 = std::min(z0, v[i + k].z);
			z1 = std::max(z1, v[i + k].z);
		}
	}

	// Loft: ring per station (port: deck -> keel, starboard: keel -> deck).
	const int ns = std::max(3, opt.stations), nl = std::max(2, opt.levels);
	const double dz = (z1 - z0) / (ns - 1), dy = (deck_y - keel_y) / (nl - 1);
	std::vector<double> xs_port(size_t(ns) * nl), xs_stbd(size_t(ns) * nl);
	std::vector<bool> hit(size_t(ns) * nl);
	for (int i = 0; i < ns; ++i) {
		// Sample just inside the ends, keel and deck so the outermost rays still hit.
		const double z = std::clamp(z0 + i * dz, z0 + 0.25 * dz, z1 - 0.25 * dz);
		for (int j = 0; j < nl; ++j) {
			const double y = std::clamp(keel_y + j * dy, keel_y + 0.25 * dy, deck_y - 0.25 * dy);
			double a, b;
			const size_t k = size_t(i) * nl + j;
			hit[k] = rc.span(y, z, a, b);
			xs_port[k] = a;
			xs_stbd[k] = b;
			if (hit[k]) {
				x0 = std::min(x0, a);
				x1 = std::max(x1, b);
			}
		}
	}
	if (!(x0 < x1)) {
		r.error = "the model has no hull surfaces below the deck";
		return r;
	}
	const double xc = 0.5 * (x0 + x1);
	const double zc = 0.5 * (z0 + z1);
	// A ship is the same on both sides, but her triangles seldom are: a twisted quad split along one
	// diagonal to port and the same one to starboard leaves the sides some centimetres apart, enough
	// to give a small boat a list. Make nearly equal sides equal.
	double uneven = 0.0;
	for (size_t k = 0; k < hit.size(); ++k) {
		uneven = hit[k] ? std::max(uneven, std::abs(xs_port[k] + xs_stbd[k] - 2.0 * xc)) : uneven;
	}
	if (uneven < 0.05 * (x1 - x0)) {
		for (size_t k = 0; k < hit.size(); ++k) {
			const double half = 0.5 * (xs_stbd[k] - xs_port[k]);
			xs_port[k] = xc - half;
			xs_stbd[k] = xc + half;
		}
	}

	HullMesh &h = r.hull;
	const int ring = 2 * nl;
	for (int i = 0; i < ns; ++i) {
		const double z = z0 + i * dz - zc;
		for (int q = 0; q < ring; ++q) {
			const bool port = q < nl;
			const int j = port ? nl - 1 - q : q - nl;
			const size_t k = size_t(i) * nl + j;
			const double x = hit[k] ? (port ? xs_port[k] : xs_stbd[k]) - xc : 0.0;
			h.vertices.push_back({ x, j * dy, z });
		}
	}
	auto idx = [&](int i, int q) { return i * ring + q; };
	for (int i = 0; i + 1 < ns; ++i) {
		for (int q = 0; q + 1 < ring; ++q) {
			const int a = idx(i, q), b = idx(i, q + 1), c = idx(i + 1, q + 1), d = idx(i + 1, q);
			if (q < nl) {
				h.indices.insert(h.indices.end(), { a, b, c, a, c, d });
			} else { // starboard: the mirror image, diagonals too
				h.indices.insert(h.indices.end(), { a, b, d, b, c, d });
			}
		}
		const int a = idx(i, 0), b = idx(i + 1, 0), c = idx(i + 1, ring - 1), d = idx(i, ring - 1);
		h.indices.insert(h.indices.end(), { a, b, c, a, c, d }); // deck
	}
	// End caps: fan from the ring's centroid, wound to face out of the hull (-Z bow, +Z stern).
	for (int end = 0; end < 2; ++end) {
		const int i = end == 0 ? 0 : ns - 1;
		Vec3 c;
		for (int q = 0; q < ring; ++q) {
			c += h.vertices[idx(i, q)];
		}
		const int centre = int(h.vertices.size());
		h.vertices.push_back(c / ring);
		Vec3 area;
		std::vector<int> fan;
		for (int q = 0; q < ring; ++q) {
			const int a = idx(i, q), b = idx(i, (q + 1) % ring);
			fan.insert(fan.end(), { centre, a, b });
			area += cross(h.vertices[a] - h.vertices[centre], h.vertices[b] - h.vertices[centre]);
		}
		const bool flip = (end == 0) ? area.z > 0.0 : area.z < 0.0;
		for (size_t t = 0; t < fan.size(); t += 3) {
			h.indices.insert(h.indices.end(), { fan[t], flip ? fan[t + 2] : fan[t + 1], flip ? fan[t + 1] : fan[t + 2] });
		}
	}
	// Drop degenerate triangles (collapsed rings where a ray missed).
	std::vector<int> kept;
	for (size_t t = 0; t + 2 < h.indices.size(); t += 3) {
		const Vec3 &p = h.vertices[h.indices[t]], &q = h.vertices[h.indices[t + 1]], &s = h.vertices[h.indices[t + 2]];
		if (length(cross(q - p, s - p)) > 1e-10) {
			kept.insert(kept.end(), { h.indices[t], h.indices[t + 1], h.indices[t + 2] });
		}
	}
	h.indices = kept;
	if (h.volume() < 0.0) {
		h.flip_winding();
	}

	r.offset = { -xc, -keel_y, -zc };

	if (opt.keep_if_closed && v.size() / 3 <= size_t(opt.max_kept_triangles)) {
		// Weld the soup (exact positions) and keep it if it is a closed surface.
		HullMesh kept_mesh;
		std::map<std::tuple<double, double, double>, int> ids;
		for (const Vec3 &p : v) {
			const Vec3 q = p + r.offset;
			const auto key = std::make_tuple(q.x, q.y, q.z);
			auto it = ids.find(key);
			if (it == ids.end()) {
				it = ids.emplace(key, int(kept_mesh.vertices.size())).first;
				kept_mesh.vertices.push_back(q);
			}
			kept_mesh.indices.push_back(it->second);
		}
		if (kept_mesh.closure_error() < 1e-6 && std::abs(kept_mesh.volume()) > 0.0) {
			if (kept_mesh.volume() < 0.0) {
				kept_mesh.flip_winding();
			}
			h = kept_mesh;
			r.lofted = false;
		}
	}

	r.length = z1 - z0;
	r.beam = x1 - x0;
	r.depth = deck_y - keel_y;
	r.ok = h.volume() > 0.0;
	if (!r.ok) {
		r.error = "lofted hull has no volume";
	}
	return r;
}

namespace {

// Hydrostatics of the hull floating upright at `draft`, heeled by `heel` radians about the
// waterline centre, with the centre of gravity at `g` (vessel frame).
HydroResult heeled(const HullMesh &hull, double draft, double heel, const Vec3 &g, const HydroParams &params) {
	BodyKinematics k;
	const Quat q = Quat::from_axis_angle({ 0, 0, 1 }, heel);
	k.rotation = q.to_mat3();
	const Vec3 w{ 0.0, draft, g.z }; // pivot on the centreline at the waterline (vessel frame)
	// World frame: waterline at y = 0, so the pivot is at (0, 0, g.z).
	const Vec3 pivot{ 0.0, 0.0, g.z };
	k.hull_origin = pivot + k.rotation * (Vec3{ 0, 0, 0 } - w);
	k.centre_of_mass = pivot + k.rotation * (g - w);
	k.mass = 1.0;
	HydroParams p = params;
	p.slamming = false;
	HydroWorkspace ws;
	HydroResult r;
	compute_hydro_forces(hull, k, FlatWater(0.0), p, 0.0, ws, r);
	return r;
}

LoadingEstimate finish(const HullMesh &hull, double draft, const Vec3 &g, const HydroParams &params) {
	LoadingEstimate e;
	Vec3 lo, hi;
	hull.bounds(lo, hi);
	const double length = hi.z - lo.z, beam = hi.x - lo.x;
	e.draft = draft;
	e.displacement = displaced_volume_at_draft(hull, draft, params);
	e.mass = params.water_density * e.displacement;
	e.centre_of_gravity = g;
	e.gyration = { 0.25 * length, 0.26 * length, 0.38 * beam };
	const double phi = 0.5 * M_PI / 180.0;
	// Heeled both ways: if the hull is a little lopsided, that gives her a list, not stability.
	const double torque = 0.5 * (heeled(hull, draft, phi, g, params).hydrostatic_torque.z - heeled(hull, draft, -phi, g, params).hydrostatic_torque.z);
	const double rho_g_v = params.water_density * params.gravity * e.displacement;
	// Righting moment about the CoG resists the heel (negative torque about +Z for +heel).
	e.gm = rho_g_v > 0.0 ? -torque / (rho_g_v * std::sin(phi)) : 0.0;
	e.km = g.y + e.gm;
	e.roll_period = e.gm > 0.0 ? 2.0 * M_PI * e.gyration.z / std::sqrt(params.gravity * e.gm) : 0.0;
	return e;
}

} // namespace

LoadingEstimate evaluate_loading(const HullMesh &hull, double draft, const Vec3 &g, const HydroParams &params) {
	LoadingEstimate e = finish(hull, draft, g, params);
	// LCB from the upright buoyancy moment about the vessel origin.
	BodyKinematics k;
	k.hull_origin = { 0.0, -draft, 0.0 };
	k.centre_of_mass = k.hull_origin;
	k.mass = 1.0;
	HydroParams p = params;
	p.slamming = false;
	HydroWorkspace ws;
	HydroResult r;
	compute_hydro_forces(hull, k, FlatWater(0.0), p, 0.0, ws, r);
	e.lcb = r.hydrostatic_force.y > 0.0 ? -r.hydrostatic_torque.x / r.hydrostatic_force.y : 0.0;
	return e;
}

LoadingEstimate estimate_loading(const HullMesh &hull, double draft, double gm_target, const HydroParams &params) {
	Vec3 lo, hi;
	hull.bounds(lo, hi);
	if (gm_target <= 0.0) {
		gm_target = std::clamp(0.08 * (hi.x - lo.x), 0.3, 3.0);
	}
	// KM doesn't depend on KG: evaluate with G at the keel, then place G = KM - GM_target,
	// longitudinally over the centre of buoyancy so the ship floats without trim.
	const LoadingEstimate probe = evaluate_loading(hull, draft, { 0.0, 0.0, 0.0 }, params);
	const Vec3 g{ 0.0, probe.km - gm_target, probe.lcb };
	LoadingEstimate e = evaluate_loading(hull, draft, g, params);
	return e;
}

} // namespace marisim::physics
