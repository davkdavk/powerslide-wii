#version 450
// A car's body or wheel: up to six lamps, all in the camera's space.
layout(push_constant) uniform Push {
	mat4 clip;
	vec4 fog;
	vec4 fog_colour;
	vec4 view[3];
	vec4 ambient;
	vec4 lamp[6];
	vec4 light[6];
} push;
layout(location = 0) in vec3 a_position;
layout(location = 2) in vec2 a_place;
layout(location = 3) in vec4 a_normal;	// 64ths, read as 127ths
layout(location = 0) out vec4 v_colour;
layout(location = 1) out vec2 v_place;
layout(location = 2) out vec4 v_fog;

vec3 lamp(vec3 at, vec3 normal, vec4 place, vec4 colour)
{
	return colour.rgb * max(dot(normal, normalize(place.xyz - at)), 0.0);
}

void main()
{
	vec4 p = vec4(a_position, 1.0);
	vec3 n = a_normal.xyz * (127.0 / 64.0);
	vec3 at = vec3(dot(push.view[0], p), dot(push.view[1], p), dot(push.view[2], p));
	vec3 normal = vec3(dot(push.view[0].xyz, n), dot(push.view[1].xyz, n), dot(push.view[2].xyz, n));
	vec3 sum = push.ambient.rgb;
	sum += lamp(at, normal, push.lamp[0], push.light[0]);
	sum += lamp(at, normal, push.lamp[1], push.light[1]);
	sum += lamp(at, normal, push.lamp[2], push.light[2]);
	sum += lamp(at, normal, push.lamp[3], push.light[3]);
	sum += lamp(at, normal, push.lamp[4], push.light[4]);
	sum += lamp(at, normal, push.lamp[5], push.light[5]);
	gl_Position = push.clip * p;
	v_colour = vec4(sum, 1.0);
	v_place = a_place;
	v_fog = vec4(push.fog_colour.rgb, gl_Position.w * push.fog.x + push.fog.y);
}
