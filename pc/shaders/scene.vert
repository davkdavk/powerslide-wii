#version 460
#include "common.glsl"
// Track, cars, dust and 2D. A car is lit by up to six lamps, all in the camera's space; the rest brings its colour along.
layout(constant_id = 0) const bool LIT = false;
layout(push_constant, scalar) uniform Push { Draw draw; } push;
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_colour;	// alpha, blue, green, red, as the bytes of 0xRRGGBBAA come in
layout(location = 2) in vec2 a_place;
layout(location = 3) in vec4 a_normal;	// 64ths, read as 127ths
invariant gl_Position;	// it is drawn twice, the first time for the depth alone
layout(location = 0) out vec4 v_colour;
layout(location = 1) out vec2 v_place;
layout(location = 2) out vec4 v_fog;
layout(location = 3) out vec4 v_sun;	// place in the wide picture from the sun, depth in it, distance from the camera
layout(location = 4) out vec2 v_near;	// place in the fine picture round the player's car
layout(location = 5) out vec3 v_at;		// in the camera's space
layout(location = 6) out vec3 v_normal;
layout(location = 8) out float v_closed;	// whether this is ice under ice
layout(location = 7) out vec3 v_place3;	// where on the track

void main()
{
	Draw d = push.draw;
	vec4 p = vec4(a_position, 1.0), colour = a_colour;
	vec3 normal = a_normal.xyz;
	if(d.far != 0ul)
	{
		float much = coarse(length(vec3(dot(d.view[0], p), dot(d.view[1], p), dot(d.view[2], p))));
		if(much > 0.0)
		{
			Far f = Fars(d.far).f[gl_VertexIndex];
			p.xyz = mix(p.xyz, f.at, much);
			colour = mix(colour, unpackUnorm4x8(f.colour), much);
			normal = mix(normal, unpackSnorm4x8(f.normal).xyz, much);
		}
	}
	gl_Position = d.clip * p;
	v_at = vec3(dot(d.view[0], p), dot(d.view[1], p), dot(d.view[2], p));
	v_normal = vec3(0.0);
	if(!LIT && normal != vec3(0.0))	// the track's, where it has been given a shape
		v_normal = vec3(dot(d.view[0].xyz, normal), dot(d.view[1].xyz, normal), dot(d.view[2].xyz, normal));
	v_colour = colour.wzyx;
	if(LIT)
	{
		vec3 n = a_normal.xyz * (127.0 / 64.0);
		v_normal = vec3(dot(d.view[0].xyz, n), dot(d.view[1].xyz, n), dot(d.view[2].xyz, n));
		vec3 sum = d.ambient.rgb;
		for(int i = 0; i < 6; ++i)
			sum += d.light[i].rgb * max(dot(v_normal, normalize(d.lamp[i].xyz - v_at)), 0.0);
		v_colour = vec4(sum, 1.0);
	}
	v_closed = LIT ? 0.0 : a_normal.w;
	v_place = a_place;
	v_place3 = a_position;
	v_fog = vec4(d.fog_colour.rgb, gl_Position.w * d.fog.x + d.fog.y);
	v_sun = vec4(dot(d.sun[0], p), dot(d.sun[1], p), dot(d.sun[2], p), gl_Position.w);
	v_near = v_sun.xy * d.fine.x + d.fine.yz;
}
