#version 460
#include "common.glsl"
#include "facing.glsl"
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
// centroid: at the edge of a triangle, smoothed edges would otherwise read the picture from beyond its border, and dots of it show.
layout(location = 0) centroid in vec4 v_colour;
layout(location = 1) centroid in vec2 v_place;
layout(location = 2) centroid in vec4 v_fog;
layout(location = 3) in vec4 v_sun;
layout(location = 4) in vec2 v_near;
layout(location = 5) in vec3 v_at;
layout(location = 6) centroid in vec3 v_normal;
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
// 1 where a pixel's rays went out from a car and this is none, or the other way round: trace.comp adds 2 for cars. A wheel's edge must
// not take the light of the road behind it.
float other(ivec2 at)
{
	return SHADE == 3 && (texelFetch(u_bounce, at, 0).a > 1.5) != (KIND == 2) ? 1e6 : 0.0;
}
ivec2 found()
{
	ivec2 at = ivec2(gl_FragCoord.xy), most = textureSize(u_light, 0) - 1, best = at;
	float away = abs(texelFetch(u_light, at, 0).a - v_sun.w) + other(at);
	if(away > 0.02 * v_sun.w)
		for(int i = 0; i < 9; ++i)
		{
			ivec2 there = clamp(at + ivec2(i % 3 - 1, i / 3 - 1), ivec2(0), most);
			float off = abs(texelFetch(u_light, there, 0).a - v_sun.w) + other(there);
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
// The noise, and in yzw how it goes up with each side of p. (Worked out with it: asking for its neighbours too would cost four times as much.)
vec4 noise(vec3 p)
{
	ivec3 i = ivec3(floor(p));
	vec3 f = fract(p), u = f * f * (3.0 - 2.0 * f), du = 6.0 * f * (1.0 - f);
	float a = grain(i), b = grain(i + ivec3(1, 0, 0)), c = grain(i + ivec3(0, 1, 0)), d = grain(i + ivec3(1, 1, 0));
	float e = grain(i + ivec3(0, 0, 1)), g = grain(i + ivec3(1, 0, 1)), h = grain(i + ivec3(0, 1, 1)), k = grain(i + ivec3(1, 1, 1));
	float k1 = b - a, k2 = c - a, k3 = e - a, k4 = a - b - c + d, k5 = a - c - e + h, k6 = a - b - e + g, k7 = -a + b + c - d + e - g - h + k;
	return vec4(a + k1 * u.x + k2 * u.y + k3 * u.z + k4 * u.x * u.y + k5 * u.y * u.z + k6 * u.z * u.x + k7 * u.x * u.y * u.z,
		du * (vec3(k1, k2, k3) + u.yzx * vec3(k4, k5, k6) + u.zxy * vec3(k6, k4, k5) + k7 * u.yzx * u.zxy));
}
// The grain that the pictures of 1998 are too coarse for: fine on roads, and softly uneven where the ground is loose.
// Each size goes before it gets smaller than a pixel. And in yzw how it goes up.
vec4 grit(vec3 p, vec3 much)
{
	vec4 sum = vec4(0.0), n;
	if(much.x > 0.0)
	{
		n = noise(p * 13.0);
		sum += vec4(n.x - 0.5, n.yzw * 13.0 * 0.85) * 0.022 * much.x;
	}
	if(much.y > 0.0)
	{
		n = noise(p * 7.1 + 3.7);
		sum += vec4(n.x - 0.5, n.yzw * 7.1 * 0.95) * 0.030 * much.y;
	}
	if(much.z > 0.0)
	{
		n = noise(p * 3.3 + 9.1);
		sum += vec4(n.x - 0.5, n.yzw * 3.3) * 0.045 * much.z;
		n = noise(p.zxy * 1.7 + 1.3);
		sum += vec4(n.x - 0.5, n.zwy * 1.7) * 0.06 * much.z;
	}
	return sum;
}

// A picture's brightness, no finer than level. Close up a smooth curve goes through its pixels (a cubic B-spline out of four
// looks, after Sigg and Hadwiger): straight lines from one to the next would show as little squares.
float bright(vec2 at, float level, vec2 size)
{
	const vec3 grey = vec3(0.3, 0.59, 0.11);
	size /= exp2(floor(level));
	vec2 p = at * size - 0.5, f = fract(p), c = p - f;
	vec2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0, w1 = 2.0 / 3.0 - f * f * (1.0 - f * 0.5), w3 = f * f * f / 6.0, w2 = 1.0 - w0 - w1 - w3;
	vec2 s0 = w0 + w1, s1 = w2 + w3, t0 = (c - 0.5 + w1 / s0) / size, t1 = (c + 1.5 + w3 / s1) / size;
	return (dot(textureLod(u_pictures[push.draw.picture], vec2(t0.x, t0.y), level).rgb, grey) * s0.x + dot(textureLod(u_pictures[push.draw.picture], vec2(t1.x, t0.y), level).rgb, grey) * s1.x) * s0.y
		+ (dot(textureLod(u_pictures[push.draw.picture], vec2(t0.x, t1.y), level).rgb, grey) * s0.x + dot(textureLod(u_pictures[push.draw.picture], vec2(t1.x, t1.y), level).rgb, grey) * s1.x) * s1.y;
}

// Which way the surface looks where its picture shows a stone or a crack, and its grain. The slopes are those of the surface
// itself: differences between one pixel of the screen and the next come in blocks of four, and show as rows of dots.
vec3 g_turned = vec3(0.0);
float g_fine = 0.0;
void uneven(float much)
{
	vec2 a = dFdx(v_place), b = dFdy(v_place);
	vec3 sx = dFdx(v_at), sy = dFdy(v_at), n = facing_(v_at, v_normal, sx, sy);
	vec3 slope = vec3(0.0);
	float det = a.x * b.y - a.y * b.x;
	if(abs(det) > 1e-14)
	{
		// How the track goes on with each side of the picture. Exact, as a triangle is flat.
		vec3 along = (sx * b.y - sy * a.y) / det, up = (sy * a.x - sx * b.x) / det;
		vec2 size = vec2(textureSize(u_pictures[push.draw.picture], 0));
		float level = max(log2(max(length(a * size), length(b * size))), 0.0), step_ = 0.75 * exp2(level);
		vec2 to = vec2(step_) / size;
		float du = (bright(v_place + vec2(to.x, 0.0), level, size) - bright(v_place - vec2(to.x, 0.0), level, size)) / (2.0 * to.x);
		float dv = (bright(v_place + vec2(0.0, to.y), level, size) - bright(v_place - vec2(0.0, to.y), level, size)) / (2.0 * to.y);
		vec3 over = cross(along, up);
		float area = dot(over, over);
		if(area > 1e-12)
			slope = (cross(up, over) * du + cross(over, along) * dv) / area * (0.8 + 1.1 * min(push.draw.deep, 1.5)) * much;
	}
	float pixel = max(length(dFdx(v_place3)), length(dFdy(v_place3)));
	if(pixel < 0.2)
	{
		vec3 sizes = clamp(1.6 - pixel / vec3(0.032, 0.058, 0.125), 0.0, 1.0);
		sizes.z *= smoothstep(0.24, 0.45, push.draw.deep);
		vec4 fine = grit(v_place3, sizes);
		vec3 g = fine.yzw;
		g_fine = fine.x;
		slope += vec3(dot(push.draw.view[0].xyz, g), dot(push.draw.view[1].xyz, g), dot(push.draw.view[2].xyz, g)) * much;
	}
	slope -= n * dot(n, slope);
	// No steeper than about 40 degrees.
	slope /= 1.0 + length(slope) * 0.7;
	g_turned = normalize(n - slope);
}

// How much more or less light that gets than a smooth surface would.
float relief()
{
	uneven(0.85 * push.draw.look.x);
	vec3 n = facing_(v_at, v_normal, dFdx(v_at), dFdy(v_at)), sun = normalize(push.draw.toSun);
	return (1.0 + g_fine * 2.0) * clamp(1.0 + 1.3 * (dot(g_turned, sun) - dot(n, sun)), 0.4, 1.7);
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
			uneven(0.5 * push.draw.look.x);
		vec3 n = KIND == 2 ? normalize(v_normal) : facing_(v_at, v_normal, dFdx(v_at), dFdy(v_at));
		vec3 turned = dot(g_turned, g_turned) > 0.5 ? g_turned : n;
		ivec2 at = found();
		vec3 seen = texelFetch(u_light, at, 0).rgb;
		vec4 round = texelFetch(u_bounce, at, 0), shown = texelFetch(u_mirror, at, 0);
		vec3 sun = push.draw.daylight.rgb * seen.r, toSun = normalize(push.draw.toSun), eye = normalize(v_at);
		float indoors = smoothstep(0.35, 0.9, round.a > 1.5 ? round.a - 2.0 : round.a);
		vec3 painted = linear(min(v_colour.rgb * (KIND == 2 ? 1.4 : 1.0), vec3(1.5)));
		// Every stone in full contrast would make rock look like beaten metal: it stays near what the whole face gets.
		float facing = max(dot(n, toSun), 0.0), face = facing * smoothstep(0.0, 0.12, facing);
		float falls = clamp(max(dot(turned, toSun), 0.0), face * 0.55, face * 1.35 + 0.05 * smoothstep(0.0, 0.05, facing));
		vec3 light = sun * falls + (round.rgb + painted * mix(push.draw.painted.x, push.draw.painted.y, indoors)) * seen.b * seen.g;
		vec3 lit = albedo(bare) * (1.0 + g_fine * 1.5) * light;
		if(KIND == 2 && push.draw.gloss <= 0.0)	// not the wheels
		{
			float edge = pow(1.0 - clamp(abs(dot(n, eye)), 0.0, 1.0), 4.0), paint = clamp(dot(bare, vec3(0.6)) + 0.1, 0.1, 1.0);
			lit += shown.rgb * shown.a * (0.07 + 0.6 * edge) * paint;
			lit += sun * pow(max(dot(reflect(eye, n), toSun), 0.0), 90.0) * 1.5 * paint * smoothstep(0.12, 0.45, dot(bare, vec3(0.333)));	// the sun itself in the paint
		}
		else if(KIND != 2)
			lit = lit * (1.0 - 0.6 * shown.a) + shown.rgb * shown.a;
		// As film takes it (K. Narkowicz's fit of the ACES curve): bright things keep their colour, and dark ones their depth.
		vec3 x = lit * push.draw.daylight.a;
		x = clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
		x = clamp(mix(vec3(dot(x, vec3(0.25, 0.6, 0.15))), x, 0.96 * push.draw.look.y), 0.0, 1.0);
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
		if(SHINE && KIND == 2 && push.draw.gloss <= 0.0)
		{
			vec3 n = normalize(v_normal), eye = normalize(v_at);
			float edge = pow(1.0 - clamp(abs(dot(n, eye)), 0.0, 1.0), 4.0);
			float paint = clamp(dot(c.rgb, vec3(0.6)) + 0.1, 0.15, 1.0);	// dark rubber and holes shine less
			c.rgb = (c.rgb * l.x + texelFetch(u_mirror, at, 0).rgb * (0.16 + 0.70 * edge) * paint) * l.y;
		}
		else if(SHINE && KIND != 2)
		{
			vec4 shown = texelFetch(u_mirror, at, 0);
			c.rgb = (c.rgb * l.x * (1.0 - 0.5 * shown.a) + shown.rgb * shown.a) * l.y;
		}
		else
			c.rgb *= l.x * l.y;
		c.rgb = max(mix(vec3(dot(c.rgb, vec3(0.25, 0.6, 0.15))), c.rgb, push.draw.look.y), vec3(0.0)) * pow(push.draw.look.z, 0.5);
	}
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
