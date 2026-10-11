#pragma once
// Small radix-2 FFT for the CPU wave sampler. Pure C++ (no Godot), double precision,
// deterministic: fixed operation order, precomputed twiddles.

#include <complex>
#include <vector>

namespace marisim::ocean {

using Complex = std::complex<double>;

// Plain complex product. std::complex's operator* goes through the NaN-recovering __muldc3
// unless -ffast-math is on, which is several times slower in hot loops.
inline Complex cmul(const Complex &a, const Complex &b) {
	return Complex(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real());
}

// No exceptions (godot-cpp builds with -fno-exceptions): errors are return values.

// Unnormalized inverse 2D DFT, in place, on a row-major size x size grid:
//   out[r][c] = sum_{u,v} in[u][v] * exp(+2*pi*i*(u*r + v*c)/size)
// This is the transform the GPU pipeline (fft_compute.glsl) performs.
class InverseFFT2D {
public:
	explicit InverseFFT2D(int size = 0);
	bool resize(int size); // false unless size is a power of two
	int size() const { return n; }
	void transform(std::vector<Complex> &grid) const;
	// grid must hold size*size values. Only rows listed in `nonzero_rows` may hold nonzero
	// input (others must be 0).
	void transform(std::vector<Complex> &grid, const std::vector<int> &nonzero_rows) const;

private:
	void transform_row(Complex *row) const; // in place, contiguous
	void transpose(const Complex *src, Complex *dst) const;

	int n = 0;
	std::vector<int> bit_reverse;
	// Stage s (butterfly span 2^(s+1)) uses stage_twiddles[2^s - 1 + j] = exp(+i*pi*j/2^s).
	std::vector<Complex> stage_twiddles;
	mutable std::vector<Complex> scratch; // n*n, for the column pass
};

bool is_power_of_two(int x);
int next_power_of_two(int x);

} // namespace marisim::ocean
