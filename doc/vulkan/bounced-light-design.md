# Design: bounced light

Status: approved 2026-12-26. All three steps are written and the shaders pass a GPU test (`llvulkan_bounce_light_test`). Run in-world 2026-12-26: the user keeps the look as it is (strength 1.0, off by default). About 0.5 ms of GPU time in a quiet place; no firm number for a busy place.

Goal: sunlit and lamp-lit surfaces tint what is near them. A red wall gives the floor beside it a red glow, a lit floor brightens the chin above it. Graphics card time only: no extra scene drawing, and about five full-screen draws of main-thread work.

Our own code. The method (searching the depth image for the horizon, as in GTAO) is common; nothing is copied.

## Why it fits this PC

The Ryzen 7 2700 is the limit, not the RX 6700 XT. In the two latest sessions the median was 28 FPS (about 36 ms per frame) with about 20 ms of graphics time (893 blocks of 300 frames). In quiet scenes the gap is smaller, so that is where frame rate can drop.

## What was considered

| Way | Result |
| --- | --- |
| Separate pass after the lamps, using this frame's lit picture | **Chosen.** Knows sun, sky, lamps and glowing materials, needs no old colours, cannot feed on itself |
| Add colour to the existing ambient occlusion pass | No. It runs before any light is computed and reaches only about 0.35 m. We reuse its method, not the pass |
| Use last frame's finished picture (`mSceneMap`) | No. It contains haze, glass and the bounce itself, which can build up. It also exists only while screen space reflections are on |
| Ray tracing or light probes in a grid | No. Too expensive here, or a very large project |

## How it works

At the end of the first block of `LLPipeline::renderDeferredLighting()`: after the projectors and full-screen lights, before "render non-deferred geometry". At that point `mRT->screen` holds the lit opaque scene of this frame, without the later haze pass, transparent objects or glow. The pass stays inside `Fsr2UnjitteredScope`.

1. **Prepare, half size.** Pick one pixel of each 2 x 2 block and store its colour and its distance from the camera together. Sky counts as "nothing here". Very bright pixels are limited, or single glints would sparkle.
2. **Search, half size.** From each pixel, walk outwards in 2 directions, both ways, 8 steps each. A sample that rises above what was seen so far covers a new part of the view. Its colour is added, weighted by how much it covers and by the angle to the surface. Surfaces hidden behind others add nothing.
3. **Smooth over time.** Blend with earlier frames, moved along with the camera.
4. **Smooth over space.** One small blur that respects distance and surface direction.
5. **Add, full size.** Scale up along depth edges, multiply by the colour of the receiving surface, and add to the picture.

Starting values, to be tuned in-world as constants in the shader:

| | Value | Reason |
| --- | --- | --- |
| Reach | 4 m | Room and avatar scale |
| Largest reach on screen | 25% of the width | Limits the cost and cache misses close up |
| Fade out | 48 to 64 m from the camera | Too small to see beyond, and haze is not applied to it properly |
| Fade at the screen edge | last 5% | Hides light popping in as things enter the picture |

### Differences from the ambient occlusion smoothing

`gtaoTemporalF.glsl` cannot be copied as it is:

- Its noise pattern (`aoIGN`) never changes, so a still camera averages the same values. Ours shifts the pattern every frame.
- It compares raw depth, which is too coarse far away in a 16-bit float. Ours stores the distance and compares relative to it.
- It stores one value and a frame count. Ours stores colour and distance, which fills the texture, so it uses a fixed blend of 1/10 and takes the average of the nearby new values where the old one does not match. Old light is limited to the range of the new light around it, which keeps trails short.
- The history is dropped after a size change, a teleport, a camera cut and any frame in which the pass was skipped.

### Adding it to each kind of surface

| Surface | Treatment |
| --- | --- |
| Classic materials | Colour converted to linear, times one minus the fullbright share |
| PBR | Diffuse colour after the metal value, so bare metal gets nothing |
| Sky and HDRI pixels | Skipped |
| Classic sky mode (`classic_mode`) | Same addition, no special curve. To be compared in-world |

The blend writes colour only. The alpha channel holds glow and must stay as it is.

## Light that is counted twice

The sky light and reflection probes already give every surface some indirect light, so adding more makes scenes a little too bright. The ambient occlusion removes part of that light in corners, which is also where the bounce is strongest. That balances some of it, not all. The strength setting is the remedy; nothing else is dimmed automatically.

## Snapshots

`rawSnapshot` can use another size and may draw the picture in tiles, so earlier frames do not match. During a snapshot the pass uses no history and searches 8 directions instead of 2. That takes longer, which does not matter for one picture. With "no post-processing" (`gSnapshotNoPost`) the effect is skipped, like sun rays.

## Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `FSBouncedLight` | off | On or off |
| `FSBouncedLightStrength` | 1.0 | 0 to 3 |

Both go into Phototools, on the VFX tab, because the shadow tab next to contact shadows is full. A debug setting, `FSBouncedLightDebug`, shows only the added light. It is needed for tuning and does not get a control.

## Code

- New shaders in `class1/deferred`: `bouncePrepareF.glsl`, `bounceSearchF.glsl`, `bounceTemporalF.glsl`, `bounceBlurF.glsl`, `bounceCombineF.glsl`. They load like the sun rays shaders: a failure logs a warning and only switches this effect off.
- New `LLPipeline::renderBouncedLight()`, built like `renderSunRays()`. Skipped for reflection probes, mirrors, avatar impostors and under water.
- `mRT->screen` must be flushed before it is read. Vulkan replaces a texture that is also being drawn to.
- Vulkan only at first. OpenGL cannot read the depth image while it is attached and would need a copy. The control says so.
- Four half-size targets, about 16 MB of graphics memory at 1920 x 1017, allocated only while the effect is on.

## Limits

- Only what is on screen gives light. Turning away from a bright wall fades its glow.
- Glass, alpha-blended hair and other transparent parts neither give nor receive it.
- Objects drawn later do not give light: old-style fullbright signs and particles. Glowing PBR materials do.
- Moving avatars can leave a faint trail, because old frames are only moved with the camera.

## Cost

First guess: 2-4 ms of graphics time at 1080p. Step 1 alone, at 1920 x 1016 in the simple test scene on the RX 6700 XT: about 0.6 ms (prepare 0.05, search 0.45, combine 0.09). A real scene has more depth edges and will cost more. The two smoothing passes were not timed.

Measured from the `GPU avg` value in the `VulkanPacing` log, at one spot in one session, effect off and on, at least three blocks of 300 frames each, in two places:

| Place | Accept if |
| --- | --- |
| Busy, processor-limited | at most 1 FPS lost |
| Quiet, 60 FPS or more | at most 3 ms more graphics time |

If it costs more: first 6 steps, then a smaller reach on screen, then quarter size. If it still does not fit, it stays off by default as a photo effect.

## Tests

- All five shaders compile through the viewer's own translator, like `llvulkan_fsr_shader_test`.
- New GPU test on a made-up scene, a red wall next to a white floor: the floor turns red near the wall, stays neutral far away, the sky stays black, no invalid values, no validation messages, and a still picture settles.
- All Vulkan suites; `llvulkan_frame_pacing_test` is expected to keep failing.

In-world, by the user:

- Off: picture and frame rate as before.
- A room with coloured walls, an avatar on a sunlit floor, a club with coloured lamps.
- Turning the camera slowly and quickly: no crawling dots, no light trailing behind.
- An avatar walking past a bright wall.
- A snapshot at window size and one at a larger size.

## Steps

Each step is one commit after a full build.

1. Prepare, search and add, with the debug view. Noisy, but enough to judge the look. **Stop here if it is not worth it.**
2. Smoothing over time and space, snapshots.
3. Phototools controls, measurements, tuning, notes.

A build runs only when the user says so.
