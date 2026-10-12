#[compute]
#version 450
/**
 * Ship waves (eWave), pass 1: scroll the grid by whole cells, derive each cell's obstacle info
 * (water/solid, shore sponge, local depth, depth-level blend) from the obstacle raster, add hull
 * pressure sources to the velocity potential, apply the edge and shore sponges and the solid
 * mask, and pack h + i*phi for the forward FFT.
 * Mirrors WakeSim::recenter / update_cell_info / step (native/src/ocean/wake_sim.cpp).
 */
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer State { vec2 state[]; };     // (h, phi)
layout(std430, set = 0, binding = 1) restrict writeonly buffer Work { vec2 work[]; };      // h + i*phi
layout(std430, set = 0, binding = 2) restrict readonly buffer PatchInfo { ivec4 info[]; }; // per patch: (x0, z0, w, h), (offset, 0, 0, 0)
layout(std430, set = 0, binding = 3) restrict readonly buffer PatchDepth { float depth[]; };
layout(rgba32f, set = 0, binding = 4) restrict readonly uniform image2D obstacles;       // depth, distance, material, 0
layout(std430, set = 0, binding = 5) restrict readonly buffer Materials { vec2 materials[]; }; // absorption, band
layout(std430, set = 0, binding = 6) restrict writeonly buffer Cells { vec4 cells[]; };   // water, damping, depth, blend

layout(push_constant) uniform Params {
	int n;
	int shift_x;
	int shift_z;
	int patch_count;
	float dt;
	float gravity;
	float source_scale;
	float sponge_cells;
	float sponge_rate;
	float field_x; // obstacle-raster coordinate of grid cell 0's centre (cell-centre based)
	float field_z;
	float ratio; // grid cell / raster cell
	float open_depth;
	int field_w; // 0: no obstacles
	int field_h;
	int levels;
	vec4 level_depth;
} pc;

float level(int k) {
	return k == 0 ? pc.level_depth.x : (k == 1 ? pc.level_depth.y : (k == 2 ? pc.level_depth.z : pc.level_depth.w));
}

// Same as depth_blend() in wake_sim.cpp.
float depth_blend(float d) {
	if (pc.levels < 2 || d <= level(0)) return 0.0;
	for (int k = 0; k + 1 < pc.levels; ++k) {
		if (d < level(k + 1)) return float(k) + log(d / level(k)) / log(level(k + 1) / level(k));
	}
	return float(pc.levels - 1);
}

// Same as ObstacleField::sample(): bilinear depth and distance, nearest material.
vec3 obstacle(vec2 f) {
	if (f.x < -0.5 || f.y < -0.5 || f.x > float(pc.field_w) - 0.5 || f.y > float(pc.field_h) - 0.5) return vec3(pc.open_depth, 1e4, 0.0);
	const ivec2 hi = ivec2(pc.field_w - 1, pc.field_h - 1);
	const ivec2 i0 = clamp(ivec2(floor(f)), ivec2(0), hi);
	const ivec2 i1 = min(i0 + 1, hi);
	const vec2 t = clamp(f - vec2(i0), 0.0, 1.0);
	const vec2 a = mix(imageLoad(obstacles, i0).xy, imageLoad(obstacles, ivec2(i1.x, i0.y)).xy, t.x);
	const vec2 b = mix(imageLoad(obstacles, ivec2(i0.x, i1.y)).xy, imageLoad(obstacles, i1).xy, t.x);
	const vec2 dd = mix(a, b, t.y);
	const float m = imageLoad(obstacles, clamp(ivec2(floor(f + 0.5)), ivec2(0), hi)).z;
	return vec3(dd, m);
}

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return; // no barriers in this shader

	vec4 cell = vec4(1.0, 0.0, pc.open_depth, depth_blend(pc.open_depth));
	if (pc.field_w > 0) {
		const vec3 o = obstacle(vec2(pc.field_x, pc.field_z) + vec2(id) * pc.ratio);
		cell.x = o.x > 0.0 ? 1.0 : 0.0;
		cell.z = max(o.x, 0.0);
		cell.y = 0.0;
		if (o.x > 0.0) {
			const vec2 mat = materials[clamp(int(o.z + 0.5), 0, 15)];
			const float r = clamp(1.0 - o.y / max(mat.y, 1e-6), 0.0, 1.0);
			cell.y = mat.x * r * r;
		}
		cell.w = depth_blend(max(o.x, 1e-3));
	}
	cells[id.y * pc.n + id.x] = cell;

	const ivec2 src = id + ivec2(pc.shift_x, pc.shift_z);
	vec2 s = (src.x >= 0 && src.y >= 0 && src.x < pc.n && src.y < pc.n) ? state[src.y * pc.n + src.x] : vec2(0.0);

	// Sources: dphi/dt += -p / rho = -g d (immersion depth d).
	float d = 0.0;
	for (int p = 0; p < pc.patch_count; ++p) {
		const ivec4 a = info[2 * p];
		const ivec2 local = id - a.xy;
		if (local.x >= 0 && local.y >= 0 && local.x < a.z && local.y < a.w) {
			d += depth[info[2 * p + 1].x + local.y * a.z + local.x];
		}
	}
	s.y -= pc.gravity * d * pc.source_scale * pc.dt;

	const float e = min(min(float(id.x) + 0.5, float(id.y) + 0.5), min(float(pc.n - id.x) - 0.5, float(pc.n - id.y) - 0.5));
	const float ramp = max(0.0, 1.0 - e / pc.sponge_cells);
	s *= exp(-pc.sponge_rate * ramp * ramp * pc.dt) * exp(-cell.y * pc.dt) * cell.x;

	work[id.y * pc.n + id.x] = s;
}
