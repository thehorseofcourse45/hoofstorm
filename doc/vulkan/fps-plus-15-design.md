# Plan: 15 FPS more on the Vulkan renderer

Status: approved 2026-12-22. Steps 1 and 4 and the shadow fix are built, not run in-world; steps 2 and 3 wait for a profile. All gains below are estimates; none is measured.

## Baseline

Source: the 2026-12-21 session log (21:06-22:55 local). File times show that build already contains the uncommitted shadow throttles in `pipeline.cpp`, not plain 0.1.9. Reproduce with `python doc/vulkan/tools/frame-summary.py`.

- Viewer focused: 107 blocks of 300 frames, median 18.6 ms (about 54 FPS).
- Another 353 of 571 rendered blocks have `Main:End` at 2.3-3 ms, median 21.3 ms (47 FPS). This matches the 2 ms sleep in `LLAppViewer::doFrame`, which runs only when the viewer is unfocused (or hidden) and textures are loading. Without `Main:End` those blocks take 18.6 ms too.
- GPU: median 13.2 ms, p75 14.7 ms, p90 15.7 ms (all rendered blocks with `Main:End` under 6 ms). Fence wait is about 0.01 ms, so the main thread is the limit.

## Can it gain 15 FPS?

54 to 69 FPS means 18.6 to 14.5 ms, so about 4.1 ms less main-thread work. That is possible at the median but tight:

- The GPU needs more than 14.7 ms in a quarter of the blocks. There the GPU caps the frame rate below 69 FPS and main-thread work alone cannot reach the target.
- The last crowd block before logout averaged 30 ms on the GPU. That caps it near 33 FPS whatever the CPU does.

## Approved scope

Step 1, step 4, the shadow fix below, and one focused viewer run with the profiler attached. Steps 2 and 3 name targets only; they come back as concrete designs after that profile.

## Proposed steps, each its own build and commit

| # | Step | Main-thread time today | Guess at the saving |
| --- | --- | --- | --- |
| 1 | Build with `USE_LTO=ON` (exists, currently OFF). The December 15 profile is flat with many small cross-library calls. Risk: it has not been linked with our `/FORCE:MULTIPLE` flag yet. Build it before the shadow fix, so the current `Hoofstorm.exe` is a same-source control; keep that exe and name the new one differently. After configure, check `WholeProgramOptimization` in the `llrender`, `llmath`, `llcharacter` and `firestorm-bin` project files. C: has 39 GB free, so build in place: a full rebuild, and another to go back. | whole frame | 1-2 ms |
| 2 | Object updates (`objlist` in the idle log). Profile first; `LLVOAvatar::idleUpdateMisc` (attachments, serial) is the first suspect. | about 4.2 ms | about 1 ms |
| 3 | Sun shadow cascade 0: state sort 0.84 ms, simple 0.59 ms, alpha 0.34 ms. | about 2.2 ms | 0.5-1 ms |
| 4 | Stop writing one `#FrameSpike#` line for every frame over 20 ms (89,810 lines with display phases in this log). Keep the 300-frame averages. | not measured | under 0.3 ms |

Sum: about 2.5-4.3 ms, which is 62-70 FPS from 54. The target is at the top of that range.

Separate choice, not a renderer gain: drop the 2 ms sleep while unfocused and loading. Expected 47 to about 54 FPS in that state, at the cost of more CPU and GPU use in the background. With the low end of the steps above it would reach about 62 FPS, so +15 there. Open question: was the viewer visible but unfocused (second monitor)? If it was in active use, `getAppHasFocus()` is wrong and that is a bug to fix.

Not proposed: AVX2 (auto-updated installs on older CPUs would crash), distant-avatar throttling (attachment jitter), a higher `FSShadowFarCascadeInterval` (flashes), lower quality defaults.

## Bug in the uncommitted `pipeline.cpp` change (found by reading, not reproduced; fixed 2026-12-22)

The new throttle for cascade 1 skips every other frame and reuses `mShadowProjection[1] * mShadowModelview[1]`. Reflection-probe renders go through `generateSunShadow` too. They draw cascades 0-1 into `mAuxillaryRT` but overwrite those same two matrices, and also set `sCascadeValid[1]`. A skipped main frame after a probe update then pairs the main shadow map with the probe's matrix, so middle-distance shadows can flicker. Cascades 2-3 are safe because probes only draw 0-1.

Second case, all throttled cascades: the "no possible shadow receivers" branch clears the map without resetting `sCascadeValid[j]`, so the next skipped frame samples an empty map.

Fix: keep the main camera's matrices for a skipped cascade separate from the probe's, and reset the valid flag in the no-receivers branch. This keeps the throttle's saving. Dropping the cascade 1 throttle instead could give back up to about 0.7 ms per frame, which the sum above does not include.

## Measuring

The user runs the viewer focused, same spot and settings, 5 minutes before and after each step. Compare with `frame-summary.py`. Step 2 also needs `doc/vulkan/tools/mainprof.py` attached to the running viewer.

## Results, 2026-12-22

Same spot, focused, 4 avatars in view, `frame-summary.py`:

| Build | Blocks | Median | FPS |
| --- | --- | --- | --- |
| `Hoofstorm.pre-lto.exe` | 24 | 33.16 ms | 30.2 |
| `Hoofstorm.lto-shadowfix.exe` | 45 | 28.61 ms | 35.0 |

Not a perfect match: run 2 had about 10% fewer draws (about 12,700 against 14,200 per frame) and less GPU time (16.3 against 19.2 ms), so part of the 4.8 FPS may be a lighter scene. Cascade 1 fell from about 4.2 to 2.5 ms.

## Second round, proposed

From two 1500-sample main-thread profiles of the new build (`profile-lto-shadow.log`, `profile-lto-objlist.log`). Times are profile shares of a 28.6 ms frame. Savings are estimates.

| # | Change | Cost today | Guess at the saving | Visible effect |
| --- | --- | --- | --- | --- |
| A | `vkrenderthread.h`: the command queue zero-fills every record (`vector::resize`, about 51,000 records and 5 MB per frame) before overwriting it. Use a buffer that does not. | 1.1 ms | 0.6-1.1 ms | none |
| B | `generateSunShadow`: test the throttle before `getVisiblePointCloud` and the frustum fit. Today a skipped cascade still does both. | 1.7 ms for the point clouds | about 0.6 ms | none |
| C | `LLReflectionMapManager::update`: render a probe face every second frame. | 2.3 ms | about 1.1 ms | reflections refresh half as often |
| D | Some avatars still animate serially in `updateCharacter`. Find out which condition excludes them (first suspect: `hasLoadingMotions`), then defer them too. | about 1 ms | up to 0.5 ms | none intended |
| E | Setting only: `RenderShadowSplits` 3 to 1, which drops cascades 2-3. | 3.2 ms | about 2.8 ms after B | distant shadows change or disappear |

A-D: about 25.5 ms, or 39 FPS. A-E: about 23 ms, or 44 FPS. +15 from the 30.2 FPS control means 22.1 ms, so without E the target is out of reach at this spot, and with E it is close but not certain.

## Second round results, 2026-12-22

Back-to-back runs, same spot, focused, no other GPU app:

| Build | Blocks | Median | FPS |
| --- | --- | --- | --- |
| `Hoofstorm.pre-lto.exe` (control) | 27 | 24.29 ms | 41.2 |
| `Hoofstorm.round2.exe` (A-D) | 49 | 20.14 ms | 49.7 |

+8.5 FPS. +15 from this control means 56.2 FPS, or 17.8 ms: another 2.3 ms. GPU time is 13.7 ms, so the main thread is still the limit. Change E (`RenderShadowSplits` 1) removes cascades 2-3, which cost about 1.6 ms in `round2`: about 54 FPS, still short by about 0.8 ms. D had no effect (no loading motions seen).

## Fourth round, approved and built 2026-12-23. Result: render thread freed, no measurable FPS gain (run 5 in PROJECT-NOTES.md)

`round3` measured 44.7 to 53.7 FPS (+9.0) against `pre-lto`, back to back with the same avatar and animesh load. +15 means 59.7 FPS, or 16.75 ms: another 1.9 ms.

Correction: the main thread is no longer the only limit. Over 20 s focused, the render thread was 95.5% busy and the main thread 93.9%. The main thread waits on the render thread for 0.7 ms per frame (median, run 2). Cutting only main-thread work would soon hit the render thread.

Profiles: `profile-round3-main.log`, `profile-round3-render-thread.log` (3000 samples each). Costs are sample shares of a frame of about 19 ms; savings are estimates.

| # | Change | Thread | Cost today | Visible effect |
| --- | --- | --- | --- | --- |
| H | `vkrenderthread.h` `Thread::execute` reads the clock twice per record, about 85,000 times per frame, only to find records over 4 ms. Make it opt-in through an environment variable, like `FS_VK_PASS_TIMING`. The `#VulkanSlowRecord#` log line then stays silent by default. | render | 13.8%, about 2.6 ms | none |
| I1 | `vkbackends.cpp` `recordCommon` looks up `statPassDraws` in a `std::map` on every draw, for a log counter. Keep a pointer to the current entry until the key changes or the map is cleared. | render | 5.0%, about 0.9 ms | none |
| I2 | `VulkanTextureBackend::mTextures` is hashed on every texture bind. Find textures by index, as buffers already do (`mById`), and keep the map for names outside that range. | render | 5.6%, about 1 ms | none |
| J | `getRenderQuery32/64`: a finished occlusion query takes the lock and searches the map three times. Read availability and result in one call. | main | 2.1%, about 0.4 ms | none |

Expected: H, I1 and I2 take about 3-4 ms off the render thread, but the frame gains only what the main thread was waiting for, about 0.7 ms. With J: about 17.6-17.9 ms, or 56-57 FPS (+11 to +12).

To pass +15 after that: `RenderShadowSplits` 3 to 1, a setting that needs no build. About 1.6 ms, so roughly 61 FPS, at the cost of distant shadows. Decide after this round is measured.

Not proposed: prefetching in the octree walks (the main thread's cache misses are spread thin over upstream code), and particle rebuilds (about 4.7% with `rebuildPriorityGroups`; no redundant step found).
