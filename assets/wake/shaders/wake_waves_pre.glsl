#[compute]
#version 450
/**
 * Ship waves (eWave), pass 1 of 9: scroll the grid by whole cells, add hull pressure sources
 * to the velocity potential, apply the edge sponge, and pack h + i*phi for the forward FFT.
 * Mirrors WakeSim::recenter / WakeSim::step (native/src/ocean/wake_sim.cpp).
 */
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer State { vec2 state[]; };     // (h, phi)
layout(std430, set = 0, binding = 1) restrict writeonly buffer Work { vec2 work[]; };      // h + i*phi
layout(std430, set = 0, binding = 2) restrict readonly buffer PatchInfo { ivec4 info[]; }; // per patch: (x0, z0, w, h), (offset, 0, 0, 0)
layout(std430, set = 0, binding = 3) restrict readonly buffer PatchDepth { float depth[]; };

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
} pc;

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return; // no barriers in this shader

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
	s *= exp(-pc.sponge_rate * ramp * ramp * pc.dt);

	work[id.y * pc.n + id.x] = s;
}
