# FSR 3 frame generation (Vulkan)

Date: 2026-10-19, rewritten 2026-12-28. Status: proposed, waiting for approval. Steps 1 and 2 can each end the project. Nothing is built.

## Goal

Show one computed frame between every two drawn frames, so motion looks smoother: for example 36 drawn and 72 shown.

## What changed since the first draft

| First draft | Now | Source |
| --- | --- | --- |
| Cannot help when the main thread is the limit; show a warning | **Wrong.** The computed frame needs almost only GPU time. In the measured busy place the GPU has about 11 of 28 ms free | measurement in `doc/vulkan/crowd-fps-design.md` |
| Needs the upscaler | Not since FSR 3.1: a "prepare" step replaces it. The user runs without the upscaler | AMD, combined integration guide |
| Extra queues: unknown | Answered: the RX 6700 XT offers 8 graphics and 4 compute queues, all able to present | `vulkaninfo`, 2026-12-28 |
| Present mode: decided later | The user's card offers FIFO and IMMEDIATE, no MAILBOX | `vulkaninfo` |
| SDK 1.1.4 is the last one with Vulkan | Outdated: AMD's SDK 2.4 supports Vulkan again, with the older, non-learning method for cards like the RX 6700 XT. It comes as ready-made, signed DLLs instead of source | [AMD FSR Frame Generation](https://gpuopen.com/amd-fsr-framegeneration/) |
| No rule for the frame rate | At least 60 drawn FPS recommended, below 30 avoided. Drawn frames must stay a little below half the refresh rate: under 72 at 144 Hz | AMD, GPUOpen |

## The honest limits

- **The recommended range is very small here: about 60 to 65 drawn FPS.** AMD advises against less than 60, and on a 144 Hz screen it has to stop a little below 72.
- **Busy places will not reach that range.** The measured one runs at 36 FPS, the crowd project aims for about 42, and the GPU alone allows about 58 there. Frame generation would run at 30-60 drawn FPS, where AMD says errors are easier to see. It works there, but whether it looks good enough is a matter of taste. That is why the user tries the effect before any code is written.
- Above 72 drawn FPS it is useless on a 144 Hz screen and has to switch itself off.
- Input feels slower. A drawn frame is held back while the computed one is shown.
- It does not make the viewer faster. Turning the camera looks smoother but does not react sooner.
- Errors to expect: halos around moving avatars, see-through hair (it has no motion data of its own here, only the camera's), particles, half-transparent windows.

## Step 1: try the effect without code

AMD's driver has its own version, Fluid Motion Frames. According to AMD it supports Vulkan, but on RX 6000 cards only in exclusive fullscreen, with VSync off (from a search summary; AMD's page could not be opened to check).

The user switches Hoofstorm to fullscreen, switches Fluid Motion Frames on in AMD's software and walks around a busy place. AMD's overlay shows whether it is active.

- Active, and the user likes it: go on with step 2. Our version should look better, because it knows how things move.
- Active, and the user does not like it at 30-45 drawn FPS: the project ends here.
- Not active: this says nothing. Our Vulkan code never asks for exclusive fullscreen, so the driver may not accept it. Then the user decides whether step 2 is worth it.

## Step 2: trial

Throwaway code on its own branch, behind an environment variable. About these questions:

1. Can the device be created with four queues, and do all existing suites still pass?
2. Does AMD's replacement swapchain show our frames without Vulkan validation errors, also after resizing, minimizing and switching VSync?
3. Does it survive the programs that hook into the viewer on this PC (RivaTuner, Bandicam, OBS)?
4. How much GPU time and memory does it take at 1920 x 1017? AMD's table says about 130 MB for native resolution, measured with DirectX on another card.
5. Is the time between shown frames even?
6. **Does the user like it**, at about 36 and at about 60 drawn FPS?

Any clear no ends the project, with a short note of the findings. Question 6 decides on its own.

The trial starts by choosing between two AMD packages: SDK 1.1.4 (source, MIT licence, same version as the upscaler files already in the project) and SDK 2.4 (signed DLLs, maintained). To check for 2.4: whether its licence allows shipping the DLLs in our release, and whether it works next to our 1.1.4 upscaler. AMD warns that programs which hook into the swapchain can disturb the timing, so question 3 matters. The user is asked again before either one is downloaded.

## Step 3: if the trial passes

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
