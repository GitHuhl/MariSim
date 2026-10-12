shader_type spatial;
render_mode world_vertex_coords, shadows_disabled;
/**
 * Water lighting model roughly follows the 2019 GDC talk: "Wakes, Explosions and Lighting: Interactive Water Simulation in Atlas".
 * Source: https://gpuopen.com/gdc-presentations/2019/gdc-2019-agtd6-interactive-water-simulation-in-atlas.pdf
 */

#define MAX_CASCADES 8    // I am unsure how to generalize this.
#define REFLECTANCE  0.02 // Reflectance from air to water (eta=1.33).

global uniform vec4 water_color : source_color;
global uniform vec4 foam_color : source_color;

uniform float roughness : hint_range(0.0, 1.0) = 0.4;
uniform float normal_strength : hint_range(0.0, 1.0) = 1.0; // Global normal strength

group_uniforms cascade_data;
uniform vec4 map_scales[MAX_CASCADES];               // Scales for displacement/normal maps. Packed: [uv scale, displacement scale, normal scale]
uniform vec4 map_offsets[MAX_CASCADES];              // Floating-origin UV offset per cascade (xy), already wrapped to [0, 1).
global uniform uint num_cascades;
global uniform sampler2DArray displacements;         // Each layer represents one wave cascade.
global uniform sampler2DArray normals : hint_normal; // Each layer represents one wave cascade.

group_uniforms wake; // Ship wakes: mask drawn by assets/wake/wake_renderer.gd (R foam, G slick, B bubbles).
uniform sampler2D wake_mask : hint_default_black, filter_linear, repeat_disable;
uniform vec4 wake_rect = vec4(0.0, 0.0, 1.0, 1.0); // xy: render-space centre (x, z); zw: size (m)
uniform sampler2D wake_noise : hint_default_white, filter_linear_mipmap, repeat_enable;
uniform vec3 wake_noise_offset = vec3(0.0, 0.0, 0.04); // xy: floating-origin offset in noise UV; z: noise UV per metre
uniform vec3 wake_bubble_color : source_color = vec3(0.12, 0.5, 0.47);
uniform float wake_slick_strength : hint_range(0.0, 1.0) = 0.9;
uniform float wake_slick_roughness : hint_range(0.0, 1.0) = 0.12;

group_uniforms ship_waves; // Kelvin wakes etc.: height field from assets/wake/ship_waves.gd (h, dh/dx, dh/dz).
uniform sampler2D ship_waves : hint_default_black, filter_linear, repeat_disable;
uniform vec4 ship_waves_rect = vec4(0.0, 0.0, 1.0, 1.0); // render-space min corner (x, z), size (x, z)

varying float wave_height;
varying float foam_factor;
varying float fresnel;
varying float surface_roughness;

// Ship waves at render-space rest position xz: (height, dh/dx, dh/dz), faded out at the grid edge.
vec3 ship_wave(vec2 xz) {
	vec2 uv = (xz - ship_waves_rect.xy) / ship_waves_rect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec3(0.0);
	vec2 edge = min(uv, 1.0 - uv);
	return textureLod(ship_waves, uv, 0.0).xyz * smoothstep(0.0, 0.05, min(edge.x, edge.y));
}

void vertex() {
	UV = VERTEX.xz;
	float distance_factor = min(exp(-(length(VERTEX.xz - CAMERA_POSITION_WORLD.xz) - 150.0)*0.007), 1.0); // Displacement amonut falls off after 150m.

	// Read displacements from displacement maps.
	vec3 displacement = vec3(0);
	for (uint i = 0U; i < num_cascades; ++i) {
		vec4 scales = map_scales[i];
		displacement += texture(displacements, vec3(UV*scales.xy + map_offsets[i].xy, float(i))).xyz * scales.z;
	}
	VERTEX += displacement * distance_factor;
	VERTEX.y += ship_wave(UV).x;
	wave_height = displacement.y;
}

/** Filter weights for a cubic B-spline. */
vec4 cubic_weights(float a) {
	float a2 = a*a;
	float a3 = a2*a;
	
	float w0 =-a3     + a2*3.0 - a*3.0 + 1.0;
	float w1 = a3*3.0 - a2*6.0         + 4.0;
	float w2 =-a3*3.0 + a2*3.0 + a*3.0 + 1.0;
	float w3 = a3;
	return vec4(w0, w1, w2, w3) / 6.0;
}

/** Performs bicubic B-spline filtering on the provided sampler. */
// Source: https://developer.nvidia.com/gpugems/gpugems2/part-iii-high-quality-rendering/chapter-20-fast-third-order-texture-filtering
vec4 texture_bicubic(in sampler2DArray sampler, in vec3 uvw) {
	vec2 dims = vec2(textureSize(sampler, 0).xy);
	vec2 dims_inv = 1.0 / dims;
	uvw.xy = uvw.xy*dims + 0.5;
	
	vec2 fuv = fract(uvw.xy);
	vec4 wx = cubic_weights(fuv.x);
	vec4 wy = cubic_weights(fuv.y);

	vec4 g = vec4(wx.xz + wx.yw, wy.xz + wy.yw);
	vec4 h = (vec4(wx.yw, wy.yw) / g + vec2(-1.5, 0.5).xyxy + floor(uvw.xy).xxyy)*dims_inv.xxyy;
	vec2 w = g.xz / (g.xz + g.yw);
    return mix(
		mix(texture(sampler, vec3(h.yw, uvw.z)), texture(sampler, vec3(h.xw, uvw.z)), w.x),
		mix(texture(sampler, vec3(h.yz, uvw.z)), texture(sampler, vec3(h.xz, uvw.z)), w.x), w.y); 
}

void fragment() {
	float map_size = float(textureSize(normals, 0).x);
	float dist = length(VERTEX.xz);

	// Ship wake at this water parcel (UV is its rest position in render space).
	vec2 wake_uv = (UV - wake_rect.xy) / wake_rect.zw + 0.5;
	vec3 wake = vec3(0.0);
	if (all(greaterThan(wake_uv, vec2(0.0))) && all(lessThan(wake_uv, vec2(1.0)))) {
		wake = clamp(texture(wake_mask, wake_uv).rgb, 0.0, 1.0);
	}
	float slick = wake.g * wake_slick_strength;

	// Read foam and normal information from normal maps.
	vec3 gradient = vec3(0);
	for (uint i = 0U; i < num_cascades; ++i) {
		vec4 scales = map_scales[i];
		vec3 coords = vec3(UV*scales.xy + map_offsets[i].xy, float(i));
		float ppm = map_size * min(scales.x, scales.y); // Pixels per meter
		// Mix between bicubic and bilinear filtering depending on the world space pixels per meter.
		// This is dependent on the tile size as well as displacement/normal map resolution.
		vec3 g = mix(texture_bicubic(normals, coords), texture(normals, coords), min(1.0, ppm*0.1)).xyw * vec3(scales.ww, 1.0);
		// Wake slick: damp short-wave cascades (tile < ~20 m fully, > ~80 m untouched) and whitecaps.
		g.xy *= mix(1.0, smoothstep(20.0, 80.0, 1.0 / scales.x), slick);
		g.z *= 1.0 - 0.8 * slick;
		gradient += g;
	}
	gradient.xy += ship_wave(UV).yz;

	foam_factor = smoothstep(0.0, 1.0, gradient.z*0.75) * exp(-dist*0.0075);
	// Wake foam: density thresholded against world-anchored noise, so aging foam breaks into lace.
	vec2 noise_uv = UV * wake_noise_offset.z + wake_noise_offset.xy;
	float n = 0.65 * texture(wake_noise, noise_uv).r + 0.35 * texture(wake_noise, noise_uv * 3.0).r;
	float lace = smoothstep(1.0 - wake.r, 1.0 - wake.r + 0.12, n) * step(0.002, wake.r);
	foam_factor = max(foam_factor, lace * exp(-dist*0.002));

	vec3 base_color = mix(water_color.rgb, wake_bubble_color, wake.b * 0.6);
	ALBEDO = mix(base_color, foam_color.rgb, foam_factor);

	gradient *= mix(0.015, normal_strength, exp(-dist*0.0175)); // Blend normal with terrain normal as distance increases.
	NORMAL = (VIEW_MATRIX * vec4(normalize(vec3(-gradient.x, 1.0, -gradient.y)), 0.0)).xyz;

	surface_roughness = mix(roughness, wake_slick_roughness, slick * (1.0 - foam_factor)); // Glassy slick.
	fresnel = mix(pow(1.0 - dot(VIEW, NORMAL), 5.0*exp(-2.69*surface_roughness)) / (1.0 + 22.7*pow(surface_roughness, 1.5)), 1.0, REFLECTANCE);
	ROUGHNESS = (1.0 - fresnel) * foam_factor + surface_roughness; // Roughness is proportional to foam/fog amount and fresnel.
}

float smith_masking_shadowing(in float cos_theta, in float alpha) {
	float a = cos_theta / (alpha * sqrt(1.0 - cos_theta*cos_theta)); // Approximate: 1.0 / (alpha * tan(acos(cos_theta)))
	float a_sq = a*a;
	return a < 1.6 ? (1.0 - 1.259*a + 0.396*a_sq) / (3.535*a + 2.181*a_sq) : 0.0;
}

// Source: https://github.com/godotengine/godot/blob/7b56111c297f24304eb911fe75082d8cdc3d4141/drivers/gles3/shaders/scene.glsl#L995
float ggx_distribution(in float cos_theta, in float alpha) {
	float a_sq = alpha*alpha;
	float d = 1.0 + (a_sq - 1.0) * cos_theta * cos_theta;
	return a_sq / (PI * d*d);
}

void light() {
	vec3 halfway = normalize(LIGHT + VIEW);
	float dot_nl = max(dot(NORMAL, LIGHT), 2e-5);
	float dot_nv = max(dot(NORMAL, VIEW), 2e-5);

	// --- SPECULAR ---
	float light_mask = smith_masking_shadowing(surface_roughness, dot_nv);
	float view_mask = smith_masking_shadowing(surface_roughness, dot_nl);
	float microfacet_distribution = ggx_distribution(dot(NORMAL, halfway), surface_roughness);
	float geometric_attenuation = 1.0 / (1.0 + light_mask + view_mask);
	SPECULAR_LIGHT += fresnel * microfacet_distribution * geometric_attenuation / (4.0 * dot_nv + 0.1) * ATTENUATION;

	// --- DIFFUSE ---
	const vec3 sss_modifier = vec3(0.9,1.15,0.85); // Subsurface scattering produces a 'greener' color.
	float sss_height = 1.0*max(0.0, wave_height + 2.5) * pow(max(dot(LIGHT, -VIEW), 0.0), 4.0) * pow(0.5 - 0.5 * dot(LIGHT, NORMAL), 3.0);
	float sss_near = 0.5*pow(dot_nv, 2.0);
	float lambertian = 0.5*dot_nl;
	DIFFUSE_LIGHT += mix((sss_height + sss_near) * sss_modifier / (1.0 + light_mask) + lambertian, foam_color.rgb, foam_factor) * (1.0 - fresnel) * ATTENUATION * LIGHT_COLOR;
}
