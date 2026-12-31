shader_type particles;
render_mode disable_velocity;
/**
 * Handles where sea spray particles should spawn and determines their animation.
 */

#define MAX_CASCADES      8
#define G                 (vec3(0, -9.81, 0))

// Some definitions for convenience...
#define POSITION          (TRANSFORM[3].xyz)
#define START_POS         (USERDATA1.xyz)
#define START_TIME        (USERDATA1.w)
#define PARTICLE_SCALE    (USERDATA2.xyz)
#define PARTICLE_LIFETIME (USERDATA2.w)
#define SCALE_FACTOR      (USERDATA3.z)
#define HAS_STARTED       (USERDATA3.w)

uniform uint num_particles;
uniform vec3 particle_scale;
uniform float lifetime = 3.0; // Actual lifetime of a particle.
uniform float lifetime_randomness : hint_range(0.0, 1.0) = 0.25;

uniform vec2 wind;                 // True wind 10 m up (m/s): the way the air moves along world x and z.
uniform float drag = 0.8;          // How quickly the spray takes up the wind's speed (1/s), as in physics/spray.h.
uniform float fade_height = 1.2;   // Height above the water where 1/e of the opacity is left (m).
#define WIND_NEAR_SEA     0.78     // Wind 1 m up / wind 10 m up (SprayField::wind_profile).

group_uniforms cascade_data;
uniform vec4 map_scales[MAX_CASCADES];               // Scales for displacement/normal maps. Packed: [uv scale, displacement scale, normal scale]
uniform vec4 map_offsets[MAX_CASCADES];              // Floating-origin UV offset per cascade (xy), already wrapped to [0, 1).
global uniform uint num_cascades;
global uniform float sea_time;                       // The clock the waves run on, so spray pauses and speeds up with them.
global uniform sampler2DArray displacements;         // Each layer represents one wave cascade.
global uniform sampler2DArray normals : hint_normal; // Each layer represents one wave cascade.

// Source: https://www.shadertoy.com/view/Xt3cDn
vec3 hash32(uvec2 p) {
	p = 1103515245U * ((p >> 1U) ^ p.yx);
	uint h32 = 1103515245U * (p.x ^ (p.y>>3U));
	uint n = h32 ^ (h32 >> 16U);
    uvec3 rz = uvec3(n, n*16807U, n*48271U);
    return vec3((rz >> 1U) & uvec3(0x7FFFFFFFU)) / float(0x7FFFFFFF);
}

void set_scale(inout mat4 transform, in vec3 scale) {
	transform[0].xyz = normalize(transform[0].xyz) * scale.x;
	transform[1].xyz = normalize(transform[1].xyz) * scale.y;
	transform[2].xyz = normalize(transform[2].xyz) * scale.z;
}

void start() {
	if (RESTART_POSITION) {
		uint t = uint(sqrt(float(num_particles)));
		vec3 rand = hash32(uvec2(NUMBER, 1U) + uint(sea_time) + RANDOM_SEED);

		// These are the coords of the (roughly) equally-distributed particles within the
		// emitter's box (in local space).
		vec2 coords = (vec2(uvec2(INDEX / t, INDEX % t)) / (float(t) - 1.0) - 0.5) * 10.0;
		TRANSFORM[3].xyz = vec3(coords.x, 0, coords.y); // POSITION
		TRANSFORM = EMISSION_TRANSFORM * TRANSFORM;

		CUSTOM.z = rand.x;
		PARTICLE_LIFETIME = lifetime - lifetime*lifetime_randomness*rand.y;
		START_POS = POSITION;
		START_TIME = sea_time + rand.z*(LIFETIME - PARTICLE_LIFETIME);

		HAS_STARTED = 0.0;
		POSITION = vec3(0,-1e10,0); // idk if this is needed.
		set_scale(TRANSFORM, vec3(1e-3));
		// Rest of initialization starts after the particle's start time has passed...
	}
}

vec3 sea_displacement(vec2 at) {
	vec3 displacement = vec3(0);
	for (uint i = 0U; i < num_cascades; ++i) {
		vec3 scales = map_scales[i].xyz;
		displacement += texture(displacements, vec3(at*scales.xy + map_offsets[i].xy, float(i))).xyz * scales.z;
	}
	return displacement;
}

// Source: https://iquilezles.org/articles/functions/
float exp_impulse(float x, float k) {
    float h = k*x;
    return h * exp(1.0 - h);
}

void process() {
	if (sea_time > START_TIME + PARTICLE_LIFETIME) {
		ACTIVE = false;
	} else if (sea_time >= START_TIME) {
		if (HAS_STARTED == 0.0) { // Particle has just started according to its start time.
			// --- PARTICLE INITIALIZATION ---
			// Read foam and normal information from normal maps.
			vec3 gradient = vec3(0);
			for (uint i = 0U; i < num_cascades; ++i)
				gradient += texture(normals, vec3(START_POS.xz*map_scales[i].xy + map_offsets[i].xy, float(i))).xyw;
			vec3 normal = normalize(vec3(-gradient.x, 1.0, -gradient.y));
			float foam = gradient.z;
			float normal_factor = mix(0.25, 1.0, min((normal.y - 0.92) / (0.99 - 0.92), 1.0)); // [0.92..0.99] -> [0.25..1]
			float foam_factor = mix(0.25, 1.0, min((foam - 0.9) / (1.0 - 0.9), 1.0));          // [0.90..1.00] -> [0.25..1]

			ACTIVE = normal_factor >= 0.0 && normal_factor <= 1.0 && foam > 0.9;
			SCALE_FACTOR = normal_factor*foam_factor;
			// Size of particle is based on foam amount and is flattened based on normal height.
			PARTICLE_SCALE = vec3(foam_factor * (float(ACTIVE) + 1e-3));
			PARTICLE_SCALE *= vec3(1, normal_factor, 1);
			PARTICLE_SCALE *= particle_scale;
			HAS_STARTED = 1.0;
		}

		if (ACTIVE) {
			float t = (sea_time - START_TIME) / PARTICLE_LIFETIME;
			CUSTOM.a = exp_impulse(t, 10.0); // For use in mesh shader (`sea_spray.gdshader`)

			// --- PARTICLE POSITION SHAPING ---
			// Read displacements from displacement maps. Particles which are active will follow the
			// displacement map for their lifetime.
			vec3 displacement = sea_displacement(START_POS.xz);
			// We multiply the horizontal displacement by a factor < 1 to prevent jittering that occasionally
			// occurs from this method.
			displacement *= vec3(0.75,1,0.75);
			// The particle will follow a parabolic trajectory vertically w.r.t. the displacement height
			// so that it rises and sinks in to the ground over its lifetime.
			displacement += vec3(0, -5.0*pow(2.5*t - 0.45, 2.0)*SCALE_FACTOR + 0.5, 0);
			// The wind carries it off the crest, with the same linear drag as spray from a hull.
			float age = t*PARTICLE_LIFETIME;
			vec2 drift = wind * WIND_NEAR_SEA * (age - (1.0 - exp(-drag*age))/drag);
			POSITION = START_POS + displacement + vec3(drift.x, 0, drift.y);
			// It thins out where the water has dropped away beneath it.
			float height = displacement.y - sea_displacement(START_POS.xz + drift).y;
			CUSTOM.y = exp(-max(height - 0.5, 0.0)/fade_height); // For use in mesh shader

			// --- PARTICLE SCALE SHAPING ---
			float size = PARTICLE_LIFETIME / lifetime; // Shorter particle lifetime = smaller size.
			vec3 scale_modifier = vec3(size*size);
			// Some shaping functions to get a splash-like animation.
			scale_modifier.y *= exp_impulse(t, 3.0);
			scale_modifier.xz *= vec2(log(1.0 + t));
			set_scale(TRANSFORM, PARTICLE_SCALE*scale_modifier);
		}
	}
}
