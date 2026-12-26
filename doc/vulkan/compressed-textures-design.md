# Design: compressed textures

Status: approved 2026-12-26. Steps 1 and 2 are written and pass their tests. Not in a viewer build, not run in-world.

Goal: world textures take about a third of the graphics memory, with no visible loss, and later come back without being decoded again.

The idea comes from the feature list of [Aurora Viewer](https://github.com/Aurora-Viewer/Aurora-Viewer). Aurora is GPL 3 and Hoofstorm is LGPL 2.1, so none of its code may be used or adapted. Its source was not read for this. Everything here is our own.

## Why

- On 2026-12-26, textures held 4,958 of the 6,591 MB in use on the RX 6700 XT.
- When memory gets tight, the viewer shrinks textures and has to load them again later. It shrank about 11,300 in 13 minutes on 2026-12-26 and about 219,800 in three hours on 2026-12-24.
- Vulkan stores every colour texture as 4 bytes per pixel, even those without transparency.
- "Enable texture compression" in Preferences does nothing on Vulkan: `formatOf()` maps the compressed formats to uncompressed ones.

## What was measured

A test program encoded 260 complete textures from the user's own cache (242 megapixels, chosen at random) in BC7, mode 6 only: 16 bytes per 4 x 4 pixels, a quarter of the size. PSNR measures the error; above about 40 dB a difference is hard to see.

| | BC7 mode 6 | BC3 | BC1, no transparency |
| --- | --- | --- | --- |
| Median PSNR | 50.3 dB | 38.0 dB | 37.8 dB |
| Worst 5% below | 34.0 dB | 26.9 dB | 26.6 dB |

- 89% of the pixels are in textures at 42 dB or better. If the rest stays uncompressed, the total is about a third of today's size. That is a projection.
- Speed: 16 to 20 megapixels per second on one thread, about the same with SSE2, AVX and AVX2. Decoding with Pillow took 6.5 to 8. With the smaller mip levels, encoding adds about half of the decoding time.

Limits of the test:

- It calculated the error and did not write real BC7 blocks. Step 1 has closed this gap: the graphics card decodes the blocks exactly as calculated.
- 82 further textures could not be read by Pillow, so some kinds may be missing.
- BC1 and BC3 were done with Pillow on a quarter of the textures. A better encoder would do somewhat better.
- With `/fp:fast` the test program gave garbage, for a reason not found. The viewer is built with `/fp:precise`, which works. The encoder's own test must be built with the viewer's options.

## What was considered

| Way | Result |
| --- | --- |
| BC7, mode 6, our own encoder on the decoding threads | **Chosen.** Good quality, about 120 lines, no new library |
| BC1 and BC3 | No. Visibly worse; BC1 would halve the size again |
| All BC7 modes, with an outside library | Later, if too many textures fail the quality check |
| Encoding on the graphics card | Later. It suits this PC, but stage 2 would have to read the result back |

## Stage 1: less graphics memory

1. After decoding, `ImageRequest::processRequest()` builds the smaller mip levels, down to 1 x 1, and encodes them all. This is on the `ImageDecode` threads, not the main thread.
2. It measures the error. A texture that fails the check stays uncompressed, as today.
3. The uncompressed picture stays with it until the texture is made. Transparency analysis, click masks, sculpts and legacy bump maps work from it as before.
4. `LLImageGL` uploads all levels with `compressedImage2D()`. That is a third of the data or less for the main thread and the upload ring.

**Quality check:** keep the compressed version at 42 dB or better (an average error of 2.02 steps of 255), if 99% of the blocks are within 8 steps, and if transparency passes both on its own. With these limits 87.8% of the pixels in the sample stay compressed. For fully opaque blocks the encoder returns exactly 255, or solid surfaces could be treated as see-through. Flat colours are exact, except that opaque black becomes 1 of 255.

Normal maps and the packed PBR maps react more strongly to small errors, and PSNR says little about them. The decoder does not know what a texture is used for, so shiny surfaces need a look in-world. If they suffer, textures used that way are left out.

**Left out:** everything that is not a fetched world texture (interface, fonts, media, previews, local textures), sculpts, and anything smaller than 128 x 128. Sculpts are already marked with `setAllowCompression(false)`.

### Places that break if forgotten

- `formatOf()` stops the viewer on an unknown format. It needs BC7, plain and sRGB.
- `scaleDown()` cannot work on compressed textures: one method draws into them, the other calls `generateMipmaps()`, which refuses them. It needs a path that copies the remaining levels. This runs thousands of times per session.
- `dataFormatBits()`, `dataFormatBytes()` and `isCompressed()` must know BC7. Otherwise the texture budget does not see the saving and keeps shrinking textures.
- `readBackRaw()` can only give the slightly different version. It decodes that where nothing else is at hand. Saving a texture and other callbacks that need the picture load the original again instead.
- `getPrimaryFormat()` must keep saying whether there is alpha, because the build tools ask it. The compressed state is a separate flag, `LLImageGL::isBC7()`.

## Stage 2: no decoding on the second visit

A second cache keeps the finished BC7 levels. When a texture is needed again, it is read from disk and uploaded.

- Only complete textures are stored, because every smaller level is included. In the user's cache that is 27,568 of 88,957 entries.
- About 1.33 bytes per pixel on disk, against 0.27 for the original: 1.4 MB for 1024 x 1024. It gets its own size limit, 4 GB to start with, and drops the least recently used first.
- Each file has a version, the size and a checksum, and is written under a temporary name first. A damaged file is deleted and the original is decoded.
- The uncompressed picture no longer exists on this path. The file therefore also holds the transparency analysis and the click mask. Sculpts, bump maps, callbacks and saving a texture still use the original.

**Stop after stage 1 if the gain is not worth more.**

## With FSR 1 and FSR 2

Hoofstorm already has both upscalers. Nothing in them changes, but both can make compression errors easier to see: FSR 1 sharpens the picture, and FSR 2 asks for finer texture levels. Both are part of the in-world check.

## Setting

`RenderCompressTextures` and its two existing controls in Preferences, off by default as now. It needs a restart, also as now. On OpenGL it keeps its old meaning.

## What to expect

- **Gain:** about 5.0 GB of textures becomes about 1.7 GB, if all of them qualify in the same proportion. Fewer textures shrink and reload in busy places.
- **Price:** in stage 1 a texture appears sharp a little later on the first visit, and the decoding threads work longer.
- **Not promised:** more FPS, or a cure for the long freezes. Their cause is still unknown.

## Accepted if

Off and on, each after a restart, at the same spot with the same draw distance:

| | Limit |
| --- | --- |
| `textures` in the `VRAM by owner` log line | at most 45% |
| `Display:UpdateImages` | not higher |
| Time until the scene is sharp, stage 1 | at most 25% longer |
| Look | no difference the user notices at normal distance |

## Tests

- Encoder: known pictures, exact 255 for opaque, and real blocks decoded by the graphics card compared with the calculated result. Built with the viewer's options.
- Backend: BC7 upload of all levels, and scaling down by copying, each without validation messages.
- All Vulkan suites; `llvulkan_frame_pacing_test` is expected to keep failing.

In-world, by the user:

- Skin and faces, clothing with fine patterns, text on signs, shiny floors, foliage, hair.
- FSR 1 with sharpening, FSR 2 at Quality, and neither.
- Clicking on partly transparent objects, sculpts, saving a texture to disk.

## Steps

Each step is one commit after a full build. A build runs only when the user says so.

1. Encoder and its test, BC7 in the backend, scaling down. The viewer still behaves as before.
2. Encoding after decoding, the quality check, the memory budget. First in-world comparison. **Decide here about stage 2.**
3. The disk cache.
4. Measurements and notes.
