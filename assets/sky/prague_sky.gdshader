shader_type sky;
// The physical sky (assets/sky/sky_system.gd, native PragueSky): the Prague sky model baked into
// an HDR equirectangular map in Godot's panorama layout (sunlit and moonlit sky, night glow),
// plus what is too small or too sharp for the map, drawn analytically:
//  - the Sun's disc (limb-darkened);
//  - the Moon's disc: its phase from the Sun's direction, Lommel-Seeliger shading
//    mu0 / (mu0 + mu) (the regolith: bright to the limb, sharp terminator), earthshine on the
//    night side, hiding the stars behind it;
//  - the stars (Yale Bright Star Catalogue in a J2000 map, rotated into the local sky),
//    dimmed by the atmosphere along their airmass.
// Everything is scaled by `exposure` (scene-linear = physical radiance x exposure). Discs and
// stars are left out of the reflection cubemap: the Sun and the Moon light the scene (and glint
// on the water) through their DirectionalLights, so they'd be counted twice.

uniform sampler2D sky_map : filter_linear, repeat_enable, hint_default_black;
uniform float exposure = 1.0;
uniform vec3 sun_direction = vec3(0.0, 1.0, 0.0); // toward the Sun, world space
uniform vec3 sun_radiance = vec3(0.0); // disc centre, physical (before exposure)
uniform float sun_angular_radius = 0.004654793; // rad
uniform float sun_limb_darkening = 0.6; // radiance at the limb / centre
uniform vec3 moon_direction = vec3(0.0, -1.0, 0.0);
uniform vec3 moon_radiance = vec3(0.0); // Lommel-Seeliger scale, after the atmosphere
uniform vec3 moon_earthshine = vec3(0.0);
uniform float moon_angular_radius = 0.0045;
uniform sampler2D star_map : filter_linear, repeat_enable, hint_default_black;
uniform float star_map_scale = 1.0;
uniform mat3 world_to_j2000 = mat3(1.0);
// Extinction in magnitudes per airmass (R, G, B ~ Johnson R, V, B at a clear sea-level site).
uniform vec3 star_extinction = vec3(0.10, 0.15, 0.25);

vec2 sky_uv(vec3 dir) {
	vec2 st = vec2(atan(dir.x, dir.z), acos(clamp(dir.y, -1.0, 1.0)));
	if (st.x < 0.0) st.x += 2.0 * PI;
	return st / vec2(2.0 * PI, PI);
}

float airmass(float sin_h) {
	// Kasten & Young (1989).
	float h = degrees(asin(clamp(sin_h, 0.0, 1.0)));
	return 1.0 / (sin_h + 0.50572 * pow(h + 6.07995, -1.6364));
}

void sky() {
	vec3 c = texture(sky_map, sky_uv(EYEDIR)).rgb;
	if (!AT_CUBEMAP_PASS && EYEDIR.y > -0.01) {
		vec3 m = normalize(moon_direction);
		float on_moon = 0.0;
		float sin_r = sin(moon_angular_radius);
		if (dot(EYEDIR, m) > cos(moon_angular_radius)) {
			// Point on the visible hemisphere of the Moon: disc coordinates, then its normal.
			vec3 t1 = normalize(abs(m.y) < 0.99 ? cross(m, vec3(0.0, 1.0, 0.0)) : cross(m, vec3(1.0, 0.0, 0.0)));
			vec3 t2 = cross(t1, m);
			float x = dot(EYEDIR, t1) / sin_r;
			float y = dot(EYEDIR, t2) / sin_r;
			float r2 = x * x + y * y;
			if (r2 < 1.0) {
				on_moon = 1.0;
				float mu = sqrt(1.0 - r2);
				vec3 n = x * t1 + y * t2 - mu * m;
				float mu0 = dot(n, normalize(sun_direction));
				vec3 lit = mu0 > 0.0 ? moon_radiance * mu0 / (mu0 + mu) : vec3(0.0);
				c += lit + moon_earthshine * mu;
			}
		}
		if (on_moon < 0.5 && EYEDIR.y > 0.0) {
			vec3 q = world_to_j2000 * EYEDIR;
			float ra = atan(q.y, q.x);
			if (ra < 0.0) ra += 2.0 * PI;
			vec2 uv = vec2(ra / (2.0 * PI), acos(clamp(q.z, -1.0, 1.0)) / PI);
			vec3 stars = texture(star_map, uv).rgb / star_map_scale;
			c += stars * pow(vec3(10.0), -0.4 * star_extinction * airmass(EYEDIR.y));
		}
		float cos_a = dot(EYEDIR, normalize(sun_direction));
		float r = acos(clamp(cos_a, -1.0, 1.0)) / sun_angular_radius; // 0 centre, 1 limb
		if (r < 1.0) {
			float mu = sqrt(max(0.0, 1.0 - r * r));
			c += sun_radiance * mix(sun_limb_darkening, 1.0, mu);
		}
	}
	COLOR = min(c * exposure, vec3(30000.0)); // the Sun's disc would overflow half-float buffers
}
