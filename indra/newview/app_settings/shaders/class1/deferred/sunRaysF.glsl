/**
 * @file sunRaysF.glsl
 * @brief Sun and moon light scattered towards the camera, half resolution. See doc/vulkan/photo-effects-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color; // rgb: linear light to add, a: distance along the view axis in meters

in vec2 vary_fragcoord;

uniform vec3 sun_dir;
uniform vec3 moon_dir;
uniform int sun_up_factor;
uniform vec3 sunlight_color;
uniform vec3 moonlight_color;

uniform float sun_rays_far;         // end of the last drawn shadow cascade, meters
uniform float sun_rays_strength;
uniform float sun_rays_noise;       // offset of the noise pattern
uniform int sun_rays_steps;

vec4 getPosition(vec2 pos_screen);
vec3 srgb_to_linear(vec3 cs);
float shadowIGN(vec2 px);
float sampleDirectionalShadowFast(vec3 pos, vec3 norm, vec2 pos_screen);

void main()
{
    vec3 pos = getPosition(vary_fragcoord).xyz;
    float view_depth = min(-pos.z, 1000.0);

    vec3 dir = normalize(pos);
    vec3 light_dir = normalize((sun_up_factor == 1) ? sun_dir : moon_dir);

    // Nothing is known about shadows past the last drawn cascade, so the walk ends there.
    float ray_length = min(length(pos), sun_rays_far / max(-dir.z, 0.05));
    float step_length = ray_length / float(sun_rays_steps);
    float offset = shadowIGN(gl_FragCoord.xy + vec2(sun_rays_noise));

    float lit = 0.0;
    for (int i = 0; i < sun_rays_steps; ++i)
    {
        lit += sampleDirectionalShadowFast(dir * ((float(i) + offset) * step_length), light_dir, vary_fragcoord);
    }
    lit /= float(sun_rays_steps);

    // Fully lit paths are held back, or open scenes turn into fog.
    lit *= 1.0 - 0.5 * lit;

    // Henyey-Greenstein, g = 0.6: brighter towards the light
    float phase = 0.25 * 0.64 / pow(1.36 - 1.2 * dot(dir, light_dir), 1.5);
    float amount = 1.0 - exp(-0.02 * ray_length);

    vec3 light = (sun_up_factor == 1) ? srgb_to_linear(max(sunlight_color, vec3(0.0)))
                                      : srgb_to_linear(max(moonlight_color, vec3(0.0))) * 0.15;

    frag_color = vec4(min(light * (lit * phase * amount * sun_rays_strength), vec3(4.0)), view_depth);
}
