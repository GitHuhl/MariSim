#[compute]
#version 450
/**
 * Ship waves (eWave): advance every Fourier mode exactly over dt.
 *   dh/dt = a phi, dphi/dt = -g h, a = |k| tanh(|k| depth), omega^2 = g a
 * Input Z = H + i Phi (spectra of the real fields h, phi); H and Phi are recovered from Z(k)
 * and Z(-k). The layout may be transposed: only |k| and the -k index are used, both symmetric.
 */
#define PI 3.141592653589793
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer In { vec2 zin[]; };
layout(std430, set = 0, binding = 1) restrict writeonly buffer Out { vec2 zout[]; };

layout(push_constant) uniform Params {
	int n;
	float cell;
	float dt;
	float gravity;
	float depth;
	float viscosity;
	float pad0;
	float pad1;
} pc;

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return;
	const ivec2 m = (ivec2(pc.n) - id) % pc.n;
	const vec2 zk = zin[id.y * pc.n + id.x];
	const vec2 zm = zin[m.y * pc.n + m.x] * vec2(1.0, -1.0); // conj(Z(-k))
	const vec2 H = 0.5 * (zk + zm);
	const vec2 d = 0.5 * (zk - zm);
	const vec2 P = vec2(d.y, -d.x); // (zk - zm) / (2i)

	const vec2 f = vec2(id.x < pc.n / 2 ? id.x : id.x - pc.n, id.y < pc.n / 2 ? id.y : id.y - pc.n);
	const float k = 2.0 * PI / (float(pc.n) * pc.cell) * length(f);
	vec2 h2 = H, p2 = vec2(0.0);
	if (k > 0.0) {
		const float a = k * tanh(min(k * pc.depth, 20.0));
		const float w = sqrt(pc.gravity * a);
		const float c = cos(w * pc.dt), s = sin(w * pc.dt);
		const float damp = exp(-2.0 * pc.viscosity * k * k * pc.dt);
		h2 = (H * c + P * (a / w * s)) * damp;
		p2 = (P * c - H * (pc.gravity / w * s)) * damp;
	}
	zout[id.y * pc.n + id.x] = h2 + vec2(-p2.y, p2.x); // h2 + i p2
}
