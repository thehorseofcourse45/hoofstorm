/**
 * @file sunRaysCombineF.glsl
 * @brief Scales the half resolution sun rays up, blended over the scene by addition.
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

uniform sampler2D diffuseRect;      // sunRaysF.glsl output
uniform vec2 sun_rays_res;          // its size
uniform int sun_rays_use_depth;     // 0: scene depth cannot be read while it is attached (OpenGL)

vec4 getPosition(vec2 pos_screen);

void main()
{
    float depth = (sun_rays_use_depth == 1) ? min(-getPosition(vary_fragcoord).z, 1000.0) : 0.0;

    // 3x3 blur that ignores neighbours at another distance, so light does not spill over edges
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            vec4 rays = texture(diffuseRect, vary_fragcoord + vec2(float(x), float(y)) / sun_rays_res);
            float weight = exp(-0.5 * float(x * x + y * y));
            if (sun_rays_use_depth == 1)
            {
                weight *= exp(-abs(rays.a - depth) / (0.05 * depth + 0.05)) + 1e-4;
            }
            sum += rays.rgb * weight;
            total += weight;
        }
    }

    frag_color = vec4(sum / total, 0.0);
}
