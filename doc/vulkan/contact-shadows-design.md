# Design: contact shadows

Status: approved 2026-12-23. Built and installed 2026-12-23, not run in-world. Both sun shaders compile with `glslangValidator`, with the define on and off.

Goal: small, precise shadows where things touch or nearly touch, so objects stop looking as if they float. Graphics card time only: no extra draw calls and no main-thread work.

Our own code. The method (walking the depth image towards the light) is common; nothing is copied.

## Why it fits Hoofstorm

- Sun shadow maps are too coarse for a few centimetres, and their bias removes the shadow right at the contact point.
- With `RenderShadowSplits` 1 there are no sun shadows past the second shadow layer. Contact shadows work at any distance, so distant objects get at least some grounding back.
- At the test spot the GPU finishes in about 6.5-7.5 ms of a 9-11 ms frame, so a small GPU cost there should hardly change the frame rate. In busy regions there is less room.

## How it works

The "sun program" pass already computes the sun shadow of each pixel into the red channel of the light map. Contact shadows are multiplied into that value, in the same pass:

1. Skip pixels that are sky, face away from the light, or are already in full shadow.
2. From the surface, walk a short way towards the sun or moon in 12 steps, and compare each point with the depth image.
3. If something is just in front of a point, and not too far in front, the pixel is in contact shadow. Hits near the end of the walk count less, so the shadow fades out.
4. Start each pixel at a slightly different offset (`shadowIGN`, already in our code), which turns banding into fine noise.

When ambient occlusion is on, as it is for the user, the existing shadow blur runs right after this pass and smooths the noise at no extra cost.

| | Value | Reason |
| --- | --- | --- |
| Length near the camera | 20 cm | Contact only; longer walks show errors |
| Length further away | 1% of the distance | Stays a few pixels long |
| Past the last drawn shadow layer | up to 3% of the distance | Stands in for the missing shadow map |
| Assumed thickness | 3 cm plus 1% of the distance | The depth image does not say how thick things are |

These are starting values, to be tuned in-world.

## Code

- New `class1/deferred/contactShadowF.glsl` with one function, added to `gDeferredSunProgram` only. Reflection probes use another program and stay as they are.
- `sunLightF.glsl` is shared with the probe program, so the call sits behind a `CONTACT_SHADOWS` define that only `gDeferredSunProgram` sets. `sunLightSSAOF.glsl` gets the same call.
- Turning the setting on or off reloads the shaders, a short freeze. When off, the shader is the same as before.
- `renderDeferredLighting()`: uniforms for strength, shadow range and sun or moon on the sun program. No new render target, no VRAM.
- Uses `projection_matrix`, which `syncMatrices` must supply for this pass. The pass already runs without FSR 2 jitter.

## Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `FSContactShadows` | off | On or off |
| `FSContactShadowStrength` | 0.8 | 0 to 1, how dark |

Both in Phototools, Light tab, under the sun rays. The window grows by 56 pixels more, to 684. If the measured cost is under 0.5 ms and the user likes the look, the default can become on.

Expected cost: 0.2-0.8 ms of GPU time at 1080p. A guess until measured.

## Limits

- **Blended transparency does not take part.** Hair, lace and glass drawn with alpha blending are not in the depth image: they neither cast nor receive contact shadows. Cut-out (alpha mask) hair does. How much hair in use is one or the other was not checked.
- Only what is on screen can cast. A shadow can fade when its caster leaves the picture.
- Sun and moon only, no local lights or projectors. Nothing changes indoors where the sun does not reach.
- Needs sun shadows to be on.

## Risks

| Risk | Handling |
| --- | --- |
| Dark halo behind thin things in front of a far background | Thickness limit |
| Surfaces shadow themselves, speckles on slopes | Start offset along the surface normal, growing with distance |
| Too dark together with ambient occlusion | Separate strength; only sunlight is darkened, ambient light is not |
| Noise when ambient occlusion is off, because the blur does not run | Accepted; FSR 2 smooths it |
| Shimmer while the camera moves | Fade at the end of the walk and at the screen edges |

## Tests

- Compile check of both sun shaders with the define on and off.
- After the build: all Vulkan suites, `llvulkan_frame_pacing_test` expected to keep failing.
- GPU time on and off at the same spot, from the `VulkanPacing` log.

In-world, by the user:

- Off: picture and frame rate as before.
- Feet on the ground, objects on a table, fingers, clothing edges, at noon and at sunrise.
- Distant buildings and trees past the shadow range.
- Slowly turning the camera: no crawling dots, no dark outline around avatars.
- Reflections look the same as before.

## Steps

1. Write shader, settings and controls.
2. One viewer build together with the slowdown fixes, sun rays and background blur. **Only when the user says so.**
