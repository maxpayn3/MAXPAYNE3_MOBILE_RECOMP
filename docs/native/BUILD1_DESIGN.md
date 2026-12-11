# Native renderer, build 1 (steps 1 + 2): shadows and G-buffer native, with a resolution option

Status: design, not implemented. Base: the classic build (ReXGlue 0.13.1 + patches/rexglue-android.patch).

## Evidence this rests on

- Stage 1-2: per gameplay frame, 3 shadow cascades at 800x800 (~450 draws), then small targets, then the 1280x720
  scene (1,300-3,400 draws), HUD, final resolve, Swap. ~45-55 resolves per frame.
- v0.7.8-v0.8.1: the emulated GPU's CPU-side work is ~35 ms a frame; the rest of the ~110-140 ms frame is the
  phone's GPU executing what the emulator submits (draws + EDRAM ownership transfers + resolve compute + readback
  copies). Tiled Turnip gave no gain and crashes; readback changes give at most ~2 fps and flicker.
- Shader microcode reaches the GPU as IM_LOAD (0x27) / IM_LOAD_IMMEDIATE packets; the game's objects do not hold it.
  So the native path lives in the SDK's GPU module, where packets, translator, texture cache and Vulkan device are.

## Where native passes plug in

`VulkanCommandProcessor::IssueDraw` -> `VulkanRenderTargetCache::Update` (host render target path) chooses EDRAM-
backed host render targets, performs ownership transfers (`PerformTransfersAndResolveClears`), and `Resolve` copies
EDRAM ranges into textures through compute shaders. A native pass replaces, for one recognised pass:

1. **Targets**: our own VkImages per pass kind (shadow cascade depth D32/D24S8; G-buffer 4 colour + D24S8), sized
   `pass size x scale` (scale 1.0 / 0.75 / 0.5: 720p / 540p / 360p for the scene; shadows independently).
2. **Draws**: the same translated pipelines (pipeline cache keyed with the native render pass), viewport/scissor
   scaled, drawn into our images instead of the EDRAM-backed ones; no ownership transfers inside the pass.
3. **Resolve**: the pass's Resolve becomes a direct copy / blit from our image into the texture cache's texture for
   the destination address (format-matched, scaled), instead of the EDRAM resolve compute; the texture cache entry is
   marked as GPU-written so later reads sample it without re-upload.
4. **Fallback**: anything the pass recogniser does not match (unexpected format, MSAA, a mid-pass EDRAM read) ends the
   native pass and continues on the emulated path for the rest of the frame, so the picture never breaks.

## Pass recognition (from the Stage 2 capture)

- Shadow cascade: colour writes off, depth writes on, surface pitch 800, depth-only; ends with Resolve flags 0x14.
- G-buffer: 1280-pitch surface, colour formats 0 / 3 / 12 (8888, 2_10_10_10_FLOAT, its 16-bit-float view), depth
  D24S8 with stencil marks, ended by the resolves of albedo 06A0D000, normals 080D0000, material 06675000, RT3 08468000,
  depth 19048000 (and the second depth copy 07D38000, already remapped).

## Risks to check on the phone

- Depth format and stencil behaviour of our images vs the EDRAM path (people disappeared when stencil was off).
- Scaled G-buffer sampled by the emulated lighting pass at 1280x720 texture coordinates (step 3 removes this by doing
  lighting natively; in build 1 the lighting pass samples a scaled texture through the texture cache's scaled-resolve
  support, which the SDK already has for draw_resolution_scale > 1).
- Auto-exposure reads stay on the emulated path in build 1 (full readback), so no flicker.
