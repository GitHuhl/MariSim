#pragma once
// Far-field turbulent wake: a ribbon of past stern positions (plan step 4). Recorded by the
// physics step, so it is deterministic and costs nothing to keep for distant ships. The
// renderer turns it into a strip whose width grows as start_width + spread * sqrt(age).
// Pure C++.

#include "math.h"

#include <deque>
#include <vector>

namespace marisim::physics {

struct WakeSettings {
	Vec3 stern_point_hull; // where the wake starts, hull frame (default: stern, keel line)
	double start_width = 8.0; // m, at age 0
	double spread = 3.0; // m per sqrt(s): width = start_width + spread * sqrt(age)
	double spacing = 2.0; // m between samples
	double max_interval = 0.5; // s; emit at least this often while moving
	double max_age = 240.0; // s; older samples are dropped
	double full_intensity_speed = 6.0; // m/s at which intensity reaches 1
};

struct WakeSample {
	double x = 0.0, z = 0.0; // world
	double time = 0.0; // emission time (physics clock)
	double along = 0.0; // cumulative track length at emission, m
	double intensity = 0.0; // 0..1
};

// Strip geometry in render space (world minus origin), two vertices per sample, oldest first.
struct WakeMesh {
	std::vector<Vec3> positions; // y = 0
	std::vector<double> age, intensity, across, along; // per vertex; across = -1 (port) / +1
	std::vector<int> indices;
};

class WakeTrail {
public:
	WakeSettings settings;

	// Call once per physics step with the stern position (world) and the hull's speed.
	void record(double time, double x, double z, double speed);
	void clear() { samples.clear(); }
	const std::deque<WakeSample> &get_samples() const { return samples; }
	double width_at(double age) const;
	// head: current stern position, appended as an age-0 point so the strip reaches the hull.
	void build_mesh(double time, double head_x, double head_z, double head_intensity, const Vec3 &origin, WakeMesh &out) const;

private:
	std::deque<WakeSample> samples;
};

} // namespace marisim::physics
