/**
 * @file class1/deferred/shadowUtil.glsl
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

uniform sampler2D   normalMap;

#if defined(SUN_SHADOW)
uniform sampler2DShadow shadowMap0;
uniform sampler2DShadow shadowMap1;
uniform sampler2DShadow shadowMap2;
uniform sampler2DShadow shadowMap3;
#endif

#if defined(SPOT_SHADOW)
uniform sampler2DShadow shadowMap4;
uniform sampler2DShadow shadowMap5;
#endif

uniform vec3 sun_dir;
uniform vec3 moon_dir;
uniform vec2 shadow_res;
uniform vec2 proj_shadow_res;
uniform mat4 shadow_matrix[6];
uniform vec4 shadow_clip;
uniform float shadow_bias;
uniform float shadow_offset;
uniform float spot_shadow_bias;
uniform float spot_shadow_offset;
uniform mat4 inv_proj;
uniform vec2 screen_res;
uniform int sun_up_factor;

// Interleaved Gradient Noise (Jimenez 2014) for jittering filter patterns without snapping bands
float shadowIGN(vec2 px)
{
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

// Analytic receiver-plane depth bias in shadow texel space (works for both ortho and perspective shadow matrices)
vec2 shadowRPDB(mat4 m, vec4 lpos, vec3 stc, vec3 N, vec2 res)
{
    vec3 up_v = abs(N.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 t1 = normalize(cross(N, up_v));
    vec3 t2 = cross(N, t1);
    vec4 d1 = m * vec4(t1, 0.0);
    vec4 d2 = m * vec4(t2, 0.0);
    float inv_w = 1.0 / max(abs(lpos.w), 1e-6);
    vec3 s1 = (d1.xyz - stc * d1.w) * inv_w;
    vec3 s2 = (d2.xyz - stc * d2.w) * inv_w;
    vec3 ns = cross(s1, s2);
    if (abs(ns.z) < 1e-6)
    {
        return vec2(0.0);
    }
    return clamp(-ns.xy / ns.z / res, vec2(-0.004), vec2(0.004));
}

// 1D separable Gaussian weights (sigma ~ 0.9 texels) across a 4x4 texel footprint
void shadowGaussW4(vec2 cc, vec2 base, out float wx[4], out float wy[4])
{
    const float inv_2sig2 = 1.0 / (2.0 * 0.9 * 0.9);
    for (int i = 0; i < 4; ++i)
    {
        float dx = (base.x + float(i) + 0.5) - cc.x;
        float dy = (base.y + float(i) + 0.5) - cc.y;
        wx[i] = exp(-dx * dx * inv_2sig2);
        wy[i] = exp(-dy * dy * inv_2sig2);
    }
}

float pcfShadow(sampler2DShadow shadowMap, int cascade, vec3 norm, vec4 stc, float bias_mul, vec2 pos_screen, vec3 light_dir)
{
#if defined(SUN_SHADOW)
    float offset = shadow_bias * bias_mul;
    vec4 lpos = stc;
    stc.xyz /= stc.w;
    if (any(lessThan(stc.xy, vec2(0.0))) || any(greaterThan(stc.xy, vec2(1.0))) || stc.z > 1.0)
    {
        return 1.0;
    }
    float ref = stc.z + offset * 2.0;

#if __VERSION__ >= 400
    vec2 dz = shadowRPDB(shadow_matrix[cascade], lpos, stc.xyz, norm, shadow_res);
    // Keep cascade 0 tolerance at 0 for crisp close-up facial/eyelid contact shadows;
    // add a small tap-distance tolerance on far cascades to suppress acne wedges on sloped terrain.
    float tol = (cascade > 0) ? 0.00025 : 0.0;
    vec2 cc = stc.xy * shadow_res;
    vec2 base = floor(cc + 0.5) - 2.0;
    float wx[4], wy[4];
    shadowGaussW4(cc, base, wx, wy);
    float shadow = 0.0;
    float ws = 0.0;
    for (int by = 0; by < 4; by += 2)
    {
        for (int bx = 0; bx < 4; bx += 2)
        {
            vec2 blk = base + vec2(float(bx), float(by)) + 1.0;
            float rb = ref + dot(blk - cc, dz) - tol * (length(blk - cc) + 0.5);
            vec4 g = textureGather(shadowMap, blk / shadow_res, rb);
            shadow += g.w * (wx[bx] * wy[by])     + g.z * (wx[bx + 1] * wy[by])
                    + g.x * (wx[bx] * wy[by + 1]) + g.y * (wx[bx + 1] * wy[by + 1]);
            ws += (wx[bx] + wx[bx + 1]) * (wy[by] + wy[by + 1]);
        }
    }
    return clamp(shadow / max(ws, 1e-6), 0.0, 1.0);
#else
    float phi = 6.2831853 * shadowIGN(pos_screen * screen_res);
    vec2 cs = vec2(cos(phi), sin(phi)) / shadow_res;
    mat2 rot = mat2(cs.x, cs.y, -cs.y, cs.x);
    vec3 base_tc = vec3(stc.xy, ref);
    float shadow = texture(shadowMap, base_tc) * 2.0;
    shadow += texture(shadowMap, base_tc + vec3(rot * vec2( 1.25,  0.45), 0.0));
    shadow += texture(shadowMap, base_tc + vec3(rot * vec2( 0.45, -1.25), 0.0));
    shadow += texture(shadowMap, base_tc + vec3(rot * vec2(-1.25, -0.45), 0.0));
    shadow += texture(shadowMap, base_tc + vec3(rot * vec2(-0.45,  1.25), 0.0));
    return clamp(shadow / 6.0, 0.0, 1.0);
#endif
#else
    return 1.0;
#endif
}

float pcfSpotShadow(sampler2DShadow shadowMap, vec4 stc, float bias_scale, vec2 pos_screen)
{
#if defined(SPOT_SHADOW)
    stc.xyz /= stc.w;
    stc.z += spot_shadow_bias * bias_scale;
    float phi = 6.2831853 * shadowIGN(pos_screen * screen_res);
    vec2 cs = vec2(cos(phi), sin(phi)) / proj_shadow_res;
    mat2 rot = mat2(cs.x, cs.y, -cs.y, cs.x);

    float shadow = texture(shadowMap, stc.xyz);
    shadow += texture(shadowMap, stc.xyz + vec3(rot * vec2( 1.5,  0.6), 0.0));
    shadow += texture(shadowMap, stc.xyz + vec3(rot * vec2( 0.6, -1.5), 0.0));
    shadow += texture(shadowMap, stc.xyz + vec3(rot * vec2(-0.6,  1.5), 0.0));
    shadow += texture(shadowMap, stc.xyz + vec3(rot * vec2(-1.5, -0.6), 0.0));
    return shadow * 0.2;
#else
    return 1.0;
#endif
}

float sampleDirectionalShadow(vec3 pos, vec3 norm, vec2 pos_screen)
{
#if defined(SUN_SHADOW)
    float shadow = 0.0f;
    vec3 light_dir = normalize((sun_up_factor == 1) ? sun_dir : moon_dir);

    float dp_directional_light = max(0.0, dot(norm.xyz, light_dir));
          dp_directional_light = clamp(dp_directional_light, 0.0, 1.0);

    vec3 shadow_pos = pos.xyz;

    vec3 offset = light_dir.xyz * (1.0 - dp_directional_light);

    shadow_pos += offset * shadow_offset * 2.0;

    vec4 spos = vec4(shadow_pos.xyz, 1.0);

    if (spos.z > -shadow_clip.w)
    {
        vec4 lpos;
        vec4 near_split = shadow_clip*-0.75;
        vec4 far_split = shadow_clip*-1.25;
        vec4 transition_domain = near_split-far_split;
        float weight = 0.0;

        if (spos.z < near_split.z)
        {
            lpos = shadow_matrix[3]*spos;

            float w = 1.0;
            w -= max(spos.z-far_split.z, 0.0)/transition_domain.z;
            //w = clamp(w, 0.0, 1.0);
            float contrib = pcfShadow(shadowMap3, 3, norm, lpos, 1.0, pos_screen, light_dir)*w;
            //if (contrib > 0)
            {
                shadow += contrib;
                weight += w;
            }
            shadow += max((pos.z+shadow_clip.z)/(shadow_clip.z-shadow_clip.w)*2.0-1.0, 0.0);
        }

        if (spos.z < near_split.y && spos.z > far_split.z)
        {
            lpos = shadow_matrix[2]*spos;

            float w = 1.0;
            w -= max(spos.z-far_split.y, 0.0)/transition_domain.y;
            w -= max(near_split.z-spos.z, 0.0)/transition_domain.z;
            //w = clamp(w, 0.0, 1.0);
            float contrib = pcfShadow(shadowMap2, 2, norm, lpos, 1.0, pos_screen, light_dir)*w;
            //if (contrib > 0)
            {
                shadow += contrib;
                weight += w;
            }
        }

        if (spos.z < near_split.x && spos.z > far_split.y)
        {
            lpos = shadow_matrix[1]*spos;

            float w = 1.0;
            w -= max(spos.z-far_split.x, 0.0)/transition_domain.x;
            w -= max(near_split.y-spos.z, 0.0)/transition_domain.y;
            //w = clamp(w, 0.0, 1.0);
            float contrib = pcfShadow(shadowMap1, 1, norm, lpos, 1.0, pos_screen, light_dir)*w;
            //if (contrib > 0)
            {
                shadow += contrib;
                weight += w;
            }
        }

        if (spos.z > far_split.x)
        {
            lpos = shadow_matrix[0]*spos;

            float w = 1.0;
            w -= max(near_split.x-spos.z, 0.0)/transition_domain.x;
            //w = clamp(w, 0.0, 1.0);
            float contrib = pcfShadow(shadowMap0, 0, norm, lpos, 1.0, pos_screen, light_dir)*w;
            //if (contrib > 0)
            {
                shadow += contrib;
                weight += w;
            }
        }

        shadow /= max(weight, 1e-6);
    }
    else
    {
        return 1.0f; // lit beyond the far split...
    }
    //shadow = min(dp_directional_light,shadow);
    return shadow;
#else
    return 1.0;
#endif
}

// Lightweight 1-tap-per-cascade directional shadow lookup for alpha-blend overdraw layers
float sampleDirectionalShadowFast(vec3 pos, vec3 norm, vec2 pos_screen)
{
#if defined(SUN_SHADOW)
    vec3 light_dir = normalize((sun_up_factor == 1) ? sun_dir : moon_dir);
    float dp = clamp(dot(norm, light_dir), 0.0, 1.0);
    vec4 spos = vec4(pos + light_dir * (1.0 - dp) * shadow_offset * 2.0, 1.0);
    if (spos.z <= -shadow_clip.w)
    {
        return 1.0;
    }
    vec4 far_split = shadow_clip * -1.25;
    vec4 lpos;
    if (spos.z > far_split.x)
    {
        lpos = shadow_matrix[0] * spos;
        lpos.xyz /= lpos.w;
        return texture(shadowMap0, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
    }
    if (spos.z > far_split.y)
    {
        lpos = shadow_matrix[1] * spos;
        lpos.xyz /= lpos.w;
        return texture(shadowMap1, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
    }
    if (spos.z > far_split.z)
    {
        lpos = shadow_matrix[2] * spos;
        lpos.xyz /= lpos.w;
        return texture(shadowMap2, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
    }
    lpos = shadow_matrix[3] * spos;
    lpos.xyz /= lpos.w;
    return texture(shadowMap3, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
#else
    return 1.0;
#endif
}

float sampleSpotShadow(vec3 pos, vec3 norm, int index, vec2 pos_screen)
{
#if defined(SPOT_SHADOW)
    float shadow = 0.0f;
    pos += norm * spot_shadow_offset;

    vec4 spos = vec4(pos,1.0);
    if (spos.z > -shadow_clip.w)
    {
        vec4 lpos;

        vec4 near_split = shadow_clip*-0.75;
        vec4 far_split = shadow_clip*-1.25;
        vec4 transition_domain = near_split-far_split;
        float weight = 0.0;

        {
            float w = 1.0;
            w -= max(spos.z-far_split.z, 0.0)/transition_domain.z;

            if (index == 0)
            {
                lpos = shadow_matrix[4]*spos;
                shadow += pcfSpotShadow(shadowMap4, lpos, 0.8, spos.xy)*w;
            }
            else
            {
                lpos = shadow_matrix[5]*spos;
                shadow += pcfSpotShadow(shadowMap5, lpos, 0.8, spos.xy)*w;
            }
            weight += w;
            shadow += max((pos.z+shadow_clip.z)/(shadow_clip.z-shadow_clip.w)*2.0-1.0, 0.0);
        }

        shadow /= max(weight, 1e-6);
    }
    else
    {
        shadow = 1.0f;
    }
    return shadow;
#else
    return 1.0;
#endif
}

// Lightweight 1-tap-per-cascade directional shadow lookup for alpha-blend overdraw layers
float sampleDirectionalShadowFast(vec3 pos, vec3 norm, vec2 pos_screen)
{
#if defined(SUN_SHADOW)
    vec3 light_dir = normalize((sun_up_factor == 1) ? sun_dir : moon_dir);
    float dp = clamp(dot(norm, light_dir), 0.0, 1.0);
    vec4 spos = vec4(pos + light_dir * (1.0 - dp) * shadow_offset * 2.0, 1.0);
    if (spos.z <= -shadow_clip.w)
    {
        return 1.0;
    }
    vec4 far_split = shadow_clip * -1.25;
    vec4 lpos;
    if (spos.z > far_split.x)
    {
        lpos = shadow_matrix[0] * spos;
        lpos.xyz /= lpos.w;
        return texture(shadowMap0, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
    }
    if (spos.z > far_split.y)
    {
        lpos = shadow_matrix[1] * spos;
        lpos.xyz /= lpos.w;
        return texture(shadowMap1, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
    }
    if (spos.z > far_split.z)
    {
        lpos = shadow_matrix[2] * spos;
        lpos.xyz /= lpos.w;
        return texture(shadowMap2, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
    }
    lpos = shadow_matrix[3] * spos;
    lpos.xyz /= lpos.w;
    return texture(shadowMap3, vec3(lpos.xy, lpos.z + shadow_bias * 2.0));
#else
    return 1.0;
#endif
}

