// What gx_vk.cpp hands to the shaders. Included after #version.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_nonuniform_qualifier : require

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
};
struct Corner { vec3 at; uint colour, normal; vec2 place; };
layout(buffer_reference, scalar) readonly buffer Corners { Corner c[]; };
layout(buffer_reference, scalar) readonly buffer Indices { uint i[]; };
// One for each display list that rays can meet.
struct Thing { Corners corners; Indices indices; uint picture, car; vec3 light; uint pad; };
layout(buffer_reference, scalar) readonly buffer Things { Thing t[]; };

layout(set = 0, binding = 0) uniform sampler2D u_pictures[];

vec4 rgba(uint c) { return unpackUnorm4x8(c).wzyx; }
