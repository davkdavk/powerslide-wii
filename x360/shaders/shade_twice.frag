#version 450
// As twice.frag, with other cars' shadows. Cars: their light is sent halved, as the Wii stops it at 1.
layout(set = 0, binding = 0) uniform sampler2D u_picture;
layout(set = 0, binding = 1) uniform sampler2D u_sun;
layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_place;
layout(location = 2) in vec4 v_fog;
layout(location = 3) in vec4 v_sun;
layout(location = 4) in vec2 v_near;
layout(location = 0) out vec4 o_colour;

// What the sun sees is in one picture of 1280x768: 160 units across on the left, and finer round the player's car on the
// right. Red is whether a car is there, green and blue its depth, as much of it as there is car, so all can be blurred.
const vec2 WIDE = vec2(0.6, 1.0), FINE = vec2(0.4, 0.666667);
const float DARK = 0.75;
const float DEPTH = 200.0, REACH = 50.0;	// units from the first to the last depth; how far below a car its shadow ends

float shadow(float least)
{
	vec2 off = abs(v_near - 0.5);
	float fine = step(max(off.x, off.y), 0.47);
	vec2 at = mix(clamp(v_sun.xy, 0.004, 0.996) * WIDE, v_near * FINE + vec2(0.6, 0.0), fine);
	vec2 step_ = vec2(1.0 / 1280.0, 1.0 / 768.0) * (1.0 + 1.2 * fine);
	vec3 sum = texture(u_sun, at + step_ * vec2(-1.0, -0.4)).rgb + texture(u_sun, at + step_ * vec2(0.4, -1.0)).rgb
		+ texture(u_sun, at + step_ * vec2(1.0, 0.4)).rgb + texture(u_sun, at + step_ * vec2(-0.4, 1.0)).rgb;
	float below = (v_sun.z - (sum.g + sum.b / 255.0) / max(sum.r, 0.001)) * DEPTH;
	return sum.r * 0.25 * clamp((below - least) * 1.5, 0.0, 1.0) * clamp(1.0 - below / REACH, 0.0, 1.0) * clamp(2.8 - v_sun.w * 0.02, 0.0, 1.0);
}

void main()
{
	vec4 c = vec4(texture(u_picture, v_place).rgb * min(v_colour.rgb * 2.0, vec3(4.0)), 1.0);
	c.rgb *= 1.0 - DARK * shadow(0.7);	// cars; not from what is this close, its own bodywork
	o_colour = vec4(mix(c.rgb, v_fog.rgb, clamp(v_fog.a, 0.0, 1.0)), c.a);
}
