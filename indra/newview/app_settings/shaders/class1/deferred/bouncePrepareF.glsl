/**
 * @file bouncePrepareF.glsl
 * @brief Bounced light, step 1: lit colour and distance of one pixel in each 2x2 block, half resolution. See doc/vulkan/bounced-light-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

/*[EXTRA_CODE_HERE]*/

out vec4 frag_color; // rgb: linear lit colour, a: distance along the view axis in meters, 0 for sky

uniform sampler2D diffuseMap;       // lit opaque scene
uniform vec2 screen_res;

vec4 getPosition(vec2 pos_screen);
float getDepth(vec2 pos_screen);
vec3 clampHDRRange(vec3 color);

void main()
{
    // Checkerboard of two opposite corners, so that scaling up finds both sides of an edge. bounceSearchF.glsl uses the same rule.
    ivec2 q = ivec2(gl_FragCoord.xy);
    vec2 tc = (vec2(q * 2 + ivec2((q.x ^ q.y) & 1)) + 0.5) / screen_res;

    if (getDepth(tc) >= 0.9999)
    {
        frag_color = vec4(0.0);
        return;
    }

    vec3 col = clampHDRRange(texture(diffuseMap, tc).rgb);
    // single glints would turn into sparkling blotches
    col *= min(1.0, 4.0 / max(max(col.r, max(col.g, col.b)), 1e-4));

    frag_color = vec4(col, -getPosition(tc).z);
}
