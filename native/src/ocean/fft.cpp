#include "fft.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace marisim::ocean {

bool is_power_of_two(int x) {
	return x > 0 && (x & (x - 1)) == 0;
}

int next_power_of_two(int x) {
	int p = 1;
	while (p < x) {
		p <<= 1;
	}
	return p;
}

InverseFFT2D::InverseFFT2D(int size) {
	if (size > 0) {
		resize(size);
	}
}

bool InverseFFT2D::resize(int size) {
	if (!is_power_of_two(size)) {
		return false;
	}
	n = size;
	int log2n = 0;
	while ((1 << log2n) < n) {
		++log2n;
	}

	bit_reverse.resize(n);
	for (int i = 0; i < n; ++i) {
		int r = 0;
		for (int b = 0; b < log2n; ++b) {
			r |= ((i >> b) & 1) << (log2n - 1 - b);
		}
		bit_reverse[i] = r;
	}

	stage_twiddles.assign(n > 1 ? n - 1 : 0, Complex());
	for (int half = 1; half < n; half <<= 1) {
		for (int j = 0; j < half; ++j) {
			const double a = M_PI * j / half;
			stage_twiddles[half - 1 + j] = Complex(std::cos(a), std::sin(a));
		}
	}
	scratch.assign(size_t(n) * n, Complex());
	return true;
}

void InverseFFT2D::transform_row(Complex *d) const {
	for (int i = 0; i < n; ++i) {
		const int j = bit_reverse[i];
		if (i < j) {
			std::swap(d[i], d[j]);
		}
	}
	for (int half = 1; half < n; half <<= 1) {
		const Complex *tw = stage_twiddles.data() + (half - 1);
		for (int start = 0; start < n; start += 2 * half) {
			Complex *lo = d + start;
			Complex *hi = lo + half;
			for (int j = 0; j < half; ++j) {
				const Complex t = cmul(hi[j], tw[j]);
				hi[j] = lo[j] - t;
				lo[j] = lo[j] + t;
			}
		}
	}
}

void InverseFFT2D::transpose(const Complex *src, Complex *dst) const {
	constexpr int B = 16;
	for (int r0 = 0; r0 < n; r0 += B) {
		for (int c0 = 0; c0 < n; c0 += B) {
			const int r1 = std::min(r0 + B, n), c1 = std::min(c0 + B, n);
			for (int r = r0; r < r1; ++r) {
				for (int c = c0; c < c1; ++c) {
					dst[size_t(c) * n + r] = src[size_t(r) * n + c];
				}
			}
		}
	}
}

void InverseFFT2D::transform(std::vector<Complex> &grid) const {
	std::vector<int> all(n);
	for (int r = 0; r < n; ++r) {
		all[r] = r;
	}
	transform(grid, all);
}

void InverseFFT2D::transform(std::vector<Complex> &grid, const std::vector<int> &nonzero_rows) const {
	// The transform of an all-zero row is zero, so only listed rows need the first pass.
	for (int r : nonzero_rows) {
		transform_row(grid.data() + size_t(r) * n);
	}
	// Columns as contiguous rows of the transpose.
	transpose(grid.data(), scratch.data());
	for (int r = 0; r < n; ++r) {
		transform_row(scratch.data() + size_t(r) * n);
	}
	transpose(scratch.data(), grid.data());
}

} // namespace marisim::ocean
