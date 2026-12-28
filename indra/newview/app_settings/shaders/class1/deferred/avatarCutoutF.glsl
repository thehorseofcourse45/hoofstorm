/**
 * @file avatarCutoutF.glsl
 * @brief Keeps only the pixels where the own avatar is the front surface, for snapshots on a transparent background.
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

uniform sampler2D diffuseRect;      // depth of the avatar drawn alone
uniform int avatar_cutout_debug;    // 1: show the mask itself

float getDepth(vec2 pos_screen);
vec4 getPositionWithDepth(vec2 pos_screen, float depth);

void main()
{
    float avatar_depth = texture(diffuseRect, vary_fragcoord).r;
    bool covered = avatar_depth < 1.0;
    bool front = false;
    if (covered)
    {
        float avatar = -getPositionWithDepth(vary_fragcoord, avatar_depth).z;
        float scene = -getPositionWithDepth(vary_fragcoord, getDepth(vary_fragcoord)).z;
        front = avatar <= scene + 0.001 + 0.001 * scene;
    }

    if (avatar_cutout_debug == 1)
    {
        // white: avatar in front, red: something nearer hides it
        frag_color = vec4(covered ? (front ? vec3(1.0) : vec3(1.0, 0.0, 0.0)) : vec3(0.0), 0.0);
    }
    else
    {
        // multiplied with the scene
        frag_color = vec4(vec3(front ? 1.0 : 0.0), 0.0);
    }
}
