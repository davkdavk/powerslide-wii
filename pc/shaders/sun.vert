#version 460
layout(push_constant) uniform Push { mat4 clip; } push;
layout(location = 0) in vec3 a_position;
layout(location = 0) out float v_depth;
void main() { gl_Position = push.clip * vec4(a_position, 1.0); v_depth = gl_Position.z; }
