# Design: snapshot of your avatar on a transparent background

Status: approved 2026-12-28. Step 1 (the mask) is built and checked in-world by the user. Steps 2 to 4 are built and work in-world (user, 2026-12-28). Not tried: see-through hair or lace, 3840 x 2160.

Idea source: [Slipstream pull request 1341](https://git.slipstreamviewer.org/sky_line/Slipstream/pulls/1341), LGPL 2.1, like Hoofstorm. Its description and parts of its diff were read, nothing was run. Our method is different, because Slipstream has its own renderer. Any code we do reuse keeps its notices and a credit.

Goal: save your avatar as a PNG with nothing behind it, ready to place on another picture, with soft hair edges and the light of the place where you stand.

Done means:

- Hair and lace are partly transparent in the PNG, with no dark or bright rim on any background colour.
- Your avatar has the same colours and shadows as in a normal snapshot from the same spot.
- Normal snapshots and normal frames do not change.

## What the user sees

The **Capture** list in the snapshot window gets a fourth entry, last in the list: **My avatar, transparent background**. While it is chosen:

- It works with Save to Disk only. The other destinations already switch the list back to Colors.
- The format is PNG. JPEG and BMP are greyed out, and the previous choice comes back afterwards.
- Interface and HUDs are greyed out and left out of the picture. Image filters are greyed out and not applied.
- The preview shows the avatar on a grey checkerboard, which is not saved.

What is in the picture: your avatar and everything it wears. What stands in front of you cuts you out, as the camera sees it: walls, furniture, other avatars.

If the picture cannot be taken, a message says why, and no file is written. The cases are: OpenGL is in use, the camera is under water, an RLVa vision sphere or overlay (`@setsphere`, `@setoverlay`) is active, there is not enough graphics memory, or your avatar is not in view. The list then goes back to Colors, so the preview does not fail again on every refresh.

## How it works

A normal snapshot frame is drawn with the whole world. Light, shadows, reflections and haze on the avatar are therefore right without extra work. Two steps are added near the end of the frame:

1. Shadows, solid surfaces, lighting and haze are drawn as today. Water is skipped.
2. **Find the avatar.** Your avatar's solid parts are drawn again, alone, into a separate depth image. Where that depth matches the depth of the full scene within a small tolerance, the avatar is the front surface.
3. **Cut out.** A full-screen pass runs after the haze and before the last see-through pool (`POOL_ALPHA_POST_WATER`). Avatar pixels keep their colour and get alpha 0. All others become black with alpha 1. The scene's depth stays.
4. **Hair and other see-through parts.** Only your avatar's are drawn. The world's depth is still there, so a wall in front cuts hair as well.
5. **Finish.** Coverage is 1 minus alpha. The colour is divided by it before tone mapping, so an edge pixel is tone mapped as hair, not as hair mixed with black. The picture is read from the tone mapped image, not from the window.

Step 4 needs no new hair shaders. `LLDrawPoolAlpha::forwardRender` already multiplies the target's alpha by (1 - opacity) for every see-through layer, to dim glow behind it. Starting from 1, the value left at the end is exactly how much background shows through, for any number of hair layers.

### Smooth outlines

Step 3 gives solid parts such as skin and mesh clothing a hard edge, and FXAA and SMAA cannot run on a cut-out. So the picture is drawn 8 times, each time shifted by a fraction of a pixel, and averaged. The average is taken on colour multiplied by coverage, and divided again at the very end, after any resizing. That order is what avoids dark rims.

Drawing 8 times takes roughly 8 times as long as a normal snapshot. Not measured. The small preview is drawn once.

### Other ways that were considered

| Way | Why not |
| --- | --- |
| Draw the avatar alone in an empty scene, and compare with the depth of a normal frame (Slipstream) | The avatar has to be lit a second time, without the world for contact shadows and reflections |
| Draw on black and on white and compare | Works, but draws the see-through parts twice and needs more memory |
| One picture at double size, scaled down | Four times the graphics memory, at a time when running out of it is an open problem |

## The part to prove first

Steps 2 and 4 need your avatar's parts on their own, in the middle of a frame. `generateImpostor` already collects one avatar and its attachments this way, with a separate list (`LLCullResult`), but it runs before the main scene is drawn. Not proven yet:

- that the frame's own list, filtered down to the avatar, can be used between haze and the see-through pools without disturbing the rest of the frame. Building a second list there, as `generateImpostor` does, would reset the lists still in use
- that the second drawing gives nearly the same depth as the first, for rigged and unrigged attachments, masked textures and fullbright faces
- that worn animesh can be collected too; `generateImpostor` leaves it out

The first step of the work is a test version that shows only the mask from step 2. If it fails, the work stops there and this design is revised.

## Traps in the existing code

| Where | Problem | What we do |
| --- | --- | --- |
| Glow | Uses the same alpha channel | Skip the glow draws in the see-through pool, the glow and sun ray passes. The cut-out pass overwrites earlier glow |
| Haze | Adds colour to every pixel that has a surface | Cut out after it, never before |
| `renderFinalize` | Brightness is measured from the picture, and a black background would make the avatar too bright | Keep the last measured brightness |
| `renderFinalize` | Sharpening, background blur, vignette, frame helper and the final pass spread or lose alpha | Skip all of them. Both tone mapping shaders already pass alpha through |
| `renderFinalize` | Keeps a copy of the scene for the next frame's reflections | Skip the copy |
| `rawSnapshot` | Fixed to 3 colour channels, pads the width for BMP, and treats unknown types as depth | Give the new type its own branch with 4 channels |
| `rawSnapshot` | Draws in tiles when large buffers do not fit | Refuse with a message. The shifted drawing does not work with tiles |
| Sub-pixel shift | Exists only for the FSR 2 upscaler, and is off in snapshots | A small separate hook in the camera setup |
| `onCommitLayerTypes` | Turns the position in the list into the type | Add the new entry last in both the list and the enum |
| Snapshot filters | They leave alpha alone, but most measure the whole picture or mix neighbouring pixels, so the black empty pixels would change the avatar and its outline | Greyed out and not applied; the choice comes back afterwards |

## Limits

- Glass and other see-through things in front of you do not cut you out and are not in the picture.
- Glow leaves no halo. Purely additive effects are missing, because they cover nothing.
- See-through parts below a water surface are missing. Solid parts are shown without water.
- Your shadow on the ground is not in the picture.
- Background blur, glow and vignette are missing. They would need the background.
- Vulkan only.

## Cost

- Nothing when not used: no new buffers, and one check per snapshot.
- While taking the picture: one extra set of images with depth, about 20 to 28 bytes per pixel. That is about 170 to 230 MB at 3840 x 2160. It has the same formats as the scene's, so nothing has to be compiled for the first picture. It comes on top of what a normal snapshot of that size needs. It is freed afterwards.

## Not in this version

- Other avatars. Far ones are drawn as flat stand-ins, and RLVa can hide who they are; both need rules of their own.
- A picker for who is in the picture, black and white masks, studio lights, a ground shadow, saving to inventory.

## Tests

- Unit test for the colour maths: multiply, average, resize, divide. Fully transparent pixels end up as 0, and a half-covered red edge stays pure red.
- Vulkan test beside `frames_test.cpp`: two layers of 50% opacity over an empty background must give 75% coverage and the right colour. With a nearer surface in front they must give 0. The nearer surface is not covered by the test yet, only by the in-world check.
- All existing suites as before. Only `llvulkan_frame_pacing_test` may fail.

In-world, by the user:

- Blended hair, masked hair, lace, an unrigged attachment, a fullbright face, a glowing part and worn animesh.
- Half behind a wall, and with another avatar in front.
- Paste the PNG on white, on black and on a strong colour, and look for rims.
- Compare brightness with a normal snapshot from the same spot.
- Take a normal snapshot afterwards; it must look as before.
- Take one at 3840 x 2160, and one with graphics memory nearly full.

## Order of work

0. First build, test and commit the graphics memory fixes. They change `llviewerwindow.cpp` and `llviewerdisplay.cpp`, which this work changes too, and large snapshots depend on them.
1. The mask on its own (the part to prove).
2. Cut-out, see-through parts and tone mapping, one drawing per picture.
3. The 8 shifted drawings and the averaging.
4. Snapshot window, messages and preview.

Steps 2 to 4 became one commit: they were written together and built once.

Each step is a small commit after a full build passes. Building waits for the user's word.

## Decided

The first version shows only your own avatar (user, 2026-12-28). It gives the most useful picture and avoids the problems with far and hidden avatars.
