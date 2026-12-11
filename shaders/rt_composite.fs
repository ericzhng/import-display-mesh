#version 460 core
// Composites the OptiX image: premultiplied linear color (blended with
// GL_ONE, GL_ONE_MINUS_SRC_ALPHA) plus the depth of the traced surface, so
// the rasterized grid and axes still sort against the model.
in vec2 v_uv;
out vec4 FragColor;

layout(binding = 0) uniform sampler2D u_color;
layout(binding = 1) uniform sampler2D u_depth;

void main()
{
    vec4 color = texture(u_color, v_uv);
    if (color.a <= 0.0)
    {
        discard; // Ray missed the model: keep the background
    }
    gl_FragDepth = texture(u_depth, v_uv).r;
    FragColor = color;
}
