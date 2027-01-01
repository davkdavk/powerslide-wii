#version 460
#include "common.glsl"
// KIND: 0 colour alone, 1 a texture times the vertices' colour, 2 that twice as bright (cars), 3 a texture that is only alpha
layout(constant_id = 1) const int KIND = 1;
// SHADE: 0 none, 1 the cars' shadows as on the consoles, 2 what the rays found
layout(constant_id = 2) const int SHADE = 0;
layout(constant_id = 3) const bool SHINE = false;
layout(push_constant, scalar) uniform Push { Draw draw; } push;
layout(set = 0, binding = 1) uniform sampler2D u_sun;
layout(set = 0, binding = 2) uniform sampler2D u_light;
layout(set = 0, binding = 4) uniform sampler2D u_mirror;
layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_fog;
layout(location = 3) in vec4 v_sun;
layout(location = 4) in vec2 v_near;
layout(location = 5) in vec3 v_at;
layout(location = 6) in vec3 v_normal;
layout(location = 0) out vec4 o_colour;

// As x360/shaders/shade_picture.frag and shade_twice.frag, whose comments say what this is.
float shadow(float least)
{
	vec2 off = abs(v_near - 0.5);
	float fine = step(max(off.x, off.y), 0.47);
	vec2 at = mix(clamp(v_sun.xy, 0.004, 0.996) * vec2(0.6, 1.0), v_near * vec2(0.4, 0.666667) + vec2(0.6, 0.0), fine);
	vec2 s = vec2(1.0 / 1280.0, 1.0 / 768.0) * (1.0 + 1.2 * fine);
	vec3 sum = textureLod(u_sun, at + s * vec2(-1.0, -0.4), 0.0).rgb + textureLod(u_sun, at + s * vec2(0.4, -1.0), 0.0).rgb
		+ textureLod(u_sun, at + s * vec2(1.0, 0.4), 0.0).rgb + textureLod(u_sun, at + s * vec2(-0.4, 1.0), 0.0).rgb;
	float below = (v_sun.z - (sum.g + sum.b / 255.0) / max(sum.r, 0.001)) * 200.0;
	return sum.r * 0.25 * clamp((below - least) * 1.5, 0.0, 1.0) * clamp(1.0 - below / 50.0, 0.0, 1.0) * clamp(2.8 - v_sun.w * 0.02, 0.0, 1.0);
}

// The rays' result, from whichever of the nearest pixels lies as far away as this one, so that edges stay clean.
ivec2 found()
{
	ivec2 at = ivec2(gl_FragCoord.xy), most = textureSize(u_light, 0) - 1, best = at;
	float away = abs(texelFetch(u_light, at, 0).a - v_sun.w);
	if(away > 0.02 * v_sun.w)
		for(int i = 0; i < 4; ++i)
		{
			ivec2 there = clamp(at + ivec2(i == 0 ? -1 : i == 1 ? 1 : 0, i == 2 ? -1 : i == 3 ? 1 : 0), ivec2(0), most);
			float off = abs(texelFetch(u_light, there, 0).a - v_sun.w);
			if(off < away)
			{
				away = off;
				best = there;
			}
		}
	return best;
}

void main()
{
	if(KIND == 0)
	{
		o_colour = vec4(mix(v_colour.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), v_colour.a);
		return;
	}
	vec4 c = texture(u_pictures[push.draw.picture], v_place);
	if(KIND == 3)
	{
		o_colour = vec4(mix(v_colour.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), v_colour.a * c.r);
		return;
	}
	c = KIND == 2 ? vec4(c.rgb * min(v_colour.rgb * 2.0, vec3(4.0)), 1.0) : c * v_colour;
	if(SHADE == 1)
		c.rgb *= 1.0 - 0.75 * shadow(KIND == 2 ? 0.7 : -1.5);
	if(SHADE == 2)
	{
		ivec2 at = found();
		vec3 found_ = texelFetch(u_light, at, 0).rgb;
		// Where the track's own painted light is low already, under roofs and behind cliffs, there is less to take away.
		float bright = smoothstep(0.12, 0.6, dot(v_colour.rgb, vec3(0.3, 0.5, 0.2)) * (KIND == 2 ? 2.0 : 1.0));
		vec2 l = vec2(found_.r * mix(1.0, found_.b, bright), mix(1.0, found_.g, 0.2 + 0.8 * bright));
		if(SHINE && KIND == 2)
		{
			vec3 n = normalize(v_normal), eye = normalize(v_at);
			float edge = pow(1.0 - clamp(abs(dot(n, eye)), 0.0, 1.0), 4.0);
			float paint = clamp(dot(c.rgb, vec3(0.6)) + 0.1, 0.15, 1.0);	// dark rubber and holes shine less
			c.rgb = (c.rgb * l.x + texelFetch(u_mirror, at, 0).rgb * (0.16 + 0.70 * edge) * paint) * l.y;
		}
		else if(SHINE)
		{
			vec4 shown = texelFetch(u_mirror, at, 0);
			c.rgb = (c.rgb * l.x * (1.0 - 0.5 * shown.a) + shown.rgb * shown.a) * l.y;
		}
		else
			c.rgb *= l.x * l.y;
	}
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
