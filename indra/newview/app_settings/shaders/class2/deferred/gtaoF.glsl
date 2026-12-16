/**
 * @file class2/deferred/gtaoF.glsl
 * Half-resolution checkerboard representative-pixel GTAO pass.
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color;

in vec2 vary_fragcoord;

uniform sampler2D depthMap;
uniform vec2 screen_res;

vec4 getPosition(vec2 pos_screen);
vec4 getNorm(vec2 pos_screen);
float calcAmbientOcclusion(vec4 pos, vec3 norm, vec2 pos_screen);

void main()
{
    ivec2 q = ivec2(gl_FragCoord.xy);
    ivec2 full_size = max(ivec2(screen_res + 0.5), ivec2(2));
    ivec2 base = q * 2;
    bool take_max = ((q.x ^ q.y) & 1) != 0;

    ivec2 rep_px = clamp(base, ivec2(0), full_size - 1);
    float min_d = 1.0;
    ivec2 min_px = rep_px;
    float max_d = -1.0;
    ivec2 max_px = rep_px;

    for (int dy = 0; dy < 2; ++dy)
    {
        for (int dx = 0; dx < 2; ++dx)
        {
            ivec2 p = clamp(base + ivec2(dx, dy), ivec2(0), full_size - 1);
            float d = texelFetch(depthMap, p, 0).r;
            if (d < min_d)
            {
                min_d = d;
                min_px = p;
            }
            if (d < 0.9999 && d > max_d)
            {
                max_d = d;
                max_px = p;
            }
        }
    }

    float rep_depth = (take_max && max_d > 0.0) ? max_d : min_d;
    rep_px = (take_max && max_d > 0.0) ? max_px : min_px;

    if (rep_depth >= 0.9999)
    {
        frag_color = vec4(1.0, rep_depth, 0.0, 1.0);
        return;
    }

    vec2 rep_uv = (vec2(rep_px) + 0.5) / vec2(full_size);
    vec4 pos = getPosition(rep_uv);
    vec4 norm = getNorm(rep_uv);
    float ao = calcAmbientOcclusion(pos, norm.xyz, rep_uv);

    frag_color = vec4(clamp(ao, 0.0, 1.0), rep_depth, 0.0, 1.0);
}
