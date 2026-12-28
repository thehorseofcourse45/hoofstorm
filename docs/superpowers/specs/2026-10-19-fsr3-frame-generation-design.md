# FSR 3 frame generation (Vulkan)

Date: 2026-10-19, rewritten 2026-12-28. Status: proposed, waiting for approval. It starts with a trial that can end the project. Nothing is built.

## Goal

Show one computed frame between every two drawn frames, so motion looks smoother: for example 36 drawn and 72 shown.

## What changed since the first draft

| First draft | Now | Source |
| --- | --- | --- |
| Cannot help when the main thread is the limit; show a warning | **Wrong.** The computed frame needs almost only GPU time. In the measured busy place the GPU has about 11 of 28 ms free | measurement in `doc/vulkan/crowd-fps-design.md` |
| Needs the upscaler | Not since FSR 3.1: a "prepare" step replaces it. The user runs without the upscaler | AMD, combined integration guide |
| Extra queues: unknown | Answered: the RX 6700 XT offers 8 graphics and 4 compute queues, all able to present | `vulkaninfo`, 2026-12-28 |
| Present mode: decided later | The user's card offers FIFO and IMMEDIATE, no MAILBOX | `vulkaninfo` |
| No rule for the frame rate | At least 60 drawn FPS recommended, below 30 avoided. Drawn frames must stay a little below half the refresh rate: under 72 at 144 Hz | AMD, GPUOpen |

## The honest limits

- **Below 60 drawn FPS, errors are easier to see.** The busy places where this is wanted most run at 30-45. So the crowd project comes first: it raises the number this one builds on.
- Above 72 drawn FPS it is useless on a 144 Hz screen and has to switch itself off.
- Input feels slower. A drawn frame is held back while the computed one is shown.
- It does not make the viewer faster. Turning the camera looks smoother but does not react sooner.
- Errors to expect: halos around moving avatars, see-through hair (it has no motion data of its own here, only the camera's), particles, half-transparent windows.

## Step 1: trial

Throwaway code on its own branch, behind an environment variable. About these questions:

1. Can the device be created with four queues, and do all existing suites still pass?
2. Does AMD's replacement swapchain show our frames without Vulkan validation errors, also after resizing, minimizing and switching VSync?
3. Does it survive the programs that hook into the viewer on this PC (RivaTuner, Bandicam, OBS)?
4. How much GPU time and memory does it take at 1920 x 1017? AMD's table says about 130 MB for native resolution, measured with DirectX on another card.
5. Is the time between shown frames even?
6. **Does the user like it**, at about 36 and at about 60 drawn FPS?

Any clear no ends the project, with a short note of the findings. Question 6 decides on its own.

The trial needs more source files from AMD's FidelityFX SDK 1.1.4 (frame interpolation, optical flow, swapchain; MIT licence), from the same GitHub version as the upscaler files already in the project. Approving this design includes that download.

### A cheaper way to try the effect

AMD's driver has its own version, Fluid Motion Frames. According to AMD's requirements page it supports Vulkan, but on RX 6000 cards only in exclusive fullscreen, with VSync off. Our Vulkan code never asks for exclusive fullscreen, so whether the driver treats the viewer's fullscreen mode as such is unknown. The user can try it without any code: fullscreen in the viewer, Fluid Motion Frames on in AMD's software. If the overlay shows it as active, question 6 is answered in minutes. The driver version knows nothing about our motion data, so ours should look better, not worse.

## Step 2: if the trial passes

- **Swapchain:** creating, acquiring, presenting and destroying in `VkContext` go through one place that uses either our code or AMD's. AMD's swapchain can stay in place while the feature is off; it then costs one extra copy per frame. Whether that is acceptable or a restart is better is decided from the trial.
- **Motion data:** `generateFsr2Motion` and `renderFsr2AvatarVelocity` run only with the upscaler today. They have to run without it, and without its camera jitter.
- **Interface:** AMD gets the picture without the interface as well and finds the interface by comparing (the "HUD-less" way). It is the smallest change, with small errors on half-transparent windows. If those disturb, the interface is drawn into its own image.
- **Synchronous first.** The variant on the compute queue needs double images and is only worth it if measured.
- **Threads:** all calls come from the render thread. The frame number goes up by exactly 1 for each presented frame.
- **History is dropped** on teleport, camera jump, resize, snapshots and when the feature is switched on.
- **Switches itself** off above 90% of half the refresh rate and below 30 drawn FPS, with some delay so it does not flicker on and off.
- **Setting:** `RenderFSR3FrameGen`, off by default, one checkbox next to the upscaler with a tooltip about input delay. Greyed out on OpenGL and where the queues are missing.
- **When something fails:** the setting is unticked, one log line, back to the normal swapchain.
- The FPS display shows drawn and shown frames separately, so the numbers stay honest.

## Tests

- Device with four queues and with a pretended single queue.
- Swapchain test in a window with validation on: 300 frames, resize, VSync, on and off.
- All suites with the feature off. Only `llvulkan_frame_pacing_test` may fail.
- In-world, by the user: walking avatars, hair, particles, windows and chat, teleport, resize, 40 minutes for memory.

## Out of scope

OpenGL, AMD's newer machine-learning version, HDR, more than one computed frame.
