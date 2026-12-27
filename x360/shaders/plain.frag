#version 450
// Only the vertices' colours.

layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_fog;
layout(location = 0) out vec4 o_colour;

void main()
{
	vec4 c = v_colour;
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
