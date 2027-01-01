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
layout(set = 0, binding = 5) uniform sampler2D u_bounce;
layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_fog;
layout(location = 3) in vec4 v_sun;
layout(location = 4) in vec2 v_near;
layout(location = 5) in vec3 v_at;
layout(location = 6) in vec3 v_normal;
layout(location = 7) in vec3 v_place3;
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

float grain(ivec3 p)
{
	uvec3 q = uvec3(p);
	uint h = q.x * 374761393u + q.y * 668265263u + q.z * 1440662683u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.0;
}
float noise(vec3 p)
{
	ivec3 i = ivec3(floor(p));
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(grain(i), grain(i + ivec3(1, 0, 0)), f.x), mix(grain(i + ivec3(0, 1, 0)), grain(i + ivec3(1, 1, 0)), f.x), f.y),
		mix(mix(grain(i + ivec3(0, 0, 1)), grain(i + ivec3(1, 0, 1)), f.x), mix(grain(i + ivec3(0, 1, 1)), grain(i + ivec3(1, 1, 1)), f.x), f.y), f.z);
}
// The grain that the pictures of 1998 are too coarse for: fine on roads, and softly uneven where the ground is loose.
// Each size goes before it gets smaller than a pixel.
float grit(vec3 p, float pixel, float loose)
{
	float a = clamp(1.5 - pixel / 0.07, 0.0, 1.0), b = clamp(1.5 - pixel / 0.13, 0.0, 1.0), c = clamp(1.5 - pixel / 0.3, 0.0, 1.0);
	float h = (noise(p * 13.0) - 0.5) * 0.022 * a + (noise(p * 7.1 + 3.7) - 0.5) * 0.030 * b;
	if(loose > 0.0 && c > 0.0)
		h += loose * c * ((noise(p * 3.3 + 9.1) - 0.5) * 0.045 + (noise(p.zxy * 1.7 + 1.3) - 0.5) * 0.06);
	return h;
}

// How much more or less light a surface gets where its picture shows a stone or a crack. Three looks at the picture give its
// slope across the screen, and that turns the surface (M. Mikkelsen, "Bump mapping unparametrized surfaces on the GPU").
float relief()
{
	vec2 a = dFdx(v_place), b = dFdy(v_place);
	const vec3 bright = vec3(0.3, 0.59, 0.11);
	float here = dot(textureGrad(u_pictures[push.draw.picture], v_place, a, b).rgb, bright);
	float across = dot(textureGrad(u_pictures[push.draw.picture], v_place + a, a, b).rgb, bright) - here;
	float down = dot(textureGrad(u_pictures[push.draw.picture], v_place + b, a, b).rgb, bright) - here;
	vec3 sx = dFdx(v_at), sy = dFdy(v_at), n = dot(v_normal, v_normal) > 0.01 ? normalize(v_normal) : normalize(cross(sx, sy));
	if(dot(n, v_at) > 0.0)
		n = -n;
	vec3 r1 = cross(sy, n), r2 = cross(n, sx);
	float det = dot(sx, r1);
	float rough = 0.8 + 1.1 * min(push.draw.deep, 1.5);
	across *= rough;
	down *= rough;
	vec3 px = dFdx(v_place3), py = dFdy(v_place3);
	float pixel = max(length(px), length(py)), fine = 0.0;
	if(pixel < 0.45)
	{
		float loose = smoothstep(0.24, 0.45, push.draw.deep);
		fine = grit(v_place3, pixel, loose);
		across += grit(v_place3 + px, pixel, loose) - fine;
		down += grit(v_place3 + py, pixel, loose) - fine;
	}
	vec3 slope = sign(det) * (across * r1 + down * r2);
	vec3 turned = normalize(abs(det) * n - slope), sun = normalize(push.draw.toSun);
	return (1.0 + fine * 2.0) * clamp(1.0 + 1.3 * (dot(turned, sun) - dot(n, sun)), 0.4, 1.7);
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
	vec3 bare = c.rgb;	// what it is painted with, without any light
	c = KIND == 2 ? vec4(c.rgb * min(v_colour.rgb * 2.0, vec3(4.0)), 1.0) : c * v_colour;
	if(SHADE == 1)
		c.rgb *= 1.0 - 0.75 * shadow(KIND == 2 ? 0.7 : -1.5);
	if(SHADE == 2)
	{
		if(KIND == 1 && push.draw.deep > 0.05)
			c.rgb *= relief();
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
		if(SHINE)
		{
			// Light that the surroundings and the sky throw on it. The painted light has a little of that in it where it is bright.
			float painted = dot(v_colour.rgb, vec3(0.3, 0.5, 0.2)) * (KIND == 2 ? 2.0 : 1.0);
			c.rgb += bare * texelFetch(u_bounce, at, 0).rgb * (0.85 - 0.5 * clamp(painted, 0.0, 1.0)) * sqrt(l.y);
			c.rgb *= push.draw.fog_colour.a;
			// So much light would end in flat white: it bends from 0.75 on.
			vec3 over = max(c.rgb - 0.75, 0.0);
			c.rgb = min(c.rgb, 0.75) + 0.25 * over / (over + 0.25);
		}
	}
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
