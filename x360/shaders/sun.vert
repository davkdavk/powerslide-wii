#version 450
// A car as the sun sees it, moved straight to its place in the picture that shade_*.frag read.
layout(push_constant) uniform Push { vec4 place[3]; } push;
layout(location = 0) in vec3 a_position;
layout(location = 0) out float v_depth;

void main()
{
	vec4 p = vec4(a_position, 1.0);
	float depth = dot(push.place[2], p);
	gl_Position = vec4(dot(push.place[0], p), dot(push.place[1], p), depth, 1.0);
	v_depth = depth;
}
