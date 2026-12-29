# Design: more FPS in busy places

Status: approved 2026-12-28. Steps 1 and 2 are built, not tried in-world. Steps 3 and 4 were written on the user's word before step 0, and are built. Step 4 is on by default since 2026-12-29: 2.16 million searches compared in an 11 minute session, none different. No teleport or crowd in it. Step 0 waits for the user.

Goal: fewer milliseconds on the main thread in busy places, with no visible loss. In the measured spot: from 36 to about 42 FPS (28 to about 23.5 ms). That is an estimate, not a promise.

## What was measured

2026-12-28, `Hoofstorm.avatarsnap` build, running viewer, a shop with about 6 other avatars and 5 to 6 animesh, 1920 x 998. 4000 samples of the main thread and 3000 of the render thread (`mainprof.py`, tree with `proftree.py`), and the viewer's own log. The PC is a Ryzen 7 2700 with a Radeon RX 6700 XT.

| Part | Time per frame | Meaning |
| --- | --- | --- |
| Main thread | 28 ms, 100% busy, 1% waiting | Sets the frame rate |
| Render thread | about 20.5 ms, 74% busy | Next limit: about 49 FPS |
| GPU | 17 ms | Limit after that: about 58 FPS |

Main thread, share of samples times 28 ms. The rows overlap in places and do not add up to 28.

| Work | ms |
| --- | --- |
| Sorting the visible scene (`stateSort`), all passes | 4.5 |
| Finding what is visible (`updateCull`), all passes | 3.8 |
| Updating avatars and animesh: animation, skeleton, position. Their drawing and sorting is inside the rows above | 3.5 |
| Particles: moving them, rebuilding their geometry | 2.2 |
| Reflection probes | 2.2 |
| Rebuilding changed object geometry | 1.4 |
| Texture priorities | 0.8 |
| Local light lists | 0.6 |
| Finding the object under the mouse pointer | 0.4 |

Here, finding and sorting the visible objects for the view, two shadow layers and the reflections takes 8.3 ms, more than updating avatars. **This was not a crowd**, so it does not show what limits a club with 40 avatars: what they wear also has to be found, sorted and drawn. Step 0 measures that before steps 3 and 4 are built, and may change their order.

## Steps

Each step is its own commit after a full build, with a debug setting that switches it off while the viewer runs. The user can then compare on and off in the same spot, which is fairer than two sessions. A step that gains less than 0.3 ms is removed again.

| # | Step | Costs today | Guess at the gain | Risk |
| --- | --- | --- | --- | --- |
| 0 | Measure a real crowd: the user stands in a busy club for 3 minutes and says so. No build | - | - | none |
| 1 | Remove waste | about 1 ms | 0.5-0.7 ms | low |
| 2 | Reflections refresh half as often while the frame rate is low | 2.2 ms | about 1 ms | low |
| 3 | Particles on worker threads | 2.2 ms, of which about 0.5 can be split | 0.2-0.4 ms here, more with many particles | medium |
| 4 | Finding visible objects on worker threads | 3.8 ms, of which about 2.1 can be split | 1-1.5 ms | high |
| 5 | Decide the rest from step 0 | - | - | - |

### 1. Remove waste

- `LLToolPie::handleHover` searches the scene for the object under the pointer in every frame. New: search when the pointer or the camera moved, otherwise every fourth frame. A click still does its own search.
- `calcNearbyLights` rebuilds the light list again for every avatar impostor that is redrawn. New: once per frame.
- `stateSort` starts a timer for every group it touches, about 3,000 times per frame, only for a log line. New: opt-in through an environment variable, like `FS_VK_PASS_TIMING`.

### 2. Reflections

A probe that refreshes draws one side of its cube every second frame. `fsProbeIdleInterval` already slows this down when nothing changes. New: below 50 FPS, one side every fourth frame. A probe without a picture still runs at full speed. Visible effect: reflections follow changes half as fast. It ends above 60 FPS, not 50, so it does not switch back and forth.

Found while writing it: the existing saver never worked in the measured session, because the graphics preset had Reflection Detail on "Realtime" (`realtime=300` in every `reflection probes` log line). The session before did not. The new rule works with that setting too.

Settings: `FSSkipRedundantWork` switches step 1 off (pointer and lights), `FSProbeLowFpsRefresh` step 2. The stage timings need `FS_STAGE_TIMING=1` in the environment now.

### 3. Particles

`LLViewerPartGroup::updateParticles` moves the particles of one group. Groups are independent, except for two things, which stay on the main thread:

- particles that die or move to another group: workers only note them, the main thread applies the list afterwards
- particles with a callback

Writing the corners of each particle (`LLParticlePartition::getGeometry`) is split over the workers too. Sorting by distance and making the draw list stay on the main thread, so the order on screen does not change.

`FSParallelPool` (`fsparallelfor.h`) already does this kind of split for avatar animation.

As written (setting `FSParallelParticles`, on):

- `moveParticles()` runs on the workers, `settleParticles()` on the main thread. Below 512 moving particles nothing is split.
- Ribbon particles move on the workers too: only drawing reads the previous particle, and by then nothing moves.
- One intended difference, with the setting on or off: every group moves first, then particles change groups. Before, a particle that went to a later group was moved twice in that frame.
- Corners are split only for a group of at least 1024 particles. Waking the workers costs more than writing fewer.
- The recording shows less to gain than the table said: moving takes 0.4 ms and writing corners 0.24 ms. The rest of the 2.2 ms is work on faces and draw lists. If the gain stays below 0.3 ms in a crowd, the step goes again.

### 4. Finding visible objects

`LLSpatialPartition::cull` walks a tree of the region and collects what the camera sees. Each object group is visited once, so branches can be walked at the same time. The obstacles, from reading the code:

| Obstacle | Solution |
| --- | --- |
| Results go into one global list (`sCull`) | Each task has its own list. The main thread joins them in the old order |
| The camera number is a global (`LLViewerCamera::sCurCameraID`) | It cannot change: the main thread takes part in the search |
| `rebound()` changes the tree | Run it first, on the main thread |
| `checkOcclusion()` reads results from the render thread and changes the group | Tasks use the state from the last check and note the group. The main thread checks it while joining: it drops a branch that turned hidden and searches one that turned visible itself. Nothing appears later than before |
| `markOccluder`, `updateDistance`, counters | Done while joining |

A debug setting runs the old way as well and compares both lists in every frame. It has to stay silent for a whole session before the new way becomes the default.

As written: `fscullwalk.h` (split, search, join) and `LLSpatialPartition::cullParallel()`. All trees of one view share one round of the workers. Settings: `FSParallelCull` (on) and `FSParallelCullCheck` (off), which searches again with the old code after joining and logs under `ParallelCull`: up to 10 differences, and once a minute the number of searches compared.

The 3.6 ms in the recording: shadows 1.5 (nearly all of it can be split), main view 1.8 (0.7 of it reading occlusion results, 0.3 `rebound()`), reflections 0.2.

`stateSort` is the largest item, but it changes objects, builds geometry and fills draw lists as it goes. Splitting it would touch most of the upstream drawing code. Not proposed now.

### 5. After that

Candidates, chosen by the crowd measurement: the parts of the avatar update that are still serial, texture priorities, and the render thread. The render thread needs about 20.5 ms here, so below that the main thread gains nothing more. Splitting its work (shadow passes recorded on a second thread) would be a project of its own.

## Not proposed

- Slower animation for distant avatars: causes the attachment jitter the user reported.
- Redrawing sun shadows less often: caused the jerky avatar shadows, off since 2026-12-26.
- Lower quality defaults.

## Tests

- `indra/newview/tests/fsparallel_test.cpp`, passes 2026-12-28:
  - Step 3: moves simple stand-in particles serially and in parallel and compares positions, ages and dead ones. The viewer's own particle code is not covered.
  - Step 4: 3000 rounds with artificial trees, 1.2 million nodes. Compares everything the main thread does, its order, and the occlusion state afterwards, with branches turning hidden and visible. Then the in-world comparison above.
- All Vulkan suites as before. Only `llvulkan_frame_pacing_test` may fail.
- In-world, by the user: particles, ribbons, reflections, tooltips and hover text, fast camera turns (missing or late objects), then on and off in the same spot for 2 minutes each.

## Order

0 and 1 first, together with the build that is already waiting (shader cache fix). Then 2, 3 and 4, one build each.
