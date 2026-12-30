#include "sim_world.h"

#include "physics/mesh_hull.h"
#include "physics/propeller_shape.h"
#include "wake_wave_sim.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <cmath>

using namespace godot;
namespace ph = marisim::physics;

namespace {

ph::HullMesh to_hull(const PackedVector3Array &vertices, const PackedInt32Array &indices) {
	ph::HullMesh h;
	h.vertices.reserve(vertices.size());
	for (int64_t i = 0; i < vertices.size(); ++i) {
		const Vector3 v = vertices[i];
		h.vertices.push_back({ v.x, v.y, v.z });
	}
	h.indices.reserve(indices.size());
	for (int64_t i = 0; i < indices.size(); ++i) {
		h.indices.push_back(indices[i]);
	}
	return h;
}

Dictionary hull_to_dictionary(const ph::HullMesh &h) {
	PackedVector3Array v;
	v.resize(int64_t(h.vertices.size()));
	for (size_t i = 0; i < h.vertices.size(); ++i) {
		v.set(int64_t(i), Vector3(h.vertices[i].x, h.vertices[i].y, h.vertices[i].z));
	}
	PackedInt32Array idx;
	idx.resize(int64_t(h.indices.size()));
	for (size_t i = 0; i < h.indices.size(); ++i) {
		idx.set(int64_t(i), h.indices[i]);
	}
	Dictionary d;
	d["vertices"] = v;
	d["indices"] = idx;
	return d;
}

bool valid_hull(const ph::HullMesh &h) {
	if (h.indices.empty() || h.indices.size() % 3 != 0) {
		return false;
	}
	for (int i : h.indices) {
		if (i < 0 || size_t(i) >= h.vertices.size()) {
			return false;
		}
	}
	return true;
}

Quaternion to_godot(const ph::Quat &q) {
	return Quaternion(q.x, q.y, q.z, q.w);
}

} // namespace

void SimWorld::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_fixed_dt", "seconds"), &SimWorld::set_fixed_dt);
	ClassDB::bind_method(D_METHOD("get_fixed_dt"), &SimWorld::get_fixed_dt);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fixed_dt"), "set_fixed_dt", "get_fixed_dt");
	ClassDB::bind_method(D_METHOD("advance", "elapsed", "before_step", "after_step", "max_steps"), &SimWorld::advance, DEFVAL(Callable()), DEFVAL(Callable()), DEFVAL(32));
	ClassDB::bind_method(D_METHOD("run_frame", "real", "before_step", "after_step"), &SimWorld::run_frame, DEFVAL(Callable()), DEFVAL(Callable()));
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &SimWorld::set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &SimWorld::get_speed);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed"), "set_speed", "get_speed");
	ClassDB::bind_method(D_METHOD("set_speed_limited", "limited"), &SimWorld::set_speed_limited);
	ClassDB::bind_method(D_METHOD("is_speed_limited"), &SimWorld::is_speed_limited);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "speed_limited"), "set_speed_limited", "is_speed_limited");
	ClassDB::bind_method(D_METHOD("get_speed_reached"), &SimWorld::get_speed_reached);
	ClassDB::bind_method(D_METHOD("step"), &SimWorld::step);
	ClassDB::bind_method(D_METHOD("get_time"), &SimWorld::get_time);
	ClassDB::bind_method(D_METHOD("get_render_time"), &SimWorld::get_render_time);
	ClassDB::bind_method(D_METHOD("get_step_count"), &SimWorld::get_step_count);
	ClassDB::bind_method(D_METHOD("get_interpolation_alpha"), &SimWorld::get_interpolation_alpha);

	ClassDB::bind_method(D_METHOD("set_origin", "x", "y", "z"), &SimWorld::set_origin);
	ClassDB::bind_method(D_METHOD("get_origin"), &SimWorld::get_origin);

	ClassDB::bind_method(D_METHOD("set_ocean_min_wavelength", "metres"), &SimWorld::set_ocean_min_wavelength);
	ClassDB::bind_method(D_METHOD("set_ocean_depth", "metres"), &SimWorld::set_ocean_depth);
	ClassDB::bind_method(D_METHOD("add_ocean_cascade", "params", "map_size"), &SimWorld::add_ocean_cascade);
	ClassDB::bind_method(D_METHOD("clear_ocean_cascades"), &SimWorld::clear_ocean_cascades);
	ClassDB::bind_method(D_METHOD("get_ocean_height", "x", "z"), &SimWorld::get_ocean_height);

	ClassDB::bind_static_method("SimWorld", D_METHOD("make_ship_hull", "length", "beam", "depth"), &SimWorld::make_ship_hull);
	ClassDB::bind_static_method("SimWorld", D_METHOD("make_box_hull", "length", "beam", "depth"), &SimWorld::make_box_hull);
	ClassDB::bind_static_method("SimWorld", D_METHOD("measure_propeller", "triangles", "origin", "forward"), &SimWorld::measure_propeller);
	ClassDB::bind_static_method("SimWorld", D_METHOD("hull_from_mesh", "triangles", "options"), &SimWorld::hull_from_mesh);
	ClassDB::bind_static_method("SimWorld", D_METHOD("estimate_loading", "vertices", "indices", "draft", "gm_target"), &SimWorld::estimate_loading, DEFVAL(-1.0));
	ClassDB::bind_static_method("SimWorld", D_METHOD("evaluate_loading", "vertices", "indices", "draft", "centre_of_gravity"), &SimWorld::evaluate_loading);
	ClassDB::bind_static_method("SimWorld", D_METHOD("get_hull_info", "vertices", "indices"), &SimWorld::get_hull_info);
	ClassDB::bind_static_method("SimWorld", D_METHOD("get_displaced_volume", "vertices", "indices", "draft"), &SimWorld::get_displaced_volume);
	ClassDB::bind_method(D_METHOD("add_hull_body", "vertices", "indices", "mass", "centre_of_mass", "gyration", "position", "yaw"), &SimWorld::add_hull_body);
	ClassDB::bind_method(D_METHOD("get_body_transform", "id"), &SimWorld::get_body_transform);
	ClassDB::bind_method(D_METHOD("get_body_state", "id"), &SimWorld::get_body_state);
	ClassDB::bind_method(D_METHOD("get_body_waterline", "id"), &SimWorld::get_body_waterline);
	ClassDB::bind_method(D_METHOD("set_body_external_force", "id", "force", "point"), &SimWorld::set_body_external_force);
	ClassDB::bind_method(D_METHOD("get_body_wake_arrays", "id"), &SimWorld::get_body_wake_arrays);
	ClassDB::bind_method(D_METHOD("set_body_wake", "id", "start_width", "spread", "max_age"), &SimWorld::set_body_wake);
	ClassDB::bind_method(D_METHOD("get_body_pressure_patch", "id", "cell"), &SimWorld::get_body_pressure_patch);
	ClassDB::bind_method(D_METHOD("get_body_wake_sources", "id", "cell"), &SimWorld::get_body_wake_sources);
	ClassDB::bind_method(D_METHOD("set_body_effects", "id", "settings"), &SimWorld::set_body_effects);
	ClassDB::bind_method(D_METHOD("get_spray_buffer", "capacity"), &SimWorld::get_spray_buffer);
	ClassDB::bind_method(D_METHOD("get_spray_count"), &SimWorld::get_spray_count);
	ClassDB::bind_method(D_METHOD("set_body_smoke", "id", "positions", "directions", "amount", "width"), &SimWorld::set_body_smoke);
	ClassDB::bind_method(D_METHOD("get_smoke_buffer", "capacity"), &SimWorld::get_smoke_buffer);
	ClassDB::bind_method(D_METHOD("get_smoke_count"), &SimWorld::get_smoke_count);
	ClassDB::bind_method(D_METHOD("set_obstacles", "obstacles"), &SimWorld::set_obstacles);
	ClassDB::bind_method(D_METHOD("add_mooring_line", "id", "fairlead", "bollard", "rest_length", "settings"), &SimWorld::add_mooring_line, DEFVAL(-1.0), DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("set_mooring_winch", "line", "target_length"), &SimWorld::set_mooring_winch);
	ClassDB::bind_method(D_METHOD("release_mooring_line", "line"), &SimWorld::release_mooring_line);
	ClassDB::bind_method(D_METHOD("get_mooring_lines"), &SimWorld::get_mooring_lines);
	ClassDB::bind_method(D_METHOD("add_tug", "id", "point", "max_force"), &SimWorld::add_tug, DEFVAL(3.0e5));
	ClassDB::bind_method(D_METHOD("set_tug", "tug", "command", "direction"), &SimWorld::set_tug);
	ClassDB::bind_method(D_METHOD("get_tugs"), &SimWorld::get_tugs);
	ClassDB::bind_method(D_METHOD("get_contact_depth"), &SimWorld::get_contact_depth);
	ClassDB::bind_method(D_METHOD("get_body_clearance", "id"), &SimWorld::get_body_clearance);
	ClassDB::bind_method(D_METHOD("enable_body_propulsion", "id", "settings"), &SimWorld::enable_body_propulsion, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("set_body_controls", "id", "throttle", "helm"), &SimWorld::set_body_controls);
	ClassDB::bind_method(D_METHOD("set_body_helm", "id", "helm"), &SimWorld::set_body_helm);
	ClassDB::bind_method(D_METHOD("get_body_helm", "id"), &SimWorld::get_body_helm);
	ClassDB::bind_method(D_METHOD("get_body_units", "id"), &SimWorld::get_body_units);
	ClassDB::bind_method(D_METHOD("set_body_unit", "id", "unit", "order"), &SimWorld::set_body_unit);
	ClassDB::bind_method(D_METHOD("nudge_body_engines", "id", "step", "side"), &SimWorld::nudge_body_engines, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("nudge_body_helm", "id", "step"), &SimWorld::nudge_body_helm);
	ClassDB::bind_method(D_METHOD("nudge_body_thrusters", "id", "step"), &SimWorld::nudge_body_thrusters);
	ClassDB::bind_method(D_METHOD("stop_body_thrusters", "id"), &SimWorld::stop_body_thrusters);
	ClassDB::bind_method(D_METHOD("stop_body", "id"), &SimWorld::stop_body);
	ClassDB::bind_method(D_METHOD("set_wind", "speed", "from_deg"), &SimWorld::set_wind);
	ClassDB::bind_method(D_METHOD("get_wind"), &SimWorld::get_wind);
	ClassDB::bind_method(D_METHOD("set_gusts", "strength"), &SimWorld::set_gusts);
	ClassDB::bind_method(D_METHOD("get_wind_at_body", "id"), &SimWorld::get_wind_at_body);
	ClassDB::bind_method(D_METHOD("set_wave_drift", "significant_height", "toward_deg"), &SimWorld::set_wave_drift);
	ClassDB::bind_method(D_METHOD("set_body_windage", "id", "lateral_area", "frontal_area", "centre"), &SimWorld::set_body_windage);
	ClassDB::bind_method(D_METHOD("add_body_thruster", "id", "settings"), &SimWorld::add_body_thruster);
	ClassDB::bind_method(D_METHOD("get_far_wave_buffer", "capacity"), &SimWorld::get_far_wave_buffer);
	ClassDB::bind_method(D_METHOD("get_far_wave_count"), &SimWorld::get_far_wave_count);
	ClassDB::bind_method(D_METHOD("get_far_wave_height", "x", "z"), &SimWorld::get_far_wave_height);
	ClassDB::bind_method(D_METHOD("get_far_wave_stats"), &SimWorld::get_far_wave_stats);
}

void SimWorld::set_fixed_dt(double dt) {
	ERR_FAIL_COND_MSG(dt <= 0.0, "fixed_dt must be positive.");
	world.set_fixed_dt(dt);
}

double SimWorld::get_fixed_dt() const {
	return world.fixed_dt();
}

namespace {

ph::World::StepCallback step_callback(const Callable &c) {
	if (!c.is_valid()) {
		return {};
	}
	return [&c](double dt) { c.call(dt); };
}

} // namespace

int SimWorld::advance(double elapsed, const Callable &before_step, const Callable &after_step, int max_steps) {
	return world.advance(elapsed, max_steps, step_callback(before_step), step_callback(after_step));
}

int SimWorld::run_frame(double real, const Callable &before_step, const Callable &after_step) {
	return world.run_frame(real, step_callback(before_step), step_callback(after_step));
}

void SimWorld::set_speed(double speed) {
	world.pace.set_speed(speed);
}

double SimWorld::get_speed() const {
	return world.pace.speed();
}

void SimWorld::set_speed_limited(bool limited) {
	world.pace.limited = limited;
}

bool SimWorld::is_speed_limited() const {
	return world.pace.limited;
}

double SimWorld::get_speed_reached() const {
	return world.pace.reached();
}

void SimWorld::step() {
	world.step();
}

double SimWorld::get_time() const {
	return world.time();
}

double SimWorld::get_render_time() const {
	return world.render_time();
}

int64_t SimWorld::get_step_count() const {
	return world.step_count();
}

double SimWorld::get_interpolation_alpha() const {
	return world.interpolation_alpha();
}

void SimWorld::set_origin(double x, double y, double z) {
	world.origin = { x, y, z };
}

PackedFloat64Array SimWorld::get_origin() const {
	PackedFloat64Array o;
	o.push_back(world.origin.x);
	o.push_back(world.origin.y);
	o.push_back(world.origin.z);
	return o;
}

void SimWorld::set_ocean_min_wavelength(double metres) {
	ERR_FAIL_COND_MSG(metres <= 0.0, "min_wavelength must be positive.");
	ocean_settings.min_wavelength = metres;
}

void SimWorld::set_ocean_depth(double metres) {
	ocean_depth = metres;
}

int SimWorld::add_ocean_cascade(Object *params, int map_size) {
	ERR_FAIL_NULL_V(params, -1);
	marisim::ocean::CascadeParams p;
	const Vector2 tile = params->get("tile_length");
	const Vector2i seed = params->get("spectrum_seed");
	p.tile_length_x = tile.x;
	p.tile_length_y = tile.y;
	p.displacement_scale = params->get("displacement_scale");
	p.wind_speed = params->get("wind_speed");
	p.wind_direction_deg = params->get("wind_direction");
	p.fetch_length_km = params->get("fetch_length");
	p.swell = params->get("swell");
	p.spread = params->get("spread");
	p.detail = params->get("detail");
	p.depth = ocean_depth;
	p.seed_x = seed.x;
	p.seed_y = seed.y;
	p.map_size = map_size;
	const Variant offset = params->get("time_offset"); // nil if the property doesn't exist
	world.ocean().set_settings(ocean_settings);
	const int index = world.add_ocean_cascade(p, offset.get_type() == Variant::NIL ? 0.0 : double(offset));
	ERR_FAIL_COND_V_MSG(index < 0, -1, "Invalid cascade parameters.");
	return index;
}

void SimWorld::clear_ocean_cascades() {
	world.clear_ocean_cascades();
}

double SimWorld::get_ocean_height(double x, double z) const {
	return world.ocean_height(x, z);
}

Dictionary SimWorld::make_ship_hull(double length, double beam, double depth) {
	ph::ShipHullShape s;
	s.length = length;
	s.beam = beam;
	s.depth = depth;
	return hull_to_dictionary(ph::make_ship_hull(s));
}

Dictionary SimWorld::make_box_hull(double length, double beam, double depth) {
	return hull_to_dictionary(ph::make_box_hull(length, beam, depth));
}

double SimWorld::get_displaced_volume(const PackedVector3Array &vertices, const PackedInt32Array &indices, double draft) {
	const ph::HullMesh h = to_hull(vertices, indices);
	ERR_FAIL_COND_V_MSG(!valid_hull(h), 0.0, "Invalid hull mesh.");
	return ph::displaced_volume_at_draft(h, draft);
}

int SimWorld::add_hull_body(const PackedVector3Array &vertices, const PackedInt32Array &indices, double mass,
		const Vector3 &centre_of_mass, const Vector3 &gyration, const PackedFloat64Array &position, double yaw) {
	const ph::HullMesh h = to_hull(vertices, indices);
	ERR_FAIL_COND_V_MSG(!valid_hull(h), -1, "Invalid hull mesh.");
	ERR_FAIL_COND_V_MSG(h.volume() <= 0.0, -1, "Hull must be closed with outward (counter-clockwise from outside) winding.");
	ERR_FAIL_COND_V_MSG(mass <= 0.0 || gyration.x <= 0.0 || gyration.y <= 0.0 || gyration.z <= 0.0, -1, "Mass and radii of gyration must be positive.");
	ERR_FAIL_COND_V_MSG(position.size() != 3, -1, "position must be [x, y, z].");
	return world.add_hull_body(h, mass, { centre_of_mass.x, centre_of_mass.y, centre_of_mass.z },
			{ gyration.x, gyration.y, gyration.z }, { position[0], position[1], position[2] }, yaw);
}

Transform3D SimWorld::get_body_transform(int id) const {
	ERR_FAIL_INDEX_V(id, world.body_count(), Transform3D());
	// Interpolated hull origin (double, world), then render space by subtracting the floating
	// origin before narrowing to float.
	ph::Vec3 p;
	ph::Quat o;
	world.render_pose(id, p, o);
	p = p - world.origin;
	const Quaternion q = to_godot(o);
	return Transform3D(Basis(q), Vector3(p.x, p.y, p.z));
}

Dictionary SimWorld::get_body_state(int id) const {
	Dictionary d;
	ERR_FAIL_INDEX_V(id, world.body_count(), d);
	const ph::HullBody &b = world.body(id);
	const ph::Mat3 r = b.rotation();
	const ph::Vec3 fwd = r * ph::Vec3{ 0, 0, -1 }, stbd = r * ph::Vec3{ 1, 0, 0 };
	const ph::Vec3 w = b.angular_velocity();
	PackedFloat64Array com;
	com.push_back(b.state.centre_of_mass.x);
	com.push_back(b.state.centre_of_mass.y);
	com.push_back(b.state.centre_of_mass.z);
	d["centre_of_mass"] = com; // world, double
	d["velocity"] = Vector3(b.state.velocity.x, b.state.velocity.y, b.state.velocity.z);
	d["angular_velocity"] = Vector3(w.x, w.y, w.z);
	d["heel_deg"] = std::asin(std::fmax(-1.0, std::fmin(1.0, stbd.y))) * 180.0 / M_PI; // + = starboard up
	d["trim_deg"] = std::asin(std::fmax(-1.0, std::fmin(1.0, fwd.y))) * 180.0 / M_PI; // + = bow up
	d["heading_deg"] = std::atan2(-fwd.x, -fwd.z) * 180.0 / M_PI;
	d["buoyancy"] = Vector3(b.last.hydrostatic_force.x, b.last.hydrostatic_force.y, b.last.hydrostatic_force.z);
	d["hydro_force"] = Vector3(b.last.force.x, b.last.force.y, b.last.force.z);
	d["wetted_area"] = b.last.wetted_area;
	d["mass"] = b.mass;
	if (b.propulsion.enabled) {
		const ph::Propulsion &p = b.propulsion;
		d["rpm"] = p.rpm;
		d["rudder_deg"] = p.rudder * 180.0 / M_PI;
		d["thrust"] = p.last.thrust;
		d["surge"] = p.u; // m/s through the water
		d["sway"] = p.v; // m/s, + starboard
		d["yaw_rate_deg"] = p.r * 180.0 / M_PI; // + bow to starboard
		d["depth"] = p.depth; // m under the ship (1e4: open sea)
		d["squat"] = p.squat; // m, mean
		d["bank_force"] = p.bank_force; // N, + toward starboard
		PackedFloat64Array shafts; // rpm of each propeller
		for (const ph::Shaft &s : p.shafts) {
			shafts.push_back(s.rpm);
		}
		if (p.shafts.empty() && p.max_rpm > 0.0) {
			shafts.push_back(p.rpm);
		}
		d["shaft_rpm"] = shafts;
	}
	Array thrusters;
	for (const ph::Thruster &t : b.thrusters) {
		Dictionary td;
		td["type"] = t.type == ph::Thruster::AZIMUTH ? "azimuth" : "tunnel";
		td["level"] = t.level; // -1..1
		td["force"] = t.force; // N
		td["angle_deg"] = t.angle * 180.0 / M_PI;
		thrusters.push_back(td);
	}
	d["thrusters"] = thrusters;
	d["engine_power"] = ph::engine_power(b); // W, all engines together
	d["wind_force"] = Vector3(b.wind_force.x, b.wind_force.y, b.wind_force.z); // N, world
	d["drift_force"] = Vector3(b.drift_force.x, b.drift_force.y, b.drift_force.z);
	return d;
}

PackedVector3Array SimWorld::get_body_waterline(int id) const {
	PackedVector3Array out;
	ERR_FAIL_INDEX_V(id, world.body_count(), out);
	for (const ph::WaterlineSegment &s : world.body(id).last.waterline) {
		const ph::Vec3 a = s.a - world.origin, b = s.b - world.origin;
		out.push_back(Vector3(a.x, a.y, a.z));
		out.push_back(Vector3(b.x, b.y, b.z));
	}
	return out;
}

void SimWorld::set_body_external_force(int id, const Vector3 &force, const Vector3 &point) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::HullBody &b = world.body(id);
	b.external_force_hull = { force.x, force.y, force.z };
	b.external_point_hull = { point.x, point.y, point.z };
}

void SimWorld::set_body_wake(int id, double start_width, double spread, double max_age) {
	ERR_FAIL_INDEX(id, world.body_count());
	ERR_FAIL_COND_MSG(start_width <= 0.0 || spread < 0.0 || max_age <= 0.0, "Invalid wake settings.");
	ph::WakeSettings &w = world.body(id).wake.settings;
	w.start_width = start_width;
	w.spread = spread;
	w.max_age = max_age;
}

Array SimWorld::get_body_wake_arrays(int id) const {
	Array arrays;
	ERR_FAIL_INDEX_V(id, world.body_count(), arrays);
	const ph::HullBody &b = world.body(id);
	ph::Vec3 stern; // where the ship is drawn, so the ribbon's head stays attached to it
	ph::Quat o;
	world.render_pose(id, stern, o);
	stern = stern + o.to_mat3() * b.wake.settings.stern_point_hull;
	const double speed = std::hypot(b.state.velocity.x, b.state.velocity.z);
	const double intensity = std::fmin(1.0, speed / b.wake.settings.full_intensity_speed);
	ph::WakeMesh m;
	b.wake.build_mesh(world.render_time(), stern.x, stern.z, intensity, world.origin, m);
	if (m.indices.empty()) {
		return arrays;
	}
	PackedVector3Array v;
	PackedVector2Array uv, uv2;
	PackedInt32Array idx;
	const int64_t n = int64_t(m.positions.size());
	v.resize(n);
	uv.resize(n);
	uv2.resize(n);
	for (int64_t i = 0; i < n; ++i) {
		v.set(i, Vector3(m.positions[i].x, m.positions[i].y, m.positions[i].z));
		uv.set(i, Vector2(m.age[i], m.intensity[i]));
		// Along-track distance wrapped to keep float precision for long voyages.
		uv2.set(i, Vector2(m.across[i], std::fmod(m.along[i], 8192.0)));
	}
	idx.resize(int64_t(m.indices.size()));
	for (size_t i = 0; i < m.indices.size(); ++i) {
		idx.set(int64_t(i), m.indices[i]);
	}
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = v;
	arrays[Mesh::ARRAY_TEX_UV] = uv;
	arrays[Mesh::ARRAY_TEX_UV2] = uv2;
	arrays[Mesh::ARRAY_INDEX] = idx;
	return arrays;
}

namespace {

const char *bow_name(ph::BowAxis b) {
	switch (b) {
		case ph::BowAxis::PlusX:
			return "+x";
		case ph::BowAxis::MinusX:
			return "-x";
		case ph::BowAxis::PlusZ:
			return "+z";
		case ph::BowAxis::MinusZ:
			return "-z";
		default:
			return "auto";
	}
}

Dictionary loading_to_dictionary(const ph::LoadingEstimate &e) {
	Dictionary d;
	d["draft"] = e.draft;
	d["mass"] = e.mass;
	d["displacement"] = e.displacement;
	d["centre_of_gravity"] = Vector3(e.centre_of_gravity.x, e.centre_of_gravity.y, e.centre_of_gravity.z);
	d["gyration"] = Vector3(e.gyration.x, e.gyration.y, e.gyration.z);
	d["km"] = e.km;
	d["gm"] = e.gm;
	d["lcb"] = e.lcb;
	d["roll_period"] = e.roll_period;
	return d;
}

} // namespace

Dictionary SimWorld::measure_propeller(const PackedVector3Array &triangles, const Vector3 &origin, const Vector3 &forward) {
	std::vector<ph::Vec3> tris;
	tris.reserve(size_t(triangles.size()));
	for (const Vector3 &v : triangles) {
		tris.push_back({ v.x, v.y, v.z });
	}
	const ph::PropellerShape shape = ph::measure_propeller(tris, { origin.x, origin.y, origin.z }, { forward.x, forward.y, forward.z });
	Dictionary d;
	d["diameter"] = shape.diameter;
	d["turn"] = shape.turn;
	d["off_centre"] = shape.off_centre;
	return d;
}

Dictionary SimWorld::hull_from_mesh(const PackedVector3Array &triangles, const Dictionary &options) {
	std::vector<ph::Vec3> tris;
	tris.reserve(triangles.size());
	for (int64_t i = 0; i < triangles.size(); ++i) {
		const Vector3 v = triangles[i];
		tris.push_back({ v.x, v.y, v.z });
	}
	ph::MeshHullOptions o;
	o.stations = options.get("stations", o.stations);
	o.levels = options.get("levels", o.levels);
	o.scale = options.get("scale", o.scale);
	o.deck_y = options.get("deck_y", o.deck_y);
	o.keep_if_closed = options.get("keep_if_closed", o.keep_if_closed);
	const String bow = String(options.get("bow", "auto")).to_lower();
	if (bow == "+x") {
		o.bow = ph::BowAxis::PlusX;
	} else if (bow == "-x") {
		o.bow = ph::BowAxis::MinusX;
	} else if (bow == "+z") {
		o.bow = ph::BowAxis::PlusZ;
	} else if (bow == "-z") {
		o.bow = ph::BowAxis::MinusZ;
	}
	const ph::MeshHullResult r = ph::hull_from_triangles(tris, o);
	Dictionary d = hull_to_dictionary(r.hull);
	d["ok"] = r.ok;
	d["error"] = String(r.error.c_str());
	d["yaw"] = r.yaw;
	d["offset"] = Vector3(r.offset.x, r.offset.y, r.offset.z);
	d["bow"] = String(bow_name(r.bow));
	d["bow_guessed"] = r.bow_guessed;
	d["finer_end"] = String(bow_name(r.finer_end));
	d["lofted"] = r.lofted;
	d["length"] = r.length;
	d["beam"] = r.beam;
	d["depth"] = r.depth;
	d["model_height"] = r.model_height;
	return d;
}

Dictionary SimWorld::estimate_loading(const PackedVector3Array &vertices, const PackedInt32Array &indices, double draft, double gm_target) {
	const ph::HullMesh h = to_hull(vertices, indices);
	ERR_FAIL_COND_V_MSG(!valid_hull(h), Dictionary(), "Invalid hull mesh.");
	return loading_to_dictionary(ph::estimate_loading(h, draft, gm_target));
}

Dictionary SimWorld::evaluate_loading(const PackedVector3Array &vertices, const PackedInt32Array &indices, double draft, const Vector3 &cog) {
	const ph::HullMesh h = to_hull(vertices, indices);
	ERR_FAIL_COND_V_MSG(!valid_hull(h), Dictionary(), "Invalid hull mesh.");
	return loading_to_dictionary(ph::evaluate_loading(h, draft, { cog.x, cog.y, cog.z }));
}

Dictionary SimWorld::get_hull_info(const PackedVector3Array &vertices, const PackedInt32Array &indices) {
	Dictionary d;
	const ph::HullMesh h = to_hull(vertices, indices);
	ERR_FAIL_COND_V_MSG(!valid_hull(h), d, "Invalid hull mesh.");
	d["closure_error"] = h.closure_error();
	d["volume"] = h.volume();
	d["triangles"] = h.triangle_count();
	d["surface_area"] = h.surface_area();
	return d;
}

Dictionary SimWorld::get_body_pressure_patch(int id, double cell) const {
	ERR_FAIL_INDEX_V(id, world.body_count(), Dictionary());
	ERR_FAIL_COND_V_MSG(cell <= 0.0, Dictionary(), "cell must be positive.");
	return WakeWaveSim::from_patch(ph::hull_pressure_patch(world.body(id), cell));
}

Dictionary SimWorld::get_body_wake_sources(int id, double cell) const {
	ERR_FAIL_INDEX_V(id, world.body_count(), Dictionary());
	ERR_FAIL_COND_V_MSG(cell <= 0.0, Dictionary(), "cell must be positive.");
	const ph::HullBody &b = world.body(id);
	const marisim::ocean::PressurePatch p = ph::hull_pressure_patch(b, cell);
	float deepest = 0.0f;
	for (float v : p.depth) {
		deepest = std::max(deepest, v);
	}
	Dictionary d;
	marisim::ocean::PressurePatch src = marisim::ocean::smooth_patch(p, b.wave_source_smoothing * deepest, cell);
	for (float &v : src.depth) {
		v *= float(b.wave_amplitude);
	}
	d["pressure"] = WakeWaveSim::from_patch(src);
	d["turbulence"] = WakeWaveSim::from_turbulence_patch(ph::hull_turbulence_patch(b, cell, p));
	return d;
}

void SimWorld::set_body_effects(int id, const Dictionary &s) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::HullBody &b = world.body(id);
	ph::TurbulenceSourceSettings &t = b.turbulence;
	t.prop_diameter = double(s.get("prop_diameter", t.prop_diameter));
	t.wake_fraction = double(s.get("wake_fraction", t.wake_fraction));
	t.bow_foam = double(s.get("bow_foam", t.bow_foam));
	t.stern_foam = double(s.get("stern_foam", t.stern_foam));
	t.side_foam = double(s.get("side_foam", t.side_foam));
	t.prop_foam = double(s.get("prop_foam", t.prop_foam));
	b.wave_source_smoothing = double(s.get("wave_source_smoothing", b.wave_source_smoothing));
	b.wave_amplitude = double(s.get("wave_amplitude", b.wave_amplitude));
	ph::SpraySettings &p = b.spray;
	p.enabled = bool(s.get("spray", p.enabled));
	b.far_waves = bool(s.get("far_waves", b.far_waves));
	p.threshold_speed = double(s.get("spray_threshold", p.threshold_speed));
	p.rate = double(s.get("spray_rate", p.rate));
	p.plunge = double(s.get("spray_plunge", p.plunge));
}

PackedFloat32Array SimWorld::get_spray_buffer(int capacity) const {
	PackedFloat32Array out;
	ERR_FAIL_COND_V(capacity < 0, out);
	out.resize(int64_t(capacity) * 16);
	float *w = out.ptrw();
	std::fill(w, w + out.size(), 0.0f);
	const ph::SprayField &f = world.spray();
	const double t = world.render_time();
	int k = 0;
	for (const ph::SprayParticle &q : f.particles()) {
		if (k >= capacity) {
			break;
		}
		const double age = t - q.t0;
		if (age < 0.0 || age >= q.life) {
			continue;
		}
		const ph::Vec3 p = f.position(q, t) - world.origin;
		float *o = w + int64_t(k) * 16;
		// Rows of the 3x4 transform: uniform scale = size.
		o[0] = float(q.size);
		o[3] = float(p.x);
		o[5] = float(q.size);
		o[7] = float(p.y);
		o[10] = float(q.size);
		o[11] = float(p.z);
		o[12] = float(age / q.life);
		o[13] = float(q.size);
		o[14] = float(f.opacity(q, t));
		o[15] = 1.0f;
		++k;
	}
	return out;
}

int SimWorld::get_spray_count() const {
	return int(world.spray().particles().size());
}

void SimWorld::set_body_smoke(int id, const PackedVector3Array &positions, const PackedVector3Array &directions, double amount, double width) {
	ERR_FAIL_INDEX(id, world.body_count());
	ERR_FAIL_COND_MSG(positions.size() != directions.size(), "Smoke needs a direction for each position.");
	ph::HullBody &b = world.body(id);
	b.smoke.amount = std::max(0.0, amount);
	b.smoke.width = std::max(0.0, width);
	b.smoke_outlets.clear();
	for (int64_t i = 0; i < positions.size(); ++i) {
		const Vector3 p = positions[i], d = directions[i].normalized();
		b.smoke_outlets.push_back({ { p.x, p.y, p.z }, { d.x, d.y, d.z } });
	}
}

PackedFloat32Array SimWorld::get_smoke_buffer(int capacity) const {
	PackedFloat32Array out;
	ERR_FAIL_COND_V(capacity < 0, out);
	out.resize(int64_t(capacity) * 16);
	float *w = out.ptrw();
	std::fill(w, w + out.size(), 0.0f);
	const double t = world.render_time();
	int k = 0;
	for (const ph::SmokePuff &q : world.smoke().puffs()) {
		if (k >= capacity) {
			break;
		}
		const double thickness = ph::SmokeField::thickness(q, t);
		if (thickness <= 0.0) {
			continue;
		}
		const ph::Vec3 p = ph::SmokeField::position(q, t) - world.origin;
		float *o = w + int64_t(k) * 16;
		const ph::Vec3 along = ph::SmokeField::stretch(q, t);
		o[0] = o[10] = float(ph::SmokeField::radius(q, t));
		o[1] = float(along.x); // the Y axis (second column)
		o[5] = float(along.y);
		o[9] = float(along.z);
		o[3] = float(p.x);
		o[7] = float(p.y);
		o[11] = float(p.z);
		o[12] = float(thickness);
		o[15] = 1.0f;
		++k;
	}
	return out;
}

int SimWorld::get_smoke_count() const {
	return int(world.smoke().puffs().size());
}

void SimWorld::set_obstacles(const Ref<WakeObstacles> &o) {
	ERR_FAIL_COND_MSG(o.is_valid() && !o->get_field().finalized(), "SimWorld: finalize() the obstacles first.");
	obstacles = o;
	world.obstacles = o.is_valid() ? &o->get_field() : nullptr;
	world.ocean().set_shore(world.obstacles);
}

PackedFloat32Array SimWorld::get_far_wave_buffer(int capacity) const {
	PackedFloat32Array out;
	ERR_FAIL_COND_V(capacity < 0, out);
	out.resize(int64_t(capacity) * 16);
	float *w = out.ptrw();
	std::fill(w, w + out.size(), 0.0f);
	const marisim::ocean::WaveParticleField &f = world.far_waves();
	const double t = world.render_time();
	int k = 0;
	for (const marisim::ocean::WaveParticle &p : f.particles()) {
		if (k >= capacity) {
			break;
		}
		if (t < p.t0) {
			continue;
		}
		double cx, cz;
		f.centre(p, t, cx, cz);
		const double across = 8.0 * 0.5 * f.front_width(p, t), along = 8.0 * p.length;
		float *o = w + int64_t(k) * 16;
		// Rows of the 3x4 transform; columns: x = across (-dz, dx), y = up, z = along (dx, dz).
		o[0] = float(-p.dz * across);
		o[1] = 0.0f;
		o[2] = float(p.dx * along);
		o[3] = float(cx - world.origin.x);
		o[4] = 0.0f;
		o[5] = 1.0f;
		o[6] = 0.0f;
		o[7] = 0.0f;
		o[8] = float(p.dx * across);
		o[9] = 0.0f;
		o[10] = float(p.dz * along);
		o[11] = float(cz - world.origin.z);
		o[12] = float(f.amplitude(p, t));
		o[13] = float(2.0 * M_PI / p.wavelength);
		o[14] = float(std::remainder(f.phase_at_centre(p, t), 2.0 * M_PI));
		o[15] = 0.0f;
		++k;
	}
	return out;
}

int SimWorld::get_far_wave_count() const {
	return int(world.far_waves().particles().size());
}

double SimWorld::get_far_wave_height(double x, double z) const {
	return world.far_waves().height(x, z, world.render_time());
}

Dictionary SimWorld::get_far_wave_stats() const {
	Dictionary d;
	int reflected = 0, generation = 0;
	for (const marisim::ocean::WaveParticle &p : world.far_waves().particles()) {
		reflected += p.bounces > 0 ? 1 : 0;
		generation = std::max(generation, p.generation);
	}
	d["count"] = int(world.far_waves().particles().size());
	d["reflected"] = reflected;
	d["max_generation"] = generation;
	return d;
}

void SimWorld::enable_body_propulsion(int id, const Dictionary &s) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::HullBody &b = world.body(id);
	double immersion = 0.0;
	for (double d : b.workspace.depth) {
		immersion = std::max(immersion, d);
	}
	const double draft = double(s.get("draft", immersion > 0.0 ? immersion : 0.5 * b.hull_depth));
	// Hull coefficients from this hull's own dimensions; the pack's [manoeuvring] overrides
	// them below.
	world.estimate_mmg(id, draft);
	ph::MmgCoefficients &c = b.propulsion.coefficients;
	if (s.has("prop_diameter")) {
		c.prop_diameter = double(s["prop_diameter"]) / b.hull_length;
	}
	if (s.has("rudder_area")) {
		c.rudder_area = double(s["rudder_area"]) / (b.hull_length * draft);
	}
	ph::add_skeg(c, std::max(0.0, double(s.get("skeg", 0.0))));
	// MMG coefficient overrides by name ([manoeuvring] in a vessel pack).
	const Dictionary coeffs = s.get("coefficients", Dictionary());
	struct Named {
		const char *name;
		double *value;
	};
	const Named table[] = { { "R0", &c.R0 }, { "Xvv", &c.Xvv }, { "Xvr", &c.Xvr }, { "Xrr", &c.Xrr }, { "Xvvvv", &c.Xvvvv }, { "Yv", &c.Yv },
		{ "Yr", &c.Yr }, { "Yvvv", &c.Yvvv }, { "Yvvr", &c.Yvvr }, { "Yvrr", &c.Yvrr }, { "Yrrr", &c.Yrrr }, { "Nv", &c.Nv }, { "Nr", &c.Nr },
		{ "Nvvv", &c.Nvvv }, { "Nvvr", &c.Nvvr }, { "Nvrr", &c.Nvrr }, { "Nrrr", &c.Nrrr }, { "mx", &c.mx }, { "my", &c.my }, { "Jz", &c.Jz },
		{ "tP", &c.tP }, { "wP0", &c.wP0 }, { "k0", &c.k0 }, { "k1", &c.k1 }, { "k2", &c.k2 }, { "xP", &c.xP }, { "tR", &c.tR }, { "aH", &c.aH },
		{ "xH", &c.xH }, { "epsilon", &c.epsilon }, { "kappa", &c.kappa }, { "lR", &c.lR }, { "gamma_neg", &c.gamma_neg },
		{ "gamma_pos", &c.gamma_pos }, { "xR", &c.xR }, { "aspect", &c.aspect } };
	const Array keys = coeffs.keys();
	for (int64_t k = 0; k < keys.size(); ++k) {
		const String key = keys[k];
		bool known = false;
		for (const Named &n : table) {
			if (key == n.name) {
				*n.value = double(coeffs[key]);
				known = true;
			}
		}
		ERR_CONTINUE_MSG(!known, "SimWorld: unknown MMG coefficient '" + key + "'.");
	}
	ph::Propulsion &p = b.propulsion;
	// Placed propellers, port to starboard: { position (vessel frame), diameter (m) }.
	const Array shafts = s.get("shafts", Array());
	std::vector<double> diameters;
	p.shafts.clear();
	for (int64_t k = 0; k < shafts.size(); ++k) {
		const Dictionary sd = shafts[k];
		const Vector3 at = sd.get("position", Vector3());
		ph::Shaft shaft;
		shaft.position_hull = { at.x, at.y, at.z };
		shaft.diameter = double(sd.get("diameter", 0.0));
		p.shafts.push_back(shaft);
		diameters.push_back(shaft.diameter > 0.0 ? shaft.diameter : c.prop_diameter * b.hull_length);
	}
	// Placed rudders: { position (vessel frame), area (m^2) }.
	const Array rudders = s.get("rudders", Array());
	p.rudders.clear();
	for (int64_t k = 0; k < rudders.size(); ++k) {
		const Dictionary rd = rudders[k];
		const Vector3 at = rd.get("position", Vector3());
		ph::Rudder rudder;
		rudder.position_hull = { at.x, at.y, at.z };
		rudder.area = std::max(1e-6, double(rd.get("area", 1.0)));
		p.rudders.push_back(rudder);
	}
	double max_rpm = double(s.get("max_rpm", 0.0));
	p.draft = draft;
	if (max_rpm <= 0.0 && bool(s.get("match_rpm", false))) {
		max_rpm = ph::matching_max_rpm(b, diameters);
	}
	world.enable_mmg(id, draft, max_rpm);
	p.rpm_rate = double(s.get("rpm_rate", p.rpm_rate));
	p.max_rudder = double(s.get("max_rudder_deg", p.max_rudder * 180.0 / M_PI)) * M_PI / 180.0;
	p.rudder_rate = double(s.get("rudder_rate_deg", p.rudder_rate * 180.0 / M_PI)) * M_PI / 180.0;
	if (bool(s.get("no_main_screw", false))) {
		p.max_rpm = 0.0; // pods or thrusters only: the hull's forces, no main propeller
	}
	ph::list_units(b);
}

void SimWorld::set_wind(double speed, double from_deg) {
	// Blowing toward from + 180: compass bearing b points (sin b, 0, -cos b) in x east, z south.
	const double b = (from_deg + 180.0) * M_PI / 180.0;
	world.wind = { speed * std::sin(b), 0.0, -speed * std::cos(b) };
}

Vector3 SimWorld::get_wind() const {
	return Vector3(world.wind.x, world.wind.y, world.wind.z);
}

void SimWorld::set_gusts(double strength) {
	world.gusts.strength = std::max(0.0, strength);
}

Vector3 SimWorld::get_wind_at_body(int id) {
	ERR_FAIL_INDEX_V(id, world.body_count(), Vector3());
	const ph::Vec3 w = world.wind_at(world.body(id).state.centre_of_mass, world.render_time());
	return Vector3(w.x, w.y, w.z);
}

void SimWorld::set_wave_drift(double hs, double toward_deg) {
	const double b = toward_deg * M_PI / 180.0;
	world.wave_hs = std::max(0.0, hs);
	world.wave_direction = { std::sin(b), 0.0, -std::cos(b) };
}

void SimWorld::set_body_windage(int id, double lateral, double frontal, const Vector3 &centre) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::HullBody &b = world.body(id);
	b.wind_lateral_area = std::max(0.0, lateral);
	b.wind_frontal_area = std::max(0.0, frontal);
	b.wind_centre_hull = { centre.x, centre.y, centre.z };
}

int SimWorld::add_body_thruster(int id, const Dictionary &s) {
	ERR_FAIL_INDEX_V(id, world.body_count(), -1);
	ph::Thruster t;
	const String type = s.get("type", "tunnel");
	ERR_FAIL_COND_V_MSG(type != "tunnel" && type != "azimuth", -1, "SimWorld: thruster type must be \"tunnel\" or \"azimuth\".");
	t.type = type == "azimuth" ? ph::Thruster::AZIMUTH : ph::Thruster::TUNNEL;
	t.outboard = bool(s.get("outboard", false));
	if (s.has("outboard_share")) { // no thrust given: this share of what her outboards need
		t.max_thrust = double(s["outboard_share"]) * ph::outboard_thrust(world.body(id));
	}
	t.helm_angle = double(s.get("helm_angle_deg", t.helm_angle * 180.0 / M_PI)) * M_PI / 180.0;
	const Vector3 pos = s.get("position", Vector3());
	t.position_hull = { pos.x, pos.y, pos.z };
	t.max_thrust = double(s.get("max_thrust", t.max_thrust));
	t.rate = double(s.get("rate", t.rate));
	t.turn_rate = double(s.get("turn_rate_deg", t.turn_rate * 180.0 / M_PI)) * M_PI / 180.0;
	world.body(id).thrusters.push_back(t);
	ph::list_units(world.body(id));
	return int(world.body(id).thrusters.size()) - 1;
}

void SimWorld::set_body_controls(int id, double throttle, double helm) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::HullBody &b = world.body(id);
	ERR_FAIL_COND_MSG(!b.propulsion.enabled, "SimWorld: enable_body_propulsion() first.");
	ph::order_ahead(b, throttle);
	ph::order_helm(b, helm);
}

void SimWorld::set_body_helm(int id, double helm) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::order_helm(world.body(id), helm);
}

double SimWorld::get_body_helm(int id) const {
	ERR_FAIL_INDEX_V(id, world.body_count(), 0.0);
	return world.body(id).orders.helm;
}

Array SimWorld::get_body_units(int id) const {
	Array out;
	ERR_FAIL_INDEX_V(id, world.body_count(), out);
	const ph::HullBody &b = world.body(id);
	const ph::Propulsion &p = b.propulsion;
	for (const ph::PropulsionUnit &u : b.orders.units) {
		Dictionary d;
		d["side"] = ph::unit_side(b, u);
		d["at_bow"] = ph::unit_at_bow(b, u);
		d["order"] = u.order;
		if (u.type == ph::PropulsionUnit::ENGINE) {
			const double rpm = p.shafts.empty() ? p.rpm : p.shafts[u.index].rpm;
			d["type"] = "engine";
			d["rpm"] = rpm;
			d["actual"] = rpm / p.max_rpm;
		} else {
			d["type"] = u.type == ph::PropulsionUnit::POD ? "pod" : "tunnel";
			d["actual"] = b.thrusters[u.index].level;
			if (u.type == ph::PropulsionUnit::POD) {
				d["turned"] = (ph::unit_at_bow(b, u) ? 1.0 : -1.0) * b.thrusters[u.index].angle / b.thrusters[u.index].helm_angle;
				d["outboard"] = b.thrusters[u.index].outboard;
				d["helm_deg"] = b.thrusters[u.index].helm_angle * 180.0 / M_PI;
			}
		}
		out.push_back(d);
	}
	return out;
}

void SimWorld::set_body_unit(int id, int unit, double order) {
	ERR_FAIL_INDEX(id, world.body_count());
	ERR_FAIL_INDEX(unit, int(world.body(id).orders.units.size()));
	ph::order_unit(world.body(id), unit, order);
}

void SimWorld::nudge_body_engines(int id, double step, int side) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::nudge_ahead(world.body(id), step, side);
}

void SimWorld::nudge_body_helm(int id, double step) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::nudge_helm(world.body(id), step);
}

void SimWorld::nudge_body_thrusters(int id, double step) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::nudge_turn(world.body(id), step);
}

void SimWorld::stop_body_thrusters(int id) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::order_turn(world.body(id), 0.0);
}

void SimWorld::stop_body(int id) {
	ERR_FAIL_INDEX(id, world.body_count());
	ph::order_stop(world.body(id));
}

int SimWorld::add_mooring_line(int id, const Vector3 &fairlead, const PackedFloat64Array &bollard, double rest_length, const Dictionary &s) {
	ERR_FAIL_INDEX_V(id, world.body_count(), -1);
	ERR_FAIL_COND_V_MSG(bollard.size() != 3, -1, "bollard: world x, y, z (PackedFloat64Array).");
	ph::MooringLine l;
	l.body = id;
	l.fairlead_hull = { fairlead.x, fairlead.y, fairlead.z };
	l.bollard = { bollard[0], bollard[1], bollard[2] };
	const ph::HullBody &b = world.body(id);
	const ph::Vec3 f = b.hull_origin() + b.rotation() * l.fairlead_hull;
	l.length = ph::length(l.bollard - f);
	l.rest_length = rest_length >= 0.0 ? rest_length : l.length;
	l.stiffness = double(s.get("stiffness", l.stiffness));
	l.damping = double(s.get("damping", l.damping));
	l.breaking_load = double(s.get("breaking_load", l.breaking_load));
	l.winch_rate = double(s.get("winch_rate", l.winch_rate));
	world.lines.push_back(l);
	return int(world.lines.size()) - 1;
}

void SimWorld::set_mooring_winch(int line, double target_length) {
	ERR_FAIL_INDEX(line, int(world.lines.size()));
	world.lines[line].winch_target = target_length;
}

void SimWorld::release_mooring_line(int line) {
	ERR_FAIL_INDEX(line, int(world.lines.size()));
	// Let go: infinitely slack (kept in the list so indices stay valid).
	world.lines[line].rest_length = 1e9;
	world.lines[line].winch_target = -1.0;
}

Array SimWorld::get_mooring_lines() const {
	Array out;
	for (const ph::MooringLine &l : world.lines) {
		Dictionary d;
		d["body"] = l.body;
		const ph::HullBody &b = world.body(l.body);
		const ph::Vec3 f = b.hull_origin() + b.rotation() * l.fairlead_hull - world.origin;
		const ph::Vec3 p = l.bollard - world.origin;
		d["fairlead"] = Vector3(f.x, f.y, f.z);
		d["bollard"] = Vector3(p.x, p.y, p.z);
		d["tension"] = l.tension;
		d["length"] = l.length;
		d["rest_length"] = l.rest_length;
		d["parted"] = l.parted;
		d["released"] = l.rest_length >= 1e8;
		out.push_back(d);
	}
	return out;
}

int SimWorld::add_tug(int id, const Vector3 &point, double max_force) {
	ERR_FAIL_INDEX_V(id, world.body_count(), -1);
	ph::Tug t;
	t.body = id;
	t.point_hull = { point.x, point.y, point.z };
	t.max_force = max_force;
	t.force_rate = max_force / 6.0;
	world.tugs.push_back(t);
	return int(world.tugs.size()) - 1;
}

void SimWorld::set_tug(int tug, double command, double direction) {
	ERR_FAIL_INDEX(tug, int(world.tugs.size()));
	world.tugs[tug].command = command;
	world.tugs[tug].command_direction = direction;
}

Array SimWorld::get_tugs() const {
	Array out;
	for (const ph::Tug &t : world.tugs) {
		Dictionary d;
		d["body"] = t.body;
		const ph::HullBody &b = world.body(t.body);
		const ph::Vec3 p = b.hull_origin() + b.rotation() * t.point_hull - world.origin;
		d["point"] = Vector3(p.x, p.y, p.z);
		d["force"] = t.force;
		d["direction"] = t.direction;
		out.push_back(d);
	}
	return out;
}

double SimWorld::get_contact_depth() const {
	return world.last_penetration;
}

double SimWorld::get_body_clearance(int id) const {
	ERR_FAIL_INDEX_V(id, world.body_count(), 0.0);
	if (world.obstacles == nullptr) {
		return 1e4;
	}
	double best = 1e4;
	for (const ph::Vec3 &v : world.body(id).workspace.world_vertices) {
		const marisim::ocean::ObstacleSample o = world.obstacles->sample(v.x, v.z);
		// Hull below the top of the solid it's next to (a flared bow or deck edge overhangs).
		const double top = o.cell_depth <= 0.0f ? -double(o.cell_depth) : 2.0;
		if (v.y < top) {
			best = std::min(best, double(o.distance));
		}
	}
	return best;
}
