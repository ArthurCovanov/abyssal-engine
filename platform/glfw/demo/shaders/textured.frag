#version 450
// Textured quad (S6): texture + sampler (set 0, binding 1) times the tint.
// Quad texturé : texture + sampler multipliés par la teinte.

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_tint;

layout(set = 0, binding = 1) uniform sampler2D albedo;

layout(location = 0) out vec4 out_colour;

void main()
{
	out_colour = texture(albedo, in_uv) * in_tint;
}
