# GL vs Vulkan parity run

Status: **not done.** This is the single biggest open gap — every performance number in `PROJECT-NOTES.md` is user-reported, and there is no like-for-like OpenGL comparison. This document defines the run so it can be repeated.

The harness already exists: `VulkanPacing` logs per 300 frames (`llrenderbackend_vulkan.cpp:145`), `FrameSpike` logs main-loop frames over 20 ms (`llappviewer.cpp`), and `mainprof.py` samples the main thread. What was missing was a fixed procedure.

## Run it

1. Close the viewer. Make sure `Hoofstorm.exe` in `build-vc170-64\newview\Release` is the build you want to measure.
2. Pick a scene: a busy region with avatars, foliage and water, and a fixed camera spot. Write down the region name and camera spot — both runs must use the same one.
3. Run `doc/vulkan/tools/parity-run.cmd vulkan`. It starts the viewer and waits; **you** log in and go to the spot. The script does not launch or log in.
4. Stay in the scene for at least 5 minutes with the viewer **focused**. `BackgroundYieldTime` (40 ms) sleeps every frame while unfocused, so unfocused FPS is about half the focused number and is not comparable.
5. Note the FPS shown in the status bar. Close the viewer normally (this saves the driver cache).
6. Repeat steps 3–5 with `FS_RENDER_BACKEND=opengl` (set it in the launcher or environment), same scene, same spot.
7. Copy the last `VulkanPacing` 300-frame block from `Firestorm.log` into `doc/vulkan/parity/<stamp>_vulkan.log` and `<stamp>_opengl.log`. Save the FPS numbers to `<stamp>.txt`.

## What to read in the log

`VulkanPacing` gives the per-300-frame averages and p95:

| Line | Meaning |
| --- | --- |
| `recording avg/max ms` | CPU draw-recording time, the render-thread record |
| `fence/acquire/present avg ms` | fence wait, swapchain acquire, presentation wait |
| `GPU avg/max ms` | GPU frame time from timestamp queries |
| `blocking <kind>; calls/total ms` | synchronous partial submits (readback, query, upload, explicit) |
| `buffer storage alloc/reuse/evict` | vertex/index buffer churn |
| `texture staging alloc/ring` | upload allocations and ring hits |
| `VRAM used/budget MB` | device-local use vs the OS budget (`VK_EXT_memory_budget`) |
| `frames in flight` | 1 or 2, from `FS_VK_FRAMES_IN_FLIGHT` |

`FrameSpike` lines (`to Main:Display`, `to Display:Sky`, `to Main:Sleep`) show main-loop stalls over 20 ms. `Display:Sky` is `stateSort` + `rebuildPools` (avatar arrivals); `Main:Sleep` is `endRenderBackendFrame` waiting on the render thread.

## Pass criteria

- **Same scene, same spot, viewer focused, both backends.** Anything else is not a parity measurement.
- **Record FPS for both**, plus the `VulkanPacing` averages. Say which is faster and by how much.
- **Fence wait.** If `fence avg ms` is a large fraction of the frame on Vulkan, the GPU is the bound and two frames in flight (`FS_VK_FRAMES_IN_FLIGHT=2`) is the next thing to try — not more CPU work.
- **Blocking submits.** Any non-zero `blocking ... calls` per 300 frames is a synchronous stall to investigate (the design doc hazard list covers them).
- **No VK_ERROR, no validation lines, no repeated `FSR 2 upscale not recorded`** in `Firestorm.log` for either run.

## Known caveats

- The comparison is only meaningful on the same GPU. All historical numbers are from an AMD Radeon RX 6700 XT.
- `BackgroundYieldTime` makes unfocused runs non-comparable; only use focused samples.
- GPU timestamp queries lag the frame by one (or two with 2 frames in flight), so `GPU avg` is a frame behind the CPU numbers in the same block.
- FSR 2 must be **off** for a native comparison, or the render sizes differ between backends.

## Next step

Once there is a real measurement, `README.md` Status and the `PROJECT-NOTES.md` top section should quote it instead of "unmeasured", and further optimization should target whatever the run shows is dominant.