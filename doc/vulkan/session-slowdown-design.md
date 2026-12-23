# Design: freezes and slowdown after region changes

Status: approved 2026-12-23. Built and installed 2026-12-23, not run in-world. The stand-alone test of change 1 passes: `indra/llmath/tests/llvolumemgr_release_test.cpp`.

Source: one 9-minute session of `Hoofstorm.batch3.exe`, main thread sampled about 70 times a second (39,122 stacks), and the 17-minute session before it. Both were run by the user, with the same start and end spot.

## What was measured

### Freezes when an old region is dropped

`LLWorld::removeRegion` destroys everything of a region in one frame. Seconds, from the samples (`unrefVolume` is part of `cleanDeadObjects`):

| Drop | Total | Free objects (`cleanDeadObjects`) | of it mesh data (`unrefVolume`) | Mark dead | Save object cache |
| --- | --- | --- | --- | --- | --- |
| 1 | 0.29 | 0.08 | 0.05 | 0.17 | 0.04 |
| 2 | 0.13 | 0.01 | 0.01 | 0.03 | 0.08 |
| 3 | 0.81 | 0.52 | 0.39 | 0.22 | 0.05 |
| 4 | 0.69 | 0.38 | 0.25 | 0.18 | 0.13 |
| 5 | 0.23 | 0.10 | 0.06 | 0.07 | 0.05 |
| 6 | 1.61 | 1.28 | 0.97 | 0.20 | 0.08 |

The large freezes are mostly the freeing of mesh data that no object uses any more.

### Slower frames at the same spot

9.3 ms at the start, 11.2 ms after the tour (+1.8 ms). The second window ends 35 seconds after the last region drop, so clean-up was still running. In the earlier session the difference was 0.7 ms after a longer wait.

| Part | Start | End |
| --- | --- | --- |
| Name tags, `idleUpdateNameTagText` | 0.25 | 0.50 |
| of it `visualParamWeightsAreDefault` | 0.16 | 0.39 |
| Texture list, partly deleting old textures | 0.30 | 0.67 |
| Everything else, small increases almost everywhere | 8.8 | 10.0 |

Draw commands were about 7% higher at the end. The rest has no single cause in this profile.

## Changes

### 1. Free mesh data over several frames

`LLVolumeMgr::unrefVolume` deletes an unused volume group at once. Instead, the group goes on a pending list, and the main loop deletes groups for at most 2 ms per frame. On exit the list is emptied at once.

Groups are already out of the lookup map at that point and hold only mesh data, so nothing can find or use them. If the same mesh is needed again it is loaded from cache, as today.

Expected, from the table: drop 6 from 1.6 to about 0.65 s, drop 3 from 0.8 to 0.4 s, drop 4 from 0.7 to 0.45 s. The freed work is spread over a few seconds at up to 2 ms per frame. Memory is given back a few seconds later.

### 2. Check avatar shape less often

`getHasMissingParts` walks the shape parameters of every avatar in every frame to decide whether it is still a cloud. The result only matters while an avatar loads. Change: keep the shape result, and check again at most 4 times a second per avatar.

Expected: up to 0.2-0.4 ms per frame, about 2-4 FPS at 100 FPS. A new appearance message triggers a check at once, so a cloud clears as fast as today.

## Left out

- **Marking objects dead (up to 0.22 s) and saving the object cache (up to 0.13 s).** These are what remains of the freeze. Both touch the region while it is being deleted, so they need more care. Measure again after change 1.
- **Host buffer memory that stays at about 800 MB.** System RAM, no link to the frame rate found.
- **The spread-out slowdown.** Cause not known. Measure again after these changes, with 3 minutes at the end spot.

## Tests

- Stand-alone test for change 1 if `llvolumemgr` links without the viewer: a released group is not found again, a second request makes a new one, the list empties.
- All Vulkan suites, `llvulkan_frame_pacing_test` expected to keep failing.
- In-world, by the user: the same tour with the recorder. Meshes look right after returning, avatars still turn from cloud to body.
