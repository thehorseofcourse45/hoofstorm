/**
 * @file class2/deferred/gtaoTemporalF.glsl
 * Half-resolution temporal accumulation for checkerboard GTAO.
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color;

in vec2 vary_fragcoord;

uniform sampler2D diffuseMap;   // current half-res GTAO (.r = ao, .g = rep_depth)
uniform sampler2D bumpMap;      // previous half-res history (.r = ao, .g = len/8, .b = depth)

uniform mat4 inv_proj;
uniform mat4 prev_vp;
uniform vec2 ao_half_res;
uniform float ao_history_valid;

void main()
{
    vec2 uv = vary_fragcoord.xy;
    vec4 cur = texture(diffuseMap, uv);
    float cur_ao = cur.r;
    float cur_depth = cur.g;

    if (cur_depth >= 0.9999)
    {
        frag_color = vec4(1.0, 0.0, cur_depth, 1.0);
        return;
    }

    if (ao_history_valid < 0.5)
    {
        frag_color = vec4(cur_ao, 1.0 / 8.0, cur_depth, 1.0);
        return;
    }

    vec2 texel = 1.0 / max(ao_half_res, vec2(1.0));
    float nb_min = cur_ao;
    float nb_max = cur_ao;
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (dx == 0 && dy == 0) continue;
            float s = texture(diffuseMap, clamp(uv + vec2(float(dx), float(dy)) * texel, vec2(0.001), vec2(0.999))).r;
            nb_min = min(nb_min, s);
            nb_max = max(nb_max, s);
        }
    }

    vec4 ndc = vec4(uv * 2.0 - 1.0, cur_depth * 2.0 - 1.0, 1.0);
    vec4 view_pos = inv_proj * ndc;
    view_pos /= view_pos.w;

    vec4 prev_clip = prev_vp * view_pos;
    if (prev_clip.w <= 0.0)
    {
        frag_color = vec4(cur_ao, 1.0 / 8.0, cur_depth, 1.0);
        return;
    }

    vec3 prev_ndc = prev_clip.xyz / prev_clip.w;
    vec2 prev_uv = prev_ndc.xy * 0.5 + 0.5;
    float prev_proj_depth = prev_ndc.z * 0.5 + 0.5;

    if (any(lessThan(prev_uv, vec2(0.001))) || any(greaterThan(prev_uv, vec2(0.999))))
    {
        frag_color = vec4(cur_ao, 1.0 / 8.0, cur_depth, 1.0);
        return;
    }

    vec4 prev = texture(bumpMap, prev_uv);
    float depth_tol = 0.002 * (1.0 - prev.b + 0.05);
    if (prev.b >= 0.9999 || abs(prev_proj_depth - prev.b) > depth_tol)
    {
        frag_color = vec4(cur_ao, 1.0 / 8.0, cur_depth, 1.0);
        return;
    }

    float hist_len = clamp(prev.g * 8.0, 0.0, 7.0) + 1.0;
    float clamped_hist = clamp(prev.r, nb_min, nb_max);
    float alpha = 1.0 / hist_len;
    float ao_out = mix(clamped_hist, cur_ao, alpha);

    frag_color = vec4(ao_out, hist_len / 8.0, cur_depth, 1.0);
}
