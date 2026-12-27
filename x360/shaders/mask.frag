#version 450
// Letters and dust: the texture is only how solid they are.
layout(set = 0, binding = 0) uniform sampler2D u_picture;
layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_fog;
layout(location = 0) out vec4 o_colour;

void main()
{
	vec4 c = vec4(v_colour.rgb, v_colour.a * texture(u_picture, v_place).r);
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
