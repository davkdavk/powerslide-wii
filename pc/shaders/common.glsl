// What gx_vk.cpp hands to the shaders. Included after #version.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_nonuniform_qualifier : require

// Where the corners of the shaped track go far away, and what they get there, until they lie on its coarse version.
struct Far { vec3 at; uint colour, normal; };
layout(buffer_reference, scalar) readonly buffer Fars { Far f[]; };
// How far along that is, by the distance from the camera. gx_vk.cpp draws the coarse version from 230 on.
float coarse(float away) { return smoothstep(120.0, 225.0, away); }

layout(buffer_reference, scalar) readonly buffer Draw {
	mat4 clip;
	vec4 fog, fog_colour;
	vec4 view[3];
	vec4 ambient;
	vec4 lamp[6], light[6];
	vec4 sun[3], fine;
	uint picture;
	float gloss, deep;
	vec3 toSun;
	uint64_t far;	// Fars, or 0
	vec4 daylight;	// with full rays: the sun's colour and strength, and how far the eye opens; 0: the light is as painted
	vec2 painted;	// how much of the painted light is left then, in the open and under roofs
	vec3 look;	// the player's own settings, 1 being as it is meant: surface detail, colour, and how bright
};
struct Corner { vec3 at; uint colour, normal; vec2 place; };
layout(buffer_reference, scalar) readonly buffer Corners { Corner c[]; };
layout(buffer_reference, scalar) readonly buffer Indices { uint i[]; };
// One for each display list that rays can meet.
struct Thing { Corners corners; Indices indices; uint picture, car; vec3 light; uint pad; };
layout(buffer_reference, scalar) readonly buffer Things { Thing t[]; };

// Lamps near the camera, in its space.
struct Lamp { vec3 at; float size; vec3 colour; float pad; };
layout(buffer_reference, scalar) readonly buffer Lamps { vec3 sun; float sky; vec2 painted; vec2 pad; Lamp l[]; };

layout(set = 0, binding = 0) uniform sampler2D u_pictures[];

// Light adds up in numbers that the eye's own curve has been taken out of.
vec3 linear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
// The pictures have light and shade of their own painted in, so they are not taken for quite as deep as they look.
vec3 albedo(vec3 c) { return pow(max(c, vec3(0.0)), vec3(1.75)) * 0.9; }
// Painted skies are more colourful than any real one.
vec3 skylight(vec3 c) { c = linear(c); return mix(vec3(dot(c, vec3(0.3, 0.5, 0.2))), c, 0.5); }
vec4 rgba(uint c) { return unpackUnorm4x8(c).wzyx; }
