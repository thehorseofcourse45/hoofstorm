# Hoofstorm

A fork of the [Firestorm](https://github.com/FirestormViewer/phoenix-firestorm) Second Life viewer with a native Vulkan renderer. OpenGL stays as the fallback.

This is an unofficial personal fork. It is not supported by the Firestorm project.

## What is different from Firestorm

- **Render backend layer.** Calls that used to go straight to OpenGL now go through backend interfaces in `indra/llrender/`: render state, shaders, textures, vertex buffers and framebuffers. Each has a GL implementation and a Vulkan implementation.
- **Native Vulkan renderer** in `indra/llrender/vulkan/`. It is the default when the viewer is built with it. Set `FS_RENDER_BACKEND=opengl` to use OpenGL instead. If Vulkan window init fails, or no Vulkan driver is installed (`vulkan-1.dll` is delay-loaded), the viewer falls back to OpenGL. If a Vulkan session aborts, a failure marker is written and the next start falls back to OpenGL unless `FS_RENDER_BACKEND=vulkan` is set to retry.
- **Threaded renderer & two frames in flight.** Vulkan backend calls run on a render thread (`FS_VK_RENDER_THREAD=0` disables) with 2 frames in flight by default (`FS_VK_FRAMES_IN_FLIGHT=1` overrides). See `doc/vulkan/render-thread-design.md`.
- **FSR 1.0 & FSR 2/3.1 upscaling.** Preferences > Graphics > Upscaling supports FidelityFX Super Resolution 1.0 and Vulkan FSR 2/3.1 temporal upscaling (with camera and avatar motion vectors), falling back cleanly to FSR 1.0 or bilinear if unavailable.
- **Shadow & lighting upgrades:**
  - **Sun & spot shadows:** Analytic receiver-plane depth bias (`shadowRPDB`), hardware `textureGather` 4×4 Gaussian PCF, and Interleaved Gradient Noise (`shadowIGN`) in `shadowUtil.glsl`.
  - **Half-res checkerboard GTAO + temporal accumulation:** Distance-invariant horizon-based GTAO with 8-frame temporal reprojection and depth-aware bilateral upsample (`FSHalfResGTAO`, default on).
  - **Translucent colored shadows:** Half-resolution stained-glass/alpha transmittance layer for sun cascades 0 and 1 (`FSTranslucentShadows`, default on).
  - **Specular anti-aliasing & post dithering:** Screen-space geometric normal-variance specular AA on PBR and legacy materials, plus triangular-PDF IGN dithering on final sRGB output.
- **Crowd & high-settings performance:**
  - **Background rigged shadow-caster LOD:** `LLShadowRigLod` uses `meshoptimizer` on a worker thread to decimate rigged shadow meshes for far cascades without extra skinning.
  - **Shadow & probe culling:** `FSShadowCasterMinSize`, `FSShadowFarCascadeInterval`, impostor/far-cascade alpha-blend shadow skipping, `FSProbeCasterMinSize` for reflection probe captures, and Z-bucket end-index culling in `reflectionProbeF.glsl`.
  - **Alpha-blend overdraw optimization:** Fast 1-tap directional shadow lookup and early-outs for zero-intensity lights and near-invisible alpha fragments.
  - **Distant avatar throttling:** Parallel avatar motion (`FSParallelAvatarMotion`) and tiered animation throttling (`FSDistantAvatarAnimPeriod`, `FSFarAvatarAnimPeriod`).
  - **Vulkan memory & pipeline optimizations:** Batched texture uploads, 8-bit fast upload path, async pipeline compilation (`FS_VK_ASYNC_PIPELINES`), pooled vertex/index buffers with non-fatal OOM survival, per-program sampler/view caching, push descriptors, narrow barriers, and `VK_EXT_memory_budget` VRAM management.
- **Hoofstorm login splash & auto-updater.** Local login splash (`skins/default/html/common/hoofstorm/`) with grid status and GitHub Releases auto-updater (`fsgithubupdater.cpp`, setting `FSHoofstormAutoUpdate`).
- **Render target feedback tolerance.** Draws that sample an active attachment fall back safely instead of aborting (`FS_VK_STRICT_FEEDBACK=1` restores strict aborts).
- **Test suites** under `indra/llrender/vulkan/tests/` and a standalone skeleton in `indra/vulkan_skeleton/`.

## Status

Active development. Vulkan runs in-world with FSR 2/3.1, GTAO, colored translucent shadows, and crowd/shadow optimizations; cross-GPU coverage and some edge features (native fullscreen switching, mid-session OpenGL fallback) remain work in progress.

Windows and Visual Studio 2022 only.

## Building

Build as you would Firestorm, following the [Firestorm build instructions](https://wiki.firestormviewer.org/fs_compiling_firestorm). You also need the [Vulkan SDK](https://vulkan.lunarg.com/) with `glslang`/`glslc`. Helper scripts are in `doc/vulkan/tools/`.

## Documentation

Design notes, build commands, gotchas, profiling logs and the in-world checklist are in [`doc/vulkan/`](doc/vulkan). Start with `HANDOFF.md` and `PROJECT-NOTES.md`.

## License

Same as Firestorm and the Linden Lab viewer: LGPL 2.1. See [`LICENSE`](LICENSE) and the notices in the source tree. Firestorm and Second Life are trademarks of their respective owners.