#version 450
// Cars: their light is sent halved, as the Wii stops it at 1.
layout(set = 0, binding = 0) uniform sampler2D u_picture;
layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_fog;
layout(location = 0) out vec4 o_colour;

void main()
{
	vec4 c = vec4(texture(u_picture, v_place).rgb * min(v_colour.rgb * 2.0, vec3(4.0)), 1.0);
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
