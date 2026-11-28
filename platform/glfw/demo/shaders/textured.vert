#version 450
// Textured quad (S6): position + UV per vertex, per-draw offset / scale / tint
// from the transient uniform ring (set 0, binding 0, dynamic uniform buffer).
// Quad texturé : position + UV par sommet, décalage / échelle / teinte par
// dessin depuis l'anneau uniforme transitoire.

layout(location = 0) in vec2 in_position;
layout(location = 1) in vec2 in_uv;

layout(set = 0, binding = 0) uniform Draw
{
	vec4 offset_scale; // xy offset, zw scale
	vec4 tint;
} draw;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_tint;

void main()
{
	out_uv = in_uv;
	out_tint = draw.tint;
	gl_Position = vec4(in_position * draw.offset_scale.zw + draw.offset_scale.xy, 0.0, 1.0);
}
