/**
 * @file class2/deferred/sunLightSSAOF.glsl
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

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color;

//class 2 -- shadows and SSAO

// Inputs
in vec2 vary_fragcoord;

uniform sampler2D depthMap;
uniform sampler2D bumpMap;
uniform vec2 ao_half_res;
uniform float ao_upsample_active;

vec4 getPosition(vec2 pos_screen);
vec4 getNorm(vec2 pos_screen);

float sampleDirectionalShadow(vec3 shadow_pos, vec3 norm, vec2 pos_screen);
float sampleSpotShadow(vec3 shadow_pos, vec3 norm, int index, vec2 pos_screen);
#ifdef CONTACT_SHADOWS
float contactShadow(vec3 pos, vec3 norm);
#endif
float calcAmbientOcclusion(vec4 pos, vec3 norm, vec2 pos_screen);

float upsampleGTAO(vec2 uv)
{
    float center_d = texture(depthMap, uv).r;
    if (center_d >= 0.9999)
    {
        return 1.0;
    }

    vec2 half_sz = max(ao_half_res, vec2(1.0));
    vec2 fcoord = uv * half_sz - 0.5;
    vec2 base = floor(fcoord);
    vec2 f = clamp(fcoord - base, vec2(0.0), vec2(1.0));
    vec2 texel = 1.0 / half_sz;

    float w00 = (1.0 - f.x) * (1.0 - f.y);
    float w10 = f.x * (1.0 - f.y);
    float w01 = (1.0 - f.x) * f.y;
    float w11 = f.x * f.y;

    vec4 s00 = texture(bumpMap, clamp((base + vec2(0.5, 0.5)) * texel, vec2(0.001), vec2(0.999)));
    vec4 s10 = texture(bumpMap, clamp((base + vec2(1.5, 0.5)) * texel, vec2(0.001), vec2(0.999)));
    vec4 s01 = texture(bumpMap, clamp((base + vec2(0.5, 1.5)) * texel, vec2(0.001), vec2(0.999)));
    vec4 s11 = texture(bumpMap, clamp((base + vec2(1.5, 1.5)) * texel, vec2(0.001), vec2(0.999)));

    w00 /= (1.0 + abs(center_d - s00.b) * 1000.0);
    w10 /= (1.0 + abs(center_d - s10.b) * 1000.0);
    w01 /= (1.0 + abs(center_d - s01.b) * 1000.0);
    w11 /= (1.0 + abs(center_d - s11.b) * 1000.0);

    float wsum = w00 + w10 + w01 + w11;
    if (wsum < 1e-6)
    {
        return s00.r;
    }
    return (s00.r * w00 + s10.r * w10 + s01.r * w01 + s11.r * w11) / wsum;
}

void main()
{
    vec2 pos_screen = vary_fragcoord.xy;
    vec4 pos  = getPosition(pos_screen);
    vec4 norm = getNorm(pos_screen);

    vec4 col;
    col.r = sampleDirectionalShadow(pos.xyz, norm.xyz, pos_screen);
#ifdef CONTACT_SHADOWS
    if (col.r > 0.0)
    {
        col.r *= contactShadow(pos.xyz, norm.xyz);
    }
#endif
    col.g = (ao_upsample_active > 0.5) ? upsampleGTAO(pos_screen) : calcAmbientOcclusion(pos, norm.xyz, pos_screen);
    col.b = sampleSpotShadow(pos.xyz, norm.xyz, 0, pos_screen);
    col.a = sampleSpotShadow(pos.xyz, norm.xyz, 1, pos_screen);

    frag_color = clamp(col, vec4(0), vec4(1));
}
