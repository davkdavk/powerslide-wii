#version 450
// Track, shadows, dust and 2D: coloured vertices, which only have to be moved.
layout(push_constant) uniform Push { mat4 clip; vec4 fog; vec4 fog_colour; } push;
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_colour;	// alpha, blue, green, red, as the bytes of 0xRRGGBBAA come in
layout(location = 2) in vec2 a_place;
layout(location = 0) out vec4 v_colour;
layout(location = 1) out vec2 v_place;
layout(location = 2) out vec4 v_fog;	// the fog's colour, and how much of it, before it is kept to 0 to 1

void main()
{
	vec4 p = push.clip * vec4(a_position, 1.0); gl_Position = p;
	v_colour = a_colour.wzyx;
	v_place = a_place;
	v_fog = vec4(push.fog_colour.rgb, p.w * push.fog.x + push.fog.y);
}
