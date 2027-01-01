#version 450
layout(push_constant) uniform PC { float z; float r; float g; float b; } pc;
layout(location = 0) out vec4 vColor;
void main() {
    vec2 pos[6] = vec2[6](
        vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 0.0),
        vec2( 1.0, -1.0), vec2(1.0,  0.0), vec2(-1.0, 0.0)
    );
    gl_Position = vec4(pos[gl_VertexIndex], pc.z, 1.0);
    vColor = vec4(pc.r, pc.g, pc.b, 1.0);
}
