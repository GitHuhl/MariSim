#[compute]
#version 450
/**
 * Ship waves (eWave), last pass: normalise the inverse FFT into the new state (h, phi) and
 * write the render texture: (height, dh/dx, dh/dz, 0) per cell. Texel (i, j) = world cell
 * (origin_x + i, origin_z + j).
 */
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer Work { vec2 z[]; };
layout(std430, set = 0, binding = 1) restrict writeonly buffer State { vec2 state[]; };
layout(rgba32f, set = 0, binding = 2) restrict writeonly uniform image2D waves;

layout(push_constant) uniform Params {
	int n;
	float cell;
	float inv_n2;
	float pad;
} pc;

float h_at(ivec2 p) {
	p = clamp(p, ivec2(0), ivec2(pc.n - 1));
	return z[p.y * pc.n + p.x].x * pc.inv_n2;
}

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return;
	const vec2 v = z[id.y * pc.n + id.x] * pc.inv_n2;
	state[id.y * pc.n + id.x] = v;
	const float dhdx = (h_at(id + ivec2(1, 0)) - h_at(id - ivec2(1, 0))) / (2.0 * pc.cell);
	const float dhdz = (h_at(id + ivec2(0, 1)) - h_at(id - ivec2(0, 1))) / (2.0 * pc.cell);
	imageStore(waves, id, vec4(v.x, dhdx, dhdz, 0.0));
}
