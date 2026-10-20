shader_type sky;
// The Prague sky model, baked by SkySystem (assets/sky/sky_system.gd, native PragueSky) into an
// HDR equirectangular map in Godot's panorama layout, plus the sun disc drawn analytically (its
// radiance is ~10^5 x the sky's and 0.53 degrees wide, far finer than the map). Everything is
// scaled by `exposure` (scene-linear = physical radiance x exposure). The sun disc is left out of
// the radiance cubemap: the water and other materials take the sun from the DirectionalLight, so
// it would be counted twice.

uniform sampler2D sky_map : filter_linear, repeat_enable, hint_default_black;
uniform float exposure = 1.0;
uniform vec3 sun_direction = vec3(0.0, 1.0, 0.0); // toward the sun, world space
uniform vec3 sun_radiance = vec3(0.0); // disc centre, physical (before exposure)
uniform float sun_angular_radius = 0.004654793; // rad
uniform float sun_limb_darkening = 0.6; // radiance at the limb / centre

vec2 sky_uv(vec3 dir) {
	vec2 st = vec2(atan(dir.x, dir.z), acos(clamp(dir.y, -1.0, 1.0)));
	if (st.x < 0.0) st.x += 2.0 * PI;
	return st / vec2(2.0 * PI, PI);
}

void sky() {
	vec3 c = texture(sky_map, sky_uv(EYEDIR)).rgb;
	if (!AT_CUBEMAP_PASS) {
		float cos_a = dot(EYEDIR, normalize(sun_direction));
		float r = acos(clamp(cos_a, -1.0, 1.0)) / sun_angular_radius; // 0 centre, 1 limb
		if (r < 1.0) {
			float mu = sqrt(max(0.0, 1.0 - r * r));
			c += sun_radiance * mix(sun_limb_darkening, 1.0, mu);
		}
	}
	COLOR = min(c * exposure, vec3(30000.0)); // the disc would overflow half-float buffers
}
