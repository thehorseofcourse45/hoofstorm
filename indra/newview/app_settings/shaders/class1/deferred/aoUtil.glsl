/**
 * @file class1/deferred/aoUtil.glsl
 *
 * $LicenseInfo:firstyear=2007&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2007, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

uniform sampler2D   noiseMap;
uniform sampler2D   depthMap;

uniform float ssao_radius;
uniform float ssao_max_radius;
uniform float ssao_factor;
uniform float ssao_factor_inv;

uniform mat4 inv_proj;
uniform vec2 screen_res;

vec2 getScreenCoordinateAo(vec2 screenpos)
{
    vec2 sc = screenpos.xy * 2.0;
    return sc - vec2(1.0, 1.0);
}

float getDepthAo(vec2 pos_screen)
{
    float depth = texture(depthMap, pos_screen).r;
    return depth;
}

vec4 getPositionAo(vec2 pos_screen)
{
    float depth = getDepthAo(pos_screen);
    vec2 sc = getScreenCoordinateAo(pos_screen);
    vec4 ndc = vec4(sc.x, sc.y, 2.0*depth-1.0, 1.0);
    vec4 pos = inv_proj * ndc;
    pos /= pos.w;
    pos.w = 1.0;
    return pos;
}

vec2 getKern(int i)
{
    vec2 kern[8];
    // exponentially (^2) distant occlusion samples spread around origin
    kern[0] = vec2(-1.0, 0.0) * 0.125*0.125;
    kern[1] = vec2(1.0, 0.0) * 0.250*0.250;
    kern[2] = vec2(0.0, 1.0) * 0.375*0.375;
    kern[3] = vec2(0.0, -1.0) * 0.500*0.500;
    kern[4] = vec2(0.7071, 0.7071) * 0.625*0.625;
    kern[5] = vec2(-0.7071, -0.7071) * 0.750*0.750;
    kern[6] = vec2(-0.7071, 0.7071) * 0.875*0.875;
    kern[7] = vec2(0.7071, -0.7071) * 1.000*1.000;

    return kern[i] / screen_res;
}

float aoIGN(vec2 px)
{
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

// Horizon-based GTAO (Jimenez et al. 2016) with distance-invariant world-space radius
float calcAmbientOcclusion(vec4 pos, vec3 norm, vec2 pos_screen)
{
    vec3 pos_world = pos.xyz;
    float view_z = max(-pos_world.z, 0.1);
    vec3 view_dir = normalize(-pos_world);

    float world_radius = max(ssao_radius, 0.35);
    float tan_x = max(abs(inv_proj[0][0]), 1e-4);
    float tan_y = max(abs(inv_proj[1][1]), 1e-4);
    vec2 uv_radius = vec2(0.5 * world_radius / (view_z * tan_x),
                          0.5 * world_radius / (view_z * tan_y));
    float max_uv = max(ssao_max_radius, 0.12);
    uv_radius = min(uv_radius, vec2(max_uv));
    if (max(uv_radius.x, uv_radius.y) * max(screen_res.x, screen_res.y) < 1.5)
    {
        return 1.0;
    }

    vec2 px = pos_screen * screen_res;
    float phi = aoIGN(px);
    float jitter = aoIGN(px + vec2(37.0, 17.0));

    float ao_sum = 0.0;
    const float kHalfPi = 1.5707963;
    const int kSlices = 2;
    const int kSteps = 3;

    for (int s = 0; s < kSlices; ++s)
    {
        float angle = (float(s) + phi) * kHalfPi;
        vec2 dir = vec2(cos(angle), sin(angle));

        vec3 slice_dir = vec3(dir.x, dir.y, 0.0);
        vec3 ortho_dir = slice_dir - view_dir * dot(slice_dir, view_dir);
        vec3 axis = cross(slice_dir, view_dir);
        float axis_len = length(axis);
        vec3 proj_norm = norm - (axis_len > 1e-5 ? (axis / axis_len) * dot(norm, axis / axis_len) : vec3(0.0));
        float proj_norm_len = max(length(proj_norm), 1e-5);
        float cos_n = clamp(dot(proj_norm, view_dir) / proj_norm_len, -1.0, 1.0);
        float n = (dot(proj_norm, ortho_dir) >= 0.0 ? 1.0 : -1.0) * acos(cos_n);

        float max_cos[2];
        max_cos[0] = cos(n - kHalfPi);
        max_cos[1] = cos(n + kHalfPi);

        for (int side = 0; side < 2; ++side)
        {
            float sgn = (side == 0) ? -1.0 : 1.0;
            vec2 step_uv = dir * sgn * uv_radius;

            for (int t = 1; t <= kSteps; ++t)
            {
                float frac = (float(t) - 0.5 + 0.5 * jitter) / float(kSteps);
                vec2 samp_uv = pos_screen + step_uv * (frac * frac);
                if (any(lessThan(samp_uv, vec2(0.001))) || any(greaterThan(samp_uv, vec2(0.999))))
                {
                    continue;
                }

                vec3 samp_pos = getPositionAo(samp_uv).xyz;
                vec3 diff = samp_pos - pos_world;
                float dist2 = dot(diff, diff);
                if (dist2 < 1e-6)
                {
                    continue;
                }
                float dist = sqrt(dist2);
                float cos_h = dot(diff, view_dir) / dist;
                float falloff = clamp((world_radius - dist) / (world_radius * 0.45), 0.0, 1.0);
                cos_h = mix(max_cos[side], cos_h, falloff);
                max_cos[side] = max(max_cos[side], cos_h);
            }
        }

        float h1 = -acos(clamp(max_cos[0], -1.0, 1.0));
        float h2 =  acos(clamp(max_cos[1], -1.0, 1.0));
        h1 = n + max(h1 - n, -kHalfPi);
        h2 = n + min(h2 - n,  kHalfPi);

        float vis = 0.25 * ((-cos(2.0 * h1 - n) + cos_n + 2.0 * h1 * sin(n))
                          + (-cos(2.0 * h2 - n) + cos_n + 2.0 * h2 * sin(n)));
        ao_sum += proj_norm_len * clamp(vis, 0.0, 1.0);
    }

    float ao = clamp(ao_sum / float(kSlices), 0.0, 1.0);
    return pow(ao, clamp(ssao_factor * 0.65, 0.5, 2.0));
}

