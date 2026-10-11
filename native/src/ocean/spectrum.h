#pragma once
// CPU replica of the GPU wave spectrum (assets/shaders/compute/spectrum_compute.glsl and the
// packing in spectrum_modulate.glsl). Same seed, same hash RNG, same spectrum, so the CPU
// sampler reproduces the waves that are rendered. Pure C++ (no Godot).

#include "fft.h"

#include <cstdint>

namespace marisim::ocean {

constexpr double G = 9.81; // Must match WaveGenerator.G and the shaders.

// Mirrors WaveCascadeParameters (assets/water/wave_cascade_parameters.gd).
struct CascadeParams {
	double tile_length_x = 50.0;
	double tile_length_y = 50.0;
	double displacement_scale = 1.0;
	double wind_speed = 20.0; // m/s
	double wind_direction_deg = 0.0;
	double fetch_length_km = 550.0;
	double swell = 0.8;
	double spread = 0.2;
	double detail = 1.0;
	double depth = 20.0; // WaveGenerator.DEPTH
	int32_t seed_x = 0;
	int32_t seed_y = 0;
	int map_size = 1024; // GPU FFT resolution of this cascade
};

// The values the GPU actually receives (push constants are 32-bit floats).
struct SpectrumInputs {
	int32_t seed_x, seed_y;
	float tile_length_x, tile_length_y;
	float alpha, peak_omega, wind_speed, angle, depth, swell, detail, spread;
};

double jonswap_alpha(double wind_speed, double fetch_length_m);
double jonswap_peak_angular_frequency(double wind_speed, double fetch_length_m);
SpectrumInputs make_spectrum_inputs(const CascadeParams &p);

// Uniform pair in [0,1] from the shader's integer hash (bit-exact).
void hash_uniform(uint32_t x, uint32_t y, float &u0, float &u1);

// Complex amplitude h0 at spectrum texel (ix, iy), 0 <= ix,iy < map_size, exactly as
// get_spectrum_amplitude() in spectrum_compute.glsl (evaluated in double).
Complex spectrum_amplitude(const SpectrumInputs &in, int ix, int iy, int map_size);

// One GPU spectrum texel: h0(k) and conj(h0(-k)), as packed by spectrum_compute.glsl.
struct SpectrumTexel {
	Complex h0;
	Complex h0_minus_conj;
};
SpectrumTexel spectrum_texel(const SpectrumInputs &in, int ix, int iy, int map_size);

} // namespace marisim::ocean
