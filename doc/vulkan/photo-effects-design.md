# Design: sun rays and better background blur

Status: approved 2026-12-23. Built and installed 2026-12-23, not run in-world. The five changed or new shader parts compile with `glslangValidator`.

Idea source: [Black Dragon](https://github.com/NiranV/Black-Dragon-Viewer) 5.6.4 (`2f5ed96`), read but not run. LGPL 2.1, like Hoofstorm, so code may be reused with its notices and a credit.

Goal: two effects for photos. Both are off by default and cost nothing when off. All costs below are guesses until measured.

## Part A: sun rays

Visible shafts of light where trees, windows and walls break up sunlight.

### How it works

For each pixel, take steps from the camera towards the surface. At each step, ask the existing shadow maps whether sunlight reaches that point. Lit steps add a little sunlight, tinted by the region's sun colour and haze, and brighter when looking towards the sun.

| | Black Dragon | Ours |
| --- | --- | --- |
| Where | After tone mapping, on the finished image | Before tone mapping, on the real light values, so exposure and bloom respond |
| Resolution | Full | Half, then scaled up along depth edges |
| Noise | Random per pixel, visible grain | The gradient noise already in `shadowUtil.glsl`, plus a small blur |
| Shadow lookup | `nonpcfShadowAtPos` | `sampleDirectionalShadowFast`, already in our code |

This is our own shader. Nothing is copied except the idea of walking through the shadow maps.

### The limit: shadow distance

Rays only exist where shadows are drawn. `RenderShadowSplits` is 1 by default since the FPS work, so only the two nearest of four shadow layers are drawn. Beyond them everything counts as lit, and rays would turn into flat fog.

So the walk stops at the end of the last layer that is really drawn:

- Splits 1: rays near the camera only. Good for a portrait or a room, weak for a landscape.
- Splits 3: rays over the full shadow distance. This gives up about 7 FPS, as measured on 2026-12-22.

The setting is not changed behind the user's back. The tooltip says that more shadow layers give longer rays.

### Where it goes

- New `sunRaysF.glsl` (walk) and `sunRaysCombineF.glsl` (scale up and add), both in `class1/deferred`, so they work at every shader level that has shadows.
- One new half-size target, allocated only while the effect is on. About 4 MB at 1920x1017.
- `LLPipeline::renderSunRays()`, called at the end of `renderDeferredLighting()`, before the FSR 2 upscale and exposure. Not in `renderFinalize()`: the camera matrices the depth lookup needs are gone by then. Hair, glass and water are drawn by then, so the rays lie on top of them.
- Skipped for reflection probes, mirrors and avatar impostors, under water, when shadows are off, and when the snapshot option "no post-processing" is on.
- At night it uses the moon, much weaker.

### Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `FSSunRays` | off | On or off |
| `FSSunRaysStrength` | 1.0 | Brightness, 0 to 4 |
| `FSSunRaysSteps` | 32 | Steps per pixel, 8 to 128. Higher is smoother and slower |

Expected cost when on: about 0.5-1.5 ms of GPU time at 1080p. In the last recording the GPU took about 6.5-7.5 ms per frame at the test spot.

## Part B: better background blur

Our depth of field has the same basic method as Black Dragon's. Three additions to `postDeferredF.glsl`:

1. **No bleeding from the foreground.** Today a blurred background pixel also picks up colour from blurred things in front of the focus point, which leaves a halo around them. A subject that is in focus never bled, so its edges look as before. Background pixels will only use other background pixels. This is a fix and is always on.
2. **Foreground blur can be turned off.** `FSDoFForeground`, default on, as today. Done in `cofF.glsl`, or the foreground would still get the lower blur resolution.
3. **Colour fringing.** `FSDoFFringe`, 0 to 1, default 0. Red and blue shift apart slightly in blurred areas, as in a real lens. It takes two extra texture reads per sample, only when above 0.

Not taken: Black Dragon's high-quality mode multiplies the blur radius by 4, and the cost grows with the square of the radius. `CameraMaxCoF` already gives a larger blur.

## Controls

Both go into Phototools (`floater_phototools.xml`): sun rays beside the shadow settings, the blur options beside the existing Depth of Field ones. The tabs were full, so the window is 88 pixels taller. English text only at first; other languages show the English text.

## Risks

| Risk | Handling |
| --- | --- |
| Grain or banding in the rays | More steps, wider blur. FSR 2 also smooths it over several frames |
| Rays look like fog in the open | Only the broken-up part of the light is added at full strength; fully lit paths are dimmed. Tuned in-world |
| Too bright with some region light settings | Strength slider; brightness limited |
| Light leaking through at the shadow layer borders | Same lookup as our transparent surfaces use today; check at the borders |
| Rays drawn over glass and hair at the wrong depth | Known limit: these surfaces do not write depth |
| Shader fails on OpenGL | The effect stays off with a log line, the rest works |

## Steps

1. Part B: shader, two settings, Phototools controls.
2. Part A: shaders, target, settings, controls.
3. One viewer build, together with the two slowdown fixes that are already written. **Only when the user says so.**

One commit per part, after the build passes.

## Tests

- Shader compile test for the new and changed shaders on the Vulkan path, with each on/off combination.
- All Vulkan suites, `llvulkan_frame_pacing_test` expected to keep failing.
- GPU cost with `FS_VK_PASS_TIMING=1`, each effect on and off at the same spot.

In-world, by the user:

- Both off: the picture and FPS are the same as before, except for less halo around blurred foreground things when depth of field is on.
- Rays through trees and a window, at splits 1 and 3, at sunrise and at noon.
- Rays with FSR 2 on and off, in a high-resolution snapshot, under water, at night.
- Blur: a blurred object in the foreground has no halo on the background; foreground blur on and off; fringe at 0, 0.5 and 1.

## Later, if wanted

Separate resolution and distance per shadow layer, a "Black Dragon style" preset, motion blur.
