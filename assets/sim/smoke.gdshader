shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, shadows_disabled, vertex_lighting, specular_disabled;
/**
 * Exhaust smoke (SmokeRenderer): soft camera-facing puffs, lit by the Sun, Moon and sky so they are
 * dark at night. An instance's X axis is as long as the puff's radius, its Y axis is how far the
 * puff is drawn out along the plume, COLOR.r its optical depth through the middle.
 * All puffs have one colour, so the order they blend in doesn't show.
 */

uniform vec3 smoke_color : source_color = vec3(0.42, 0.41, 0.40);

varying flat float thickness;

void vertex() {
	float size = length(MODEL_MATRIX[0].xyz);
	vec3 centre = (VIEW_MATRIX * vec4(MODEL_MATRIX[3].xyz, 1.0)).xyz;
	// Puffs around the camera fade out: they would fill the screen, which is slow and hides everything.
	thickness = COLOR.r * smoothstep(0.5, 2.0, -centre.z / size);
	vec2 along = (VIEW_MATRIX * vec4(MODEL_MATRIX[1].xyz, 0.0)).xy;
	float reach = length(along);
	vec2 dir = reach > 1e-4 ? along / reach : vec2(0.0, 1.0);
	VERTEX = centre + vec3(dir * VERTEX.y * (size + reach) + vec2(dir.y, -dir.x) * VERTEX.x * size, 0.0);
	NORMAL = normalize((VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz + vec3(0.0, 0.0, 0.5));
	POSITION = thickness > 0.0 ? PROJECTION_MATRIX * vec4(VERTEX, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
	MODELVIEW_MATRIX = mat4(1.0);
	MODELVIEW_NORMAL_MATRIX = mat3(1.0);
}

void fragment() {
	vec2 p = UV * 2.0 - 1.0;
	float soft = max(0.0, 1.0 - dot(p, p));
	ALBEDO = smoke_color;
	ROUGHNESS = 1.0;
	ALPHA = 1.0 - exp(-2.0 * thickness * soft * soft);
}
