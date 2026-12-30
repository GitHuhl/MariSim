shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded, shadows_disabled;
/**
 * Waterline spray droplets (SprayRenderer): camera-facing soft discs. Instance COLOR carries
 * (age / life, size, opacity, 1). Bright white with a little sky tint, thinning out with height
 * above the water (SprayField::opacity) and fading as droplets fall back.
 */

uniform vec3 tint : source_color = vec3(0.92, 0.95, 0.97);
uniform float opacity : hint_range(0.0, 1.0) = 0.55;

varying float age;
varying float thinning;

void vertex() {
	age = COLOR.r;
	thinning = COLOR.b;
	// Billboard: keep the instance's scale and position, face the camera.
	float size = length(MODEL_MATRIX[0].xyz);
	vec3 centre = MODEL_MATRIX[3].xyz;
	vec3 right = INV_VIEW_MATRIX[0].xyz;
	vec3 up = INV_VIEW_MATRIX[1].xyz;
	// Droplets stretch a little at launch (sheet), round out as they slow.
	vec3 world = centre + (right * VERTEX.x + up * VERTEX.y * (1.0 + 0.8 * (1.0 - age))) * size;
	POSITION = PROJECTION_MATRIX * VIEW_MATRIX * vec4(world, 1.0);
}

void fragment() {
	vec2 p = UV * 2.0 - 1.0;
	float r2 = dot(p, p);
	if (r2 > 1.0) discard;
	float soft = (1.0 - r2) * (1.0 - r2);
	float fade = smoothstep(1.0, 0.6, age) * smoothstep(0.0, 0.05, age + 0.01);
	ALBEDO = tint;
	ALPHA = opacity * soft * fade * thinning;
}
