/**
 * @file bounceSearchF.glsl
 * @brief Bounced light, step 2: gathers the light of nearby visible surfaces, half resolution. See doc/vulkan/bounced-light-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

// Horizon search as in GTAO (Jimenez et al. 2016). Each sample that rises above the horizon found so far covers a new part of
// the hemisphere, and its colour counts by the cosine-weighted size of that part.

out vec4 frag_color; // rgb: light arriving at the surface, relative to a fully lit hemisphere, a: distance as in bouncePrepareF.glsl

uniform sampler2D diffuseMap;       // bouncePrepareF.glsl output
uniform vec2 bounce_res;            // its size
uniform vec2 screen_res;
uniform mat4 inv_proj;
uniform int bounce_slices;           // directions searched, more for snapshots
uniform float bounce_noise;         // moves the noise pattern from frame to frame

vec4 getNorm(vec2 pos_screen);

const float HALF_PI = 1.5707963;
const float REACH = 4.0;            // meters
const float MAX_REACH_UV = 0.25;    // share of the screen width
const float FADE_START = 48.0;      // meters from the camera
const float FADE_END = 64.0;
const int STEPS = 8;

float bounceIGN(vec2 px)
{
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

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

// cosine-weighted share of a slice between the view direction and horizon angle h (either sign), for normal angle n
float arc(float h, float n)
{
    return 0.25 * (cos(n) - cos(2.0 * h - n) + 2.0 * h * sin(n));
}

void main()
{
    ivec2 q = ivec2(gl_FragCoord.xy);
    ivec2 last = ivec2(bounce_res) - 1;
    float dist = texelFetch(diffuseMap, q, 0).a;

    if (dist <= 0.0 || dist >= FADE_END)
    {
        frag_color = vec4(0.0, 0.0, 0.0, dist);
        return;
    }

    vec2 tc = pickedCoord(q);
    vec3 pos = viewPosition(tc, dist);
    vec3 norm = normalize(getNorm(tc).xyz);
    vec3 view_dir = normalize(-pos);

    // half the size of REACH at this distance, in texture coordinates of each axis
    vec2 reach_uv = 0.5 * REACH / (dist * vec2(abs(inv_proj[0][0]), abs(inv_proj[1][1])));
    reach_uv *= min(1.0, MAX_REACH_UV / reach_uv.x);

    float phi = bounceIGN(gl_FragCoord.xy + bounce_noise);
    float jitter = bounceIGN(gl_FragCoord.xy + vec2(37.0, 17.0) + bounce_noise);
    vec3 light = vec3(0.0);

    for (int s = 0; s < bounce_slices; ++s)
    {
        float angle = (float(s) + phi) * (2.0 * HALF_PI / float(bounce_slices));
        vec2 dir = vec2(cos(angle), sin(angle));

        vec3 slice_dir = vec3(dir, 0.0);
        vec3 ortho_dir = slice_dir - view_dir * dot(slice_dir, view_dir);
        vec3 axis = normalize(cross(slice_dir, view_dir));
        vec3 proj_norm = norm - axis * dot(norm, axis);
        float proj_len = max(length(proj_norm), 1e-5);
        float n = sign(dot(proj_norm, ortho_dir)) * acos(clamp(dot(proj_norm, view_dir) / proj_len, -1.0, 1.0));

        for (int side = 0; side < 2; ++side)
        {
            float sgn = (side == 0) ? -1.0 : 1.0;
            // signed angle to the view direction, from the edge of the hemisphere towards the viewer
            float horizon = n + sgn * HALF_PI;

            for (int t = 0; t < STEPS; ++t)
            {
                float f = (float(t) + jitter) / float(STEPS);
                vec2 samp_tc = tc + dir * sgn * reach_uv * (f * f);
                if (any(lessThan(samp_tc, vec2(0.0))) || any(greaterThanEqual(samp_tc, vec2(1.0))))
                {
                    break;
                }

                ivec2 sq = min(ivec2(samp_tc * bounce_res), last);
                vec4 samp = texelFetch(diffuseMap, sq, 0);
                if (samp.a <= 0.0 || sq == q)
                {
                    continue;
                }

                vec2 picked = pickedCoord(sq);
                vec3 delta = viewPosition(picked, samp.a) - pos;
                float len = length(delta);
                if (len < 1e-3 || len > REACH)
                {
                    continue;
                }
                delta /= len;

                float h = sgn * acos(clamp(dot(delta, view_dir), -1.0, 1.0));
                if (sgn * (horizon - h) <= 0.0)
                {
                    continue;
                }

                // only the lit side of a surface sends light
                float facing = smoothstep(0.0, 0.1, -dot(getNorm(picked).xyz, delta));
                float share = arc(horizon, n) - arc(h, n);
                float fade = 1.0 - smoothstep(0.5 * REACH, REACH, len);
                vec2 edge = min(picked, 1.0 - picked) / 0.05;
                fade *= clamp(min(edge.x, edge.y), 0.0, 1.0);

                light += samp.rgb * (max(share, 0.0) * proj_len * facing * fade);
                horizon = h;
            }
        }
    }

    light *= (1.0 - smoothstep(FADE_START, FADE_END, dist)) / float(bounce_slices);
    frag_color = vec4(light, dist);
}
