#[compute]
#version 450
/**
 * Ship waves (eWave): radix-2 FFT of every row, in place, one workgroup per row.
 * sign = -1: forward (exp(-i...)), +1: inverse (unnormalized). Rows up to 1024 long.
 * All threads reach every barrier (spare threads just skip the work).
 */
#define MAX_N 1024U
#define THREADS 512U
#define PI 3.141592653589793

layout(local_size_x = 512, local_size_y = 1, local_size_z = 1) in;

layout(std430, set = 0, binding = 0) restrict buffer Work { vec2 data[]; };

layout(push_constant) uniform Params {
	int n;
	int log2n;
	float sign;
	int pad;
} pc;

shared vec2 buf[MAX_N];

void main() {
	const uint n = uint(pc.n);
	const uint row = gl_WorkGroupID.x;
	const uint tid = gl_LocalInvocationID.x;

	for (uint i = tid; i < n; i += THREADS) {
		buf[bitfieldReverse(i) >> (32U - uint(pc.log2n))] = data[row * n + i];
	}
	barrier();
	for (uint half_len = 1U; half_len < n; half_len <<= 1U) {
		for (uint b = tid; b < n / 2U; b += THREADS) {
			const uint j = b % half_len;
			const uint lo = (b / half_len) * 2U * half_len + j;
			const uint hi = lo + half_len;
			const float angle = pc.sign * PI * float(j) / float(half_len);
			const vec2 w = vec2(cos(angle), sin(angle));
			const vec2 x = buf[hi];
			const vec2 t = vec2(x.x * w.x - x.y * w.y, x.x * w.y + x.y * w.x);
			const vec2 u = buf[lo];
			buf[lo] = u + t;
			buf[hi] = u - t;
		}
		barrier();
	}
	for (uint i = tid; i < n; i += THREADS) {
		data[row * n + i] = buf[i];
	}
}
