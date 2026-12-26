/**
 * @file bounceCombineF.glsl
 * @brief Bounced light, last step: scales the light up along depth edges and colours it with the receiving surface. See doc/vulkan/bounced-light-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color;

in vec2 vary_fragcoord;

uniform sampler2D diffuseMap;       // bounceSearchF.glsl output
uniform sampler2D diffuseRect;
uniform sampler2D specularRect;
uniform vec2 bounce_res;            // size of diffuseMap
uniform float bounce_strength;

vec4 getPosition(vec2 pos_screen);
vec4 getNormRaw(vec2 screenpos);
vec3 srgb_to_linear(vec3 cs);

void main()
{
    frag_color = vec4(0.0);

    vec4 base = texture(diffuseRect, vary_fragcoord);
    float flag = getNormRaw(vary_fragcoord).w;
    vec3 albedo;
    if (GET_GBUFFER_FLAG(flag, GBUFFER_FLAG_HAS_PBR))
    {
        // diffuse part, see calcDiffuseSpecular() in deferredUtil.glsl
        albedo = base.rgb * (0.96 * (1.0 - texture(specularRect, vary_fragcoord).b));
    }
    else if (GET_GBUFFER_FLAG(flag, GBUFFER_FLAG_HAS_ATMOS))
    {
        albedo = srgb_to_linear(base.rgb) * (1.0 - base.a);     // a: fullbright share
    }
    else
    {
        return;     // sky
    }

    float dist = -getPosition(vary_fragcoord).z;
    vec2 center = vary_fragcoord * bounce_res;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            ivec2 q = clamp(ivec2(center) + ivec2(x, y), ivec2(0), ivec2(bounce_res) - 1);
            vec4 light = texelFetch(diffuseMap, q, 0);
            vec2 offset = vec2(q) + 0.5 - center;
            float weight = exp(-0.5 * dot(offset, offset) - abs(light.a - dist) / (0.02 * dist + 0.02));
            sum += light.rgb * weight;
            total += weight;
        }
    }

    frag_color.rgb = sum / max(total, 1e-4) * albedo * bounce_strength;
}
