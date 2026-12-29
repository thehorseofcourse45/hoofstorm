/**
 * @file avatarResolveF.glsl
 * @brief Turns the cut out avatar, colour multiplied by coverage over black, into colour and coverage for the tone mapper.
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

uniform sampler2D diffuseRect;      // alpha: how much of the background shows through

void main()
{
    vec4 scene = texture(diffuseRect, vary_fragcoord);
    float coverage = 1.0 - clamp(scene.a, 0.0, 1.0);
    // less than half a step of 8 bit alpha is nothing
    frag_color = coverage < 0.5 / 255.0 ? vec4(0.0) : vec4(max(scene.rgb, vec3(0.0)) / coverage, coverage);
}
