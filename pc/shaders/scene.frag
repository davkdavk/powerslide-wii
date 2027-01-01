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
	float a = clamp(1.5 - pixel / 0.03, 0.0, 1.0), b = clamp(1.5 - pixel / 0.055, 0.0, 1.0), c = clamp(1.5 - pixel / 0.12, 0.0, 1.0);
	float h = (noise(p * 13.0) - 0.5) * 0.022 * a + (noise(p * 7.1 + 3.7) - 0.5) * 0.030 * b;
	if(loose > 0.0 && c > 0.0)
		h += loose * c * ((noise(p * 3.3 + 9.1) - 0.5) * 0.045 + (noise(p.zxy * 1.7 + 1.3) - 0.5) * 0.06);
	return h;
}

// A picture's brightness. Close up, where one of its pixels covers many of the screen's, a smooth curve goes through them (a
// cubic B-spline out of four looks, after Sigg and Hadwiger): straight lines from one to the next would show as little squares.
float bright(vec2 at, vec2 a, vec2 b, float near)
{
	const vec3 grey = vec3(0.3, 0.59, 0.11);
	float plain = dot(textureGrad(u_pictures[push.draw.picture], at, a, b).rgb, grey);
	if(near <= 0.0)
		return plain;
	vec2 size = vec2(textureSize(u_pictures[push.draw.picture], 0)), p = at * size - 0.5, f = fract(p), c = p - f;
	vec2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0, w1 = 2.0 / 3.0 - f * f * (1.0 - f * 0.5), w3 = f * f * f / 6.0, w2 = 1.0 - w0 - w1 - w3;
	vec2 s0 = w0 + w1, s1 = w2 + w3, t0 = (c - 0.5 + w1 / s0) / size, t1 = (c + 1.5 + w3 / s1) / size;
	float curve = (dot(textureLod(u_pictures[push.draw.picture], vec2(t0.x, t0.y), 0.0).rgb, grey) * s0.x + dot(textureLod(u_pictures[push.draw.picture], vec2(t1.x, t0.y), 0.0).rgb, grey) * s1.x) * s0.y
		+ (dot(textureLod(u_pictures[push.draw.picture], vec2(t0.x, t1.y), 0.0).rgb, grey) * s0.x + dot(textureLod(u_pictures[push.draw.picture], vec2(t1.x, t1.y), 0.0).rgb, grey) * s1.x) * s1.y;
	return mix(plain, curve, near);
}

// How much more or less light a surface gets where its picture shows a stone or a crack. Three looks at the picture give its
// slope across the screen, and that turns the surface (M. Mikkelsen, "Bump mapping unparametrized surfaces on the GPU").
vec3 g_turned = vec3(0.0);	// which way the surface looks once it is uneven
float g_fine = 0.0;
float relief()
{
	vec2 a = dFdx(v_place), b = dFdy(v_place);
	// How many of the picture's pixels one of the screen's goes along. Steps of less than half of one would only find rounding.
	vec2 size = vec2(textureSize(u_pictures[push.draw.picture], 0));
	float stepA = length(a * size), stepB = length(b * size), near = clamp(2.0 - 2.0 * max(stepA, stepB), 0.0, 1.0);
	float moreA = max(1.0, 0.5 / max(stepA, 1e-5)), moreB = max(1.0, 0.5 / max(stepB, 1e-5));
	float here = bright(v_place, a, b, near);
	float across = (bright(v_place + a * moreA, a, b, near) - here) / moreA;
	float down = (bright(v_place + b * moreB, a, b, near) - here) / moreB;
	vec3 sx = dFdx(v_at), sy = dFdy(v_at), n = dot(v_normal, v_normal) > 0.01 ? normalize(v_normal) : normalize(cross(sx, sy));
	if(dot(n, v_at) > 0.0)
		n = -n;
	vec3 r1 = cross(sy, n), r2 = cross(n, sx);
	float det = dot(sx, r1);
	float rough = 0.8 + 1.1 * min(push.draw.deep, 1.5);
	// Seen so flat that a pixel takes in several of the picture's, neighbours have nothing to do with each other any more.
	rough *= clamp(1.45 - 0.45 * max(stepA, stepB), 0.0, 1.0);
	across *= rough;
	down *= rough;
	vec3 px = dFdx(v_place3), py = dFdy(v_place3);
	float pixel = max(length(px), length(py)), fine = 0.0;
	if(pixel < 0.18)
	{
		float loose = smoothstep(0.24, 0.45, push.draw.deep);
		fine = grit(v_place3, pixel, loose);
		across += grit(v_place3 + px, pixel, loose) - fine;
		down += grit(v_place3 + py, pixel, loose) - fine;
	}
	vec3 slope = sign(det) * (across * r1 + down * r2);
	vec3 turned = normalize(abs(det) * n - slope), sun = normalize(push.draw.toSun);
	g_turned = turned;
	g_fine = fine;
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
	if(SHADE == 2 && SHINE && push.draw.daylight.a > 0.0)
	{
		if(push.draw.gloss < 0.0)	// a lamp
		{
			o_colour = vec4(mix(min(bare * 1.15, vec3(1.0)), v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
			return;
		}
		if(KIND == 1 && push.draw.deep > 0.05)
			relief();
		vec3 n = g_turned;
		if(dot(n, n) < 0.5)
			n = dot(v_normal, v_normal) > 0.01 ? normalize(v_normal) : normalize(cross(dFdx(v_at), dFdy(v_at)));
		if(dot(n, v_at) > 0.0 && KIND != 2)
			n = -n;
		ivec2 at = found();
		vec3 seen = texelFetch(u_light, at, 0).rgb;
		vec4 round = texelFetch(u_bounce, at, 0), shown = texelFetch(u_mirror, at, 0);
		vec3 sun = push.draw.daylight.rgb * (seen.r * seen.b), toSun = normalize(push.draw.toSun), eye = normalize(v_at);
		float indoors = smoothstep(0.35, 0.9, round.a);
		vec3 painted = linear(min(v_colour.rgb * (KIND == 2 ? 1.4 : 1.0), vec3(1.5)));
		vec3 light = sun * max(dot(n, toSun), 0.0) + (round.rgb + painted * mix(push.draw.painted.x, push.draw.painted.y, indoors)) * seen.g;
		vec3 lit = albedo(bare) * (1.0 + g_fine * 2.0) * light;
		if(KIND == 2)
		{
			float edge = pow(1.0 - clamp(abs(dot(n, eye)), 0.0, 1.0), 4.0), paint = clamp(dot(bare, vec3(0.6)) + 0.1, 0.1, 1.0);
			lit += shown.rgb * (0.07 + 0.6 * edge) * paint;
			lit += sun * pow(max(dot(reflect(eye, n), toSun), 0.0), 90.0) * 1.5 * paint * smoothstep(0.12, 0.45, dot(bare, vec3(0.333)));	// the sun itself in the paint
		}
		else
			lit = lit * (1.0 - 0.6 * shown.a) + shown.rgb * shown.a;
		// As film takes it (K. Narkowicz's fit of the ACES curve): bright things keep their colour, and dark ones their depth.
		vec3 x = lit * push.draw.daylight.a;
		x = clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
		x = mix(vec3(dot(x, vec3(0.25, 0.6, 0.15))), x, 0.96);
		c.rgb = pow(x, vec3(1.0 / 2.2));
	}
	else if(SHADE == 2)
	{
		if(KIND == 1 && push.draw.deep > 0.05)
		{
			float shape = relief();
			c.rgb *= shape;
		}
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
