/**
 * @file bounceTemporalF.glsl
 * @brief Bounced light, step 3: blends the gathered light with earlier frames, half resolution. See doc/vulkan/bounced-light-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color; // rgb: light, a: distance as in bouncePrepareF.glsl

uniform sampler2D diffuseMap;       // bounceSearchF.glsl output of this frame
uniform sampler2D bumpMap;          // output of this shader in the last frame
uniform vec2 bounce_res;            // size of both
uniform vec2 screen_res;
uniform mat4 inv_proj;
uniform mat4 bounce_prev;           // view space of this frame to clip space of the last one
uniform int bounce_history;         // 0: there is no usable last frame

const float NEW_SHARE = 0.1;

// center of the full size pixel that bouncePrepareF.glsl picked for half size pixel q
vec2 pickedCoord(ivec2 q)
{
    return (vec2(q * 2 + ivec2((q.x ^ q.y) & 1)) + 0.5) / screen_res;
}

vec3 viewPosition(vec2 tc, float dist)
{
    vec4 ray = inv_proj * vec4(tc * 2.0 - 1.0, 1.0, 1.0);
    return ray.xyz * (dist / -ray.z);
}

void main()
{
    ivec2 q = ivec2(gl_FragCoord.xy);
    ivec2 last = ivec2(bounce_res) - 1;
    vec4 cur = texelFetch(diffuseMap, q, 0);
    float dist = cur.a;
    if (dist <= 0.0)
    {
        frag_color = vec4(0.0);
        return;
    }

    // range of this frame's light nearby: older light outside it no longer fits the scene
    vec3 sum = vec3(0.0);
    vec3 square = vec3(0.0);
    float total = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            vec4 s = texelFetch(diffuseMap, clamp(q + ivec2(x, y), ivec2(0), last), 0);
            float weight = exp(-abs(s.a - dist) / (0.05 * dist + 0.02)) + ((x == 0 && y == 0) ? 1e-3 : 0.0);
            sum += s.rgb * weight;
            square += s.rgb * s.rgb * weight;
            total += weight;
        }
    }
    vec3 mean = sum / total;
    vec3 spread = 1.0 * sqrt(max(square / total - mean * mean, vec3(0.0)));

    // Without a match the average is a calmer start than the single value.
    vec3 light = mean;
    vec4 clip = bounce_prev * vec4(viewPosition(pickedCoord(q), dist), 1.0);
    if (bounce_history == 1 && clip.w > 0.0)
    {
        vec2 old_tc = clip.xy / clip.w * 0.5 + 0.5;
        if (all(greaterThan(old_tc, vec2(0.0))) && all(lessThan(old_tc, vec2(1.0))))
        {
            // bilinear by hand, skipping pixels of another surface; clip.w is the distance in the last frame
            vec2 p = old_tc * bounce_res - 0.5;
            ivec2 corner = ivec2(floor(p));
            vec2 f = p - floor(p);
            vec3 old = vec3(0.0);
            float found = 0.0;
            for (int i = 0; i < 4; ++i)
            {
                ivec2 o = ivec2(i & 1, i >> 1);
                vec4 s = texelFetch(bumpMap, clamp(corner + o, ivec2(0), last), 0);
                float weight = mix(1.0 - f.x, f.x, float(o.x)) * mix(1.0 - f.y, f.y, float(o.y));
                weight *= (abs(s.a - clip.w) < 0.05 * clip.w + 0.02) ? 1.0 : 0.0;
                old += s.rgb * weight;
                found += weight;
            }
            if (found > 0.1)
            {
                old = clamp(old / found, mean - spread, mean + spread);
                light = mix(old, cur.rgb, NEW_SHARE);
            }
        }
    }

    frag_color = vec4(max(light, vec3(0.0)), dist);
}
