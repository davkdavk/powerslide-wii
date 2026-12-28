#version 450
// As game.vert, for the road that cars throw their shadows on.
layout(push_constant) uniform Push { mat4 clip; vec4 fog; vec4 fog_colour; vec4 sun[3]; vec4 fine; } push;
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_colour;	// alpha, blue, green, red, as the bytes of 0xRRGGBBAA come in
layout(location = 2) in vec2 a_place;
layout(location = 0) out vec4 v_colour;
layout(location = 1) out vec2 v_place;
layout(location = 2) out vec4 v_fog;	// the fog's colour, and how much of it, before it is kept to 0 to 1
layout(location = 3) out vec4 v_sun;	// place in the wide picture from the sun, depth in it, distance from the camera
layout(location = 4) out vec2 v_near;	// place in the fine picture round the player's car

void main()
{
	vec4 p0 = vec4(a_position, 1.0);
	vec4 p = push.clip * p0; gl_Position = p;
	float away = p.w;
	v_colour = a_colour.wzyx;
	v_place = a_place;
	v_fog = vec4(push.fog_colour.rgb, p.w * push.fog.x + push.fog.y);
	v_sun = vec4(dot(push.sun[0], p0), dot(push.sun[1], p0), dot(push.sun[2], p0), away);
	v_near = v_sun.xy * push.fine.x + push.fine.yz;
}
