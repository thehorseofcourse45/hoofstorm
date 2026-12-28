# Design: more FPS in busy places

Status: approved 2026-12-28. Steps 1 and 2 are written and compile, not in a viewer build. Step 0 waits for the user.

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
| 3 | Particles on worker threads | 2.2 ms | 1-1.3 ms | medium |
| 4 | Finding visible objects on worker threads | 3.8 ms | 1.5-2 ms | high |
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

`LLViewerPartGroup::updateParticles` moves the particles of one group. Groups are independent, except for three things, which stay on the main thread:

- particles that die or move to another group: workers only note them, the main thread applies the list afterwards
- ribbon particles, which read the previous particle
- particles with a callback

Writing the corners of each particle (`LLParticlePartition::getGeometry`) is split over the workers too. Sorting by distance and making the draw list stay on the main thread, so the order on screen does not change.

`FSParallelPool` (`fsparallelfor.h`) already does this kind of split for avatar animation.

### 4. Finding visible objects

`LLSpatialPartition::cull` walks a tree of the region and collects what the camera sees. Each object group is visited once, so branches can be walked at the same time. The obstacles, from reading the code:

| Obstacle | Solution |
| --- | --- |
| Results go into one global list (`sCull`) | Each task has its own list. The main thread joins them in the old order |
| The camera number is a global (`LLViewerCamera::sCurCameraID`) | Pass it to the task |
| `rebound()` changes the tree | Run it first, on the main thread |
| `checkOcclusion()` reads results from the render thread and changes the group | Tasks use the state from the last check; the main thread updates it while joining. Something that comes into view can appear one frame later |
| `markOccluder`, `updateDistance`, counters | Done while joining |

A debug setting runs the old way as well and compares both lists in every frame. It has to stay silent for a whole session before the new way becomes the default.

`stateSort` is the largest item, but it changes objects, builds geometry and fills draw lists as it goes. Splitting it would touch most of the upstream drawing code. Not proposed now.

### 5. After that

Candidates, chosen by the crowd measurement: the parts of the avatar update that are still serial, texture priorities, and the render thread. The render thread needs about 20.5 ms here, so below that the main thread gains nothing more. Splitting its work (shadow passes recorded on a second thread) would be a project of its own.

## Not proposed

- Slower animation for distant avatars: causes the attachment jitter the user reported.
- Redrawing sun shadows less often: caused the jerky avatar shadows, off since 2026-12-26.
- Lower quality defaults.

## Tests

- Step 3: a stand-alone test moves the same particles serially and in parallel and compares positions, ages and the list of dead ones.
- Step 4: a test with an artificial tree compares both result lists, including their order; then the in-world comparison above.
- All Vulkan suites as before. Only `llvulkan_frame_pacing_test` may fail.
- In-world, by the user: particles, ribbons, reflections, tooltips and hover text, fast camera turns (missing or late objects), then on and off in the same spot for 2 minutes each.

## Order

0 and 1 first, together with the build that is already waiting (shader cache fix). Then 2, 3 and 4, one build each.
