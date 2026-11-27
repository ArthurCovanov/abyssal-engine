#version 450
#extension GL_ARB_separate_shader_objects : enable

// Quad with vertex attributes (DESIGN-0003 S4): binding 0 per vertex
// (position vec2, colour vec3), binding 1 per instance (offset vec2).
// Push constants: angle, aspect (same block as triangle.vert).
// Quad avec attributs de vertex : position + couleur par vertex, décalage par instance.

layout(push_constant) uniform PushConstants {
    float angle;
    float aspect;
} pc;

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inOffset;

layout(location = 0) out vec3 fragColor;

void main() {
    float c = cos(pc.angle);
    float s = sin(pc.angle);
    vec2 p = vec2(c * inPosition.x - s * inPosition.y, s * inPosition.x + c * inPosition.y) + inOffset;
    float aspect = (pc.aspect > 0.0) ? pc.aspect : 1.0;
    gl_Position = vec4(p.x / aspect, p.y, 0.0, 1.0);
    fragColor = inColor;
}
