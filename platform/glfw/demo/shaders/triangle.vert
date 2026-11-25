#version 450
#extension GL_ARB_separate_shader_objects : enable

layout(push_constant) uniform PushConstants {
    float angle;
    float aspect;
} pc;

layout(location = 0) out vec3 fragColor;

// Vertices recentred on the triangle centroid so rotation (about the origin)
// spins the triangle about its own centre. Original points were
// (0,-0.5), (0.5,0.5), (-0.5,0.5) with centroid (0, +1/6); subtract that.
vec2 positions[3] = vec2[](
    vec2( 0.0, -2.0/3.0),  // was (0, -0.5)  - (0, 1/6)
    vec2( 0.5,  1.0/3.0),  // was (0.5, 0.5) - (0, 1/6)
    vec2(-0.5,  1.0/3.0)   // was (-0.5, 0.5)- (0, 1/6)
);

vec3 colors[3] = vec3[](
    vec3(1.0, 0.0, 0.0),
    vec3(0.0, 1.0, 0.0),
    vec3(0.0, 0.0, 1.0)
);

void main() {
    vec2 p = positions[gl_VertexIndex];
    float c = cos(pc.angle);
    float s = sin(pc.angle);
    vec2 rotated = vec2(c * p.x - s * p.y, s * p.x + c * p.y);
    float aspect = (pc.aspect > 0.0) ? pc.aspect : 1.0;
    rotated.x = rotated.x / aspect;
    gl_Position = vec4(rotated, 0.0, 1.0);
    fragColor = colors[gl_VertexIndex];
}
