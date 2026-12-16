/**
 * @file shadowTransF.glsl
 * Translucent colored shadow caster pass (depth + multiplicative transmittance).
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color;

in vec4 post_pos;
in float target_pos_x;
in vec4 vertex_color;
in vec2 vary_texcoord0;

uniform float trans_color_pass;

vec3 translucentTransmit(vec3 col, float a)
{
    a = clamp(a, 0.0, 1.0);
    float m = max(max(col.r, col.g), col.b);
    vec3 hue = (m > 1e-4) ? (col / m) : vec3(1.0);
    return (1.0 - a) * mix(vec3(1.0), hue, smoothstep(0.0, 0.5, a));
}

void main()
{
    vec4 tex = diffuseLookup(vary_texcoord0.xy);
    vec4 base = tex * vertex_color;
    float alpha = base.a;

    if (trans_color_pass < 0.5)
    {
        if (alpha < 0.05)
        {
            discard;
        }
        frag_color = vec4(1.0);
    }
    else
    {
        if (alpha < 0.01)
        {
            discard;
        }
        frag_color = vec4(translucentTransmit(base.rgb, alpha), 1.0);
    }
}
