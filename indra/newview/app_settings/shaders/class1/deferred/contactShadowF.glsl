/**
 * @file contactShadowF.glsl
 * @brief Small sun and moon shadows found in the depth image. See doc/vulkan/contact-shadows-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

uniform mat4 projection_matrix;
uniform vec3 sun_dir;
uniform vec3 moon_dir;
uniform int sun_up_factor;
uniform float contact_shadow_strength;  // 0: off
uniform float contact_shadow_far;       // end of the last drawn shadow cascade, meters

vec4 getPosition(vec2 pos_screen);
float shadowIGN(vec2 px);

// 1: lit, lower: something close by blocks the light. pos and norm in view space.
float contactShadow(vec3 pos, vec3 norm)
{
    const int STEPS = 12;
    vec3 light_dir = normalize((sun_up_factor == 1) ? sun_dir : moon_dir);
    float dist = -pos.z;
    if (contact_shadow_strength <= 0.0 || dist > 1000.0 || dot(norm, light_dir) <= 0.0)
    {
        return 1.0;
    }

    // Past the last cascade there is no shadow map, so walk further there.
    float len = max(0.2, 0.01 * dist);
    len = mix(len, 0.03 * dist, clamp((dist - contact_shadow_far) / (0.25 * contact_shadow_far + 0.01), 0.0, 1.0));
    float thickness = 0.03 + 0.01 * dist;

    vec3 start = pos + norm * (0.005 + 0.002 * dist);   // off the surface, or it shadows itself
    vec3 step_vec = light_dir * (len / float(STEPS));
    float offset = shadowIGN(gl_FragCoord.xy);

    for (int i = 0; i < STEPS; ++i)
    {
        float t = float(i) + offset;
        vec3 p = start + step_vec * t;
        vec4 clip = projection_matrix * vec4(p, 1.0);
        if (clip.w <= 0.0)
        {
            break;
        }
        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        vec2 edge = min(uv, 1.0 - uv);
        if (min(edge.x, edge.y) <= 0.0)
        {
            break;
        }

        float in_front = getPosition(uv).z - p.z;       // how far the visible surface is in front of this point
        if (in_front > 0.001 * dist && in_front < thickness)
        {
            float fade = (1.0 - t / float(STEPS)) * smoothstep(0.0, 0.05, min(edge.x, edge.y));
            return 1.0 - contact_shadow_strength * fade;
        }
    }
    return 1.0;
}
