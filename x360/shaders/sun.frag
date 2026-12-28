#version 450
layout(location = 0) in float v_depth;
layout(location = 0) out vec4 o_colour;

void main()
{
	o_colour = vec4(1.0, v_depth, 0.0, 1.0);
}
