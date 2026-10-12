#[compute]
#version 450
/**
 * Ship waves (eWave), last pass: normalise the inverse FFTs (one per depth level), blend them
 * by each cell's local depth, mask solid cells, store the new state (h, phi) and write the
 * render texture: (height, dh/dx, dh/dz, 0) per cell. Texel (i, j) = world cell
 * (origin_x + i, origin_z + j).
 */
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer Level0 { vec2 z0[]; };
layout(std430, set = 0, binding = 1) restrict readonly buffer Level1 { vec2 z1[]; };
layout(std430, set = 0, binding = 2) restrict readonly buffer Level2 { vec2 z2[]; };
layout(std430, set = 0, binding = 3) restrict readonly buffer Level3 { vec2 z3[]; };
layout(std430, set = 0, binding = 4) restrict readonly buffer Cells { vec4 cells[]; }; // water, damping, depth, blend
layout(std430, set = 0, binding = 5) restrict writeonly buffer State { vec2 state[]; };
layout(rgba32f, set = 0, binding = 6) restrict writeonly uniform image2D waves;

layout(push_constant) uniform Params {
	int n;
	float cell;
	float inv_n2;
	int levels;
} pc;

vec2 level_value(int k, int i) {
	return k == 0 ? z0[i] : (k == 1 ? z1[i] : (k == 2 ? z2[i] : z3[i]));
}

vec2 blended(ivec2 p) {
	p = clamp(p, ivec2(0), ivec2(pc.n - 1));
	const int i = p.y * pc.n + p.x;
	const vec4 c = cells[i];
	if (pc.levels == 1) return z0[i] * pc.inv_n2 * c.x;
	const int l0 = min(int(c.w), pc.levels - 1);
	const int l1 = min(l0 + 1, pc.levels - 1);
	const float f = c.w - float(l0);
	return mix(level_value(l0, i), level_value(l1, i), f) * pc.inv_n2 * c.x;
}

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return;
	const vec2 v = blended(id);
	state[id.y * pc.n + id.x] = v;
	const float dhdx = (blended(id + ivec2(1, 0)).x - blended(id - ivec2(1, 0)).x) / (2.0 * pc.cell);
	const float dhdz = (blended(id + ivec2(0, 1)).x - blended(id - ivec2(0, 1)).x) / (2.0 * pc.cell);
	imageStore(waves, id, vec4(v.x, dhdx, dhdz, 0.0));
}
