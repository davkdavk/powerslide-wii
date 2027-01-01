#version 460
#include "common.glsl"
// What the rays start from: which way each pixel's surface looks, what it is and how far away.
layout(constant_id = 0) const bool LIT = false;
layout(push_constant, scalar) uniform Push { Draw draw; } push;
layout(location = 5) in vec3 v_at;
layout(location = 3) in vec4 v_sun;
layout(location = 6) in vec3 v_normal;
layout(location = 8) in float v_closed;
layout(location = 0) out vec4 o_first;

void main()
{
	vec3 n = dot(v_normal, v_normal) > 0.01 ? normalize(v_normal) : normalize(cross(dFdx(v_at), dFdy(v_at)));	// cars are round where the track is flat
	if(dot(n, v_at) > 0.0)
		n = -n;
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	vec2 o = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
	// Walls of ice all round would mirror scraps of daylight from far along the tube, which look like steam.
	o_first = vec4(o, LIT ? 2.0 : 1.0 + 0.9 * push.draw.gloss * (1.0 - v_closed), v_sun.w);
}
