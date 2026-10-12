#[compute]
#version 450
/**
 * Turbulence channel (plan step 6), one pass per step after the ship waves: scroll, advect
 * (semi-Lagrangian, by the induced current plus the waves' surface velocity grad phi),
 * diffuse, add sources, decay. Writes the next state and the render texture
 * (foam, bubbles, current x, current z). Mirrors TurbulenceSim::step
 * (native/src/ocean/turbulence.cpp).
 */
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer Previous { vec4 prev[]; };
layout(std430, set = 0, binding = 1) restrict writeonly buffer Next { vec4 next[]; };
layout(std430, set = 0, binding = 2) restrict readonly buffer Waves { vec2 waves[]; }; // (h, phi), current origin
layout(std430, set = 0, binding = 3) restrict readonly buffer PatchInfo { ivec4 info[]; }; // (x0, z0, w, h), (cell offset, 0, 0, 0)
layout(std430, set = 0, binding = 4) restrict readonly buffer PatchData { float data[]; }; // 5 per cell
layout(rgba32f, set = 0, binding = 5) restrict writeonly uniform image2D turbulence;
layout(std430, set = 0, binding = 6) restrict readonly buffer Cells { vec4 cells[]; }; // water, damping, depth, blend

layout(push_constant) uniform Params {
	int n;
	int shift_x;
	int shift_z;
	int patch_count;
	float dt;
	float cell;
	float diffusion; // diffusivity * dt / cell^2
	float wave_advection;
	float decay_foam;
	float decay_bubbles;
	float decay_current;
	float max_foam;
	float breaking_foam;
	float absorbed_power;
	int obstacles;
	int pad;
} pc;

vec4 old(ivec2 p) {
	return (p.x < 0 || p.y < 0 || p.x >= pc.n || p.y >= pc.n) ? vec4(0.0) : prev[p.y * pc.n + p.x];
}

float phi(ivec2 p) {
	p = clamp(p, ivec2(0), ivec2(pc.n - 1));
	return waves[p.y * pc.n + p.x].y;
}

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return; // no barriers in this shader

	const ivec2 p = id + ivec2(pc.shift_x, pc.shift_z);
	const vec4 here = old(p);
	vec2 u = here.zw;
	u.x += pc.wave_advection * (phi(id + ivec2(1, 0)) - phi(id - ivec2(1, 0))) / (2.0 * pc.cell);
	u.y += pc.wave_advection * (phi(id + ivec2(0, 1)) - phi(id - ivec2(0, 1))) / (2.0 * pc.cell);

	const vec2 d = vec2(p) - u * pc.dt / pc.cell;
	const vec2 f = floor(d);
	const vec2 t = d - f;
	const ivec2 i0 = ivec2(f);
	const vec4 a = mix(old(i0), old(i0 + ivec2(1, 0)), t.x);
	const vec4 b = mix(old(i0 + ivec2(0, 1)), old(i0 + ivec2(1, 1)), t.x);
	const vec4 lap = old(p + ivec2(1, 0)) + old(p - ivec2(1, 0)) + old(p + ivec2(0, 1)) + old(p - ivec2(0, 1)) - 4.0 * here;
	vec4 v = mix(a, b, t.y) + pc.diffusion * lap;

	for (int k = 0; k < pc.patch_count; ++k) {
		const ivec4 r = info[2 * k];
		const ivec2 local = id - r.xy;
		if (local.x >= 0 && local.y >= 0 && local.x < r.z && local.y < r.w) {
			const int o = (info[2 * k + 1].x + local.y * r.z + local.x) * 5;
			v.x += data[o] * pc.dt;
			v.y += data[o + 1] * pc.dt;
			const float relax = 1.0 - exp(-data[o + 2] * pc.dt);
			v.zw += (vec2(data[o + 3], data[o + 4]) - v.zw) * relax;
		}
	}
	if (pc.obstacles != 0) {
		const vec4 c = cells[id.y * pc.n + id.x];
		const float limit = 0.4 * c.z;
		if (limit > 0.0) {
			// Breaking: depth-limited (|h| > 0.4 depth) or absorbed by a shore sponge.
			const float hh = abs(waves[id.y * pc.n + id.x].x);
			const float over = max(clamp(hh / limit - 1.0, 0.0, 1.0), clamp(c.y * hh * hh / pc.absorbed_power, 0.0, 1.0));
			v.xy += pc.breaking_foam * over * pc.dt;
		}
		if (c.x == 0.0) v = vec4(0.0);
	}
	v *= vec4(pc.decay_foam, pc.decay_bubbles, pc.decay_current, pc.decay_current);
	v.xy = clamp(v.xy, 0.0, pc.max_foam);
	next[id.y * pc.n + id.x] = v;
	imageStore(turbulence, id, v);
}
