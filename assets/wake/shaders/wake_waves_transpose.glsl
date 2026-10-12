#[compute]
#version 450
/** Ship waves (eWave): out = transpose(in) for an n x n complex grid. */
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict readonly buffer In { vec2 src[]; };
layout(std430, set = 0, binding = 1) restrict writeonly buffer Out { vec2 dst[]; };

layout(push_constant) uniform Params {
	int n;
	int pad0;
	int pad1;
	int pad2;
} pc;

void main() {
	const ivec2 id = ivec2(gl_GlobalInvocationID.xy);
	if (id.x >= pc.n || id.y >= pc.n) return;
	dst[id.x * pc.n + id.y] = src[id.y * pc.n + id.x];
}
