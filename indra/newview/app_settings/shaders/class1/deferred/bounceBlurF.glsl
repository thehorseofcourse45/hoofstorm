/**
 * @file bounceBlurF.glsl
 * @brief Bounced light, step 4: small blur along the surface, half resolution. See doc/vulkan/bounced-light-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color; // as the input

uniform sampler2D diffuseMap;       // bounced light, a: distance as in bouncePrepareF.glsl
uniform vec2 bounce_res;            // its size
uniform vec2 screen_res;
uniform mat4 inv_proj;

vec4 getNorm(vec2 pos_screen);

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
    float dist = texelFetch(diffuseMap, q, 0).a;
    if (dist <= 0.0)
    {
        frag_color = vec4(0.0);
        return;
    }

    vec2 tc = pickedCoord(q);
    vec3 pos = viewPosition(tc, dist);
    vec3 norm = normalize(getNorm(tc).xyz);
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int y = -2; y <= 2; ++y)
    {
        for (int x = -2; x <= 2; ++x)
        {
            ivec2 sq = clamp(q + ivec2(x, y), ivec2(0), last);
            vec4 s = texelFetch(diffuseMap, sq, 0);
            if (s.a <= 0.0)
            {
                continue;
            }
            // distance from the plane of this pixel's surface, so light stays on its own side of an edge or corner
            float off = abs(dot(norm, viewPosition(pickedCoord(sq), s.a) - pos));
            float weight = exp(-0.22 * float(x * x + y * y) - off / (0.005 * dist + 0.01));
            sum += s.rgb * weight;
            total += weight;
        }
    }

    frag_color = vec4(sum / max(total, 1e-4), dist);
}
