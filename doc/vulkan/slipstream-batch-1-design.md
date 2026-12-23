# Design: first batch from Slipstream

Status: approved 2026-12-23. Step 1 passed in-world: 3 probes in use, idle in every frame once loaded, animesh kept moving. Step 2 (parts A and C) passed in-world as `Hoofstorm.slip1.exe`: part A saved 0.8 ms per frame. Part C was not measured on its own.

Source: the [Slipstream project board](https://git.slipstreamviewer.org/sky_line/Slipstream/projects/2), LGPL 2.1 like Hoofstorm. Code that is copied gets a comment or commit line naming the Slipstream commit and its author.

Goal: less main-thread work, which limits the frame rate since round 4, and one memory leak fixed. All savings below are estimates.

## Scope

| Part | Slipstream | What | Estimated saving |
| --- | --- | --- | --- |
| A | #772, our own version | Reflection probes refresh slowly while nothing important changes | up to 0.8 ms per frame on average |
| B | #318, ported | Animesh animation records are removed when the object goes | memory only |
| C | #332, our own version | Animation curves use a sorted array instead of a tree | under 0.1 ms, plus time on the avatar workers |

Dropped after reading the code:

- **#320, region lookup.** Our list search does not appear in either `round3` profile. Every listed source line took 0.27% or more, so this one costs less than about 0.05 ms. The region list is short, and Slipstream's fix adds three indexes that must be kept in step with it.
- **Slipstream's own #772 code.** It finds changes from its GPU scene store, which we do not have. Its first version also never went idle: an ordinary scene kept producing about 2.8 changes per frame, and later commits had to classify them.
- **Slipstream's own #332 code.** They decided against converting the curves, because their GPU samples them. Ours are sampled on the CPU, so the reason does not apply here.

## A. Slower probe refresh when idle

### Today

`LLReflectionMapManager::update` (`llreflectionmapmanager.cpp`) renders one probe face every second frame, without end. A full probe takes 12 faces. In the `round3` profile this was 5.5-6.3% of the main thread, about 1.1 ms per frame on average. It lands on every second frame, so those frames pay about 2.2 ms.

### Change

Two speeds for a probe that already has an image:

- **Active:** one face every 2 frames, as today.
- **Idle:** one face every `N` frames, with `N` between 2 and 8 and always even, so probes stay on the frames that skip shadow cascade 1.

`N` is picked so that refreshing every probe once takes at most 60 seconds:

    N = clamp(even_floor(60 * fps / (12 * active_probes)), 2, 8)

| Probes in use | N at 55 FPS | Full cycle today | Full cycle idle |
| --- | --- | --- | --- |
| 10 | 8 | 4 s | 17 s |
| 34 | 8 | 15 s | 59 s |
| 68 | 4 | 30 s | 59 s |
| 128 | 2 | 56 s | 56 s |

Above about 68 probes `N` falls back to 2, so nothing changes and nothing is saved. The user's settings are coverage level 2 (manual and terrain) and a limit of 128. The number of probes really in use is not logged today, so **the saving at the test spot is unknown until step 1 below**.

Probes run at active speed while any of these is true:

1. A probe in use has no complete image. A new area therefore fills in as fast as now.
2. The environment changed noticeably (sun or moon direction, sunlight or ambient colour, about 5%) and a probe has not been captured since.
3. A probe moved more than 1 m since its last capture.
4. Less than 20 seconds have passed since login or a teleport, while textures and objects are still loading. `update()` is not called at all during those, so a gap of more than 1 second between calls marks them.
5. Realtime reflections are on (`RenderReflectionProbeDetail` 2 or higher).

The default probe is forced to refresh every `RenderDefaultProbeUpdatePeriod` (2 s). At idle speed one probe takes about that long, so it would take every other turn. While idle its period becomes 10 s, the minimum Slipstream uses.

### What the user can see

A change that is not on the list, such as a light switched on, a door opened or an object rezzed, shows in reflections later than now: at most about a minute, and up to 4 times later than today. Probes do not track object changes. That is deliberate: it is where Slipstream's version got complicated.

### Setting and log

- `FSProbeIdleRefresh`, on by default. Off restores today's behaviour, which gives an A/B test in one session.
- One `#FrameSpike#` line per 300 frames: probes in use, faces rendered, idle frames, `N`, and which condition kept it active.

### Code

- `LLReflectionMap`: the time and origin of the last capture start. `mLastUpdateTime` changes on every face, so it cannot tell whether a whole capture came after a change.
- `LLReflectionMapManager`: the environment values at the last check, and the test above in `update()`.
- The `N` formula goes into a small header without viewer dependencies, so it can be tested alone.

## B. Animesh animation records (#318)

`LLObjectSignaledAnimationMap` keeps one entry per animated object and never removes any. `LLControlAvatar::updateAnimations` also adds an empty entry for every part it looks up.

Ported from Slipstream commits `8b9f416059` and `4c46016493` (backspace119):

- Look up with `find()` instead of `[]`, so reading adds nothing.
- Remove an entry when the simulator kills the object (`process_kill_object`), and for each object of a region that is dropped (`LLViewerObjectList::killObjects`).
- Move the received map into place instead of copying it.

Entries are **not** removed in `markDead`. The viewer also kills objects itself when they leave view, and the simulator does not send their animations again. Removing them there would leave animesh frozen when it comes back.

Remaining limit: an entry stays if its object never arrived, or was already culled when its region was dropped. The same goes for a linked part, if the simulator reports only the root as killed.

## C. Animation curves (#332)

`ScaleCurve`, `RotationCurve` and `PositionCurve` in `llkeyframemotion.h` store keys in a `std::map<F32, Key>`. `RotationCurve::getValue` was 0.6% of the main thread, most of it in the tree search.

Change the three `key_map_t` types to `boost::container::flat_map`. It has the same interface, and nothing outside `llkeyframemotion.cpp` uses the maps. The curves are filled once at load and only read afterwards, so worker threads stay safe.

Not included: the branch in `getValue` that can never run (`right == mKeys.end()`). It has no effect on speed, and making it work would change how animations look.

## Steps

Work goes on a new branch from `master`, one commit per part.

1. Add only the probe log line and part B. Build. The user does one 3-minute run. If more than about 68 probes are in use, or a condition would keep probes active all the time, stop and revise part A.
2. Add parts A and C. Build as `Hoofstorm.slip1.exe`. `Hoofstorm.exe` stays the rollback.
3. Run the tests, then the in-world check.

Each step needs one viewer build. The last full one took 20 minutes.

## Tests

- New stand-alone test for the `N` formula: few probes, many probes, zero probes, very low and very high FPS.
- New stand-alone test that `flat_map` and `std::map` give the same `lower_bound` result before, on, between and after keys, with duplicate and unordered input.
- `viewer_vulkan_activation_test` with the render thread on and off, and the other Vulkan suites. `llvulkan_frame_pacing_test` is expected to keep failing.

In-world, by the user:

- **A/B in one session:** `FSProbeIdleRefresh` on for 1 minute, off for 1 minute, on again. Compare with `frame-summary.py`.
- **Reflections:** look right after a teleport, and follow a change of sun position within a few seconds.
- **Animesh:** still animates after walking away until it disappears and coming back, and after a teleport away and back.
- **Avatars:** dances and walking look the same as before.

## Risks

| Risk | Handling |
| --- | --- |
| Reflections look out of date | Cycle capped at 60 s; one setting turns it off |
| A probe's faces are captured further apart in time, so moving things may not line up at the edges | Look for seams on shiny objects; lower the maximum `N` to 4 |
| The environment test is too sensitive during a day cycle and probes never idle | The log line shows the reason; raise the threshold |
| Animesh stops after returning into view | Entries are only removed on a simulator kill or a dropped region |
