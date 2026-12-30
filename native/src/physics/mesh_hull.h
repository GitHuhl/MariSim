#pragma once
// Physics hulls and loading for arbitrary game models (vessel packs that are "just a glb").
//
// hull_from_triangles(): game models are rarely watertight (open decks, separate
// superstructure meshes, masts, overlapping parts). Instead of voxelising, the hull is
// *lofted*: at a grid of stations along the length and heights up the side, a transverse ray
// is cast through the model and the outermost port / starboard hits are kept. The rings of
// those points form a closed, outward-facing mesh with a bounded triangle count, whatever the
// interior looks like. The same sampling finds the length axis and the deck height (where the
// horizontal footprint collapses into the superstructure).
//
// The bow: a model that lies along Z has it at +Z. That is glTF's "front", and where Blender's
// exporter puts Blender's Front view (-Y). A model that lies along X follows no convention, so
// its finer end is taken.
//
// estimate_loading(): mass from a draft, centre of gravity over the centre of buoyancy (no
// trim) at the height giving a target metacentric height GM, rule-of-thumb radii of gyration.
//
// Vessel frame (output): keel at y = 0, centred on the hull's length and beam, bow at -Z,
// +X starboard, +Y up. Pure C++.

#include "hull.h"
#include "hydro.h"

#include <string>
#include <vector>

namespace marisim::physics {

enum class BowAxis { Auto, PlusX, MinusX, PlusZ, MinusZ };

struct MeshHullOptions {
	int stations = 24; // rings along the length
	int levels = 10; // ring points per side, keel to deck
	double scale = 1.0; // model units -> metres
	BowAxis bow = BowAxis::Auto;
	double deck_y = -1.0; // deck height above the keel override, model units (< 0: detect)
	// Input is a dedicated physics hull (a `physics_hull` node): if it is closed, keep it as
	// modelled (only re-framed); otherwise loft it like any other model.
	bool keep_if_closed = false;
	int max_kept_triangles = 4000;
};

struct MeshHullResult {
	bool ok = false;
	std::string error;
	HullMesh hull; // vessel frame
	// vessel = rotate_y(yaw) * (model * scale) + offset
	double yaw = 0.0;
	Vec3 offset;
	BowAxis bow = BowAxis::MinusZ; // found or forced (model axis pointing to the bow)
	bool bow_guessed = false; // lies along X with ends too similar to tell; +X used
	BowAxis finer_end = BowAxis::Auto; // Auto if the ends are too similar, or the bow was forced
	bool lofted = true; // false: the input mesh was closed and kept as modelled
	double length = 0.0, beam = 0.0, depth = 0.0; // of the hull below the deck, m
	double model_height = 0.0; // full model, keel to highest point, m
};

// triangles: 3 vertices per triangle, model frame (glTF: +Y up).
MeshHullResult hull_from_triangles(const std::vector<Vec3> &triangles, const MeshHullOptions &options);

struct LoadingEstimate {
	double draft = 0.0; // m
	double mass = 0.0; // kg
	double displacement = 0.0; // m^3
	Vec3 centre_of_gravity; // vessel frame
	Vec3 gyration; // m about pitch (x), yaw (y), roll (z) axes
	double km = 0.0; // keel to metacentre, m
	double gm = 0.0; // m
	double lcb = 0.0; // z of the centre of buoyancy, m
	double roll_period = 0.0; // s, 2 pi k_roll / sqrt(g GM), no added inertia
};

// Hull in the vessel frame (keel y = 0). gm_target <= 0: 0.08 * beam clamped to [0.3, 3] m.
LoadingEstimate estimate_loading(const HullMesh &hull, double draft, double gm_target = -1.0,
		const HydroParams &params = HydroParams());
// Same, with the centre of gravity given (no GM targeting): reports the resulting GM.
LoadingEstimate evaluate_loading(const HullMesh &hull, double draft, const Vec3 &centre_of_gravity,
		const HydroParams &params = HydroParams());

} // namespace marisim::physics
