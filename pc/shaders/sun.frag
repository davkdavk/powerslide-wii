#version 450
layout(location = 0) in float v_depth;
layout(location = 0) out vec4 o_colour;

void main()
{
	// The depth in two bytes, 255ths and 255ths of those. Both can be blurred and still add up.
	float depth = clamp(v_depth, 0.0, 1.0) * 255.0;
	float high = floor(depth);
	o_colour = vec4(1.0, high / 255.0, depth - high, 1.0);
}
