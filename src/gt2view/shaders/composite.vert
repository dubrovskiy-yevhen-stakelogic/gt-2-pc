#version 450
#ifdef GT2_WEBGL
precision highp float;
precision highp int;
#define GT2_VARYING(n)
#define gl_VertexIndex gl_VertexID // GLSL ES 3.00 names the vertex builtin gl_VertexID
#else
#define GT2_VARYING(n) layout(location = n)
#endif

// Attribute-less fullscreen triangle: three vertices from gl_VertexIndex alone, so it draws with an empty VAO.
GT2_VARYING(0) out vec2 outUv;

void main() {
    vec2 uv = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    outUv = uv;
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
