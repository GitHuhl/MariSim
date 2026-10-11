shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, depth_test_disabled, shadows_disabled, fog_disabled;
/**
 * Far-wake ribbon, drawn top-down into the wake mask (see wake_renderer.gd).
 * Output channels, read by water.gdshader:
 *   R = foam density (white near the stern, thins into lace with age, then gone)
 *   G = slick (short waves and whitecaps damped: the glassy path; lives for minutes)
 *   B = bubbles (turquoise subsurface tint)
 * Vertex data from SimWorld.get_body_wake_arrays(): UV = (age s, intensity), UV2 = (across, along m).
 */

uniform float foam_lifetime = 40.0;   // s, e-folding time of foam density
uniform float slick_lifetime = 150.0; // s
uniform float bubble_lifetime = 18.0; // s
uniform float slick_floor = 0.4;      // even a slow ship leaves some slick

void fragment() {
	float age = UV.x;
	float intensity = UV.y;
	float across = abs(UV2.x);

	float core = 1.0 - smoothstep(0.0, 0.85, across);  // turbulent core, strongest on the centreline
	float edge = 1.0 - smoothstep(0.6, 1.0, across);   // soft ribbon edges

	float foam = intensity * core * exp(-age / foam_lifetime);
	float slick = mix(slick_floor, 1.0, intensity) * edge * exp(-age / slick_lifetime);
	float bubbles = intensity * core * exp(-age / bubble_lifetime);
	ALBEDO = vec3(foam, slick, bubbles);
}
