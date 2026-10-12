shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, depth_test_disabled, shadows_disabled, fog_disabled;
/**
 * One far-field wave particle (a Kelvin wave packet), drawn top-down into the far-wave map
 * (far_wave_renderer.gd): RGB = (height, dh/dx, dh/dz), summed over all packets.
 * Instance data from SimWorld.get_far_wave_buffer(): basis x = across (8 sigma_w), z = along
 * (8 sigma_l); INSTANCE_CUSTOM = (amplitude, wavenumber, phase at centre, 0).
 *   h = A cos(k s + phase) exp(-s^2 / 2 sl^2) exp(-n^2 / 2 sw^2)
 */

varying vec2 sn; // along, across (m) from the packet centre
varying vec2 sigma; // sl, sw
varying vec3 wave; // amplitude, k, phase
varying vec4 axes; // along (x, z), across (x, z), unit

void vertex() {
	float along = length(MODEL_MATRIX[2].xyz);
	float across = length(MODEL_MATRIX[0].xyz);
	sn = vec2(VERTEX.z * along, VERTEX.x * across);
	sigma = vec2(along, across) / 8.0;
	wave = INSTANCE_CUSTOM.xyz;
	axes = vec4(MODEL_MATRIX[2].xz / along, MODEL_MATRIX[0].xz / across);
}

void fragment() {
	float s = sn.x, n = sn.y;
	float e = exp(-0.5 * s * s / (sigma.x * sigma.x) - 0.5 * n * n / (sigma.y * sigma.y));
	float arg = wave.y * s + wave.z;
	float h = wave.x * cos(arg) * e;
	float dhds = wave.x * e * (-wave.y * sin(arg) - s / (sigma.x * sigma.x) * cos(arg));
	float dhdn = -n / (sigma.y * sigma.y) * h;
	vec2 grad = dhds * axes.xy + dhdn * axes.zw;
	ALBEDO = vec3(h, grad);
}
