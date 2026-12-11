# Native renderer, Stage 1: probe results (v0.7.0-probe, 2026-12-11)

Run: Nothing Phone 3a, Turnip, ~5 min, gameplay windows 46-54 of `d3d_probe.csv` (309 frames, 6.2-7.2 fps).
The probe cost little: the same 6.5-7 fps as v0.5.0 without it.

## Main finding: the game waits for the GPU

- `83028EE8` is called **~4,090,000 times per frame**, all from `83033018` (+0x98). It is the D3D runtime's spin
  delay (`db16cyc` loop + a check of the GPU read pointer write-back at device+11024).
- `83033018` is the "wait until the GPU has read up to X" function (compares `*(dev+11024)` with the target): called
  2 times per frame, from `D3DDevice_Swap` (83038298) and 83033134.
- So the game's render thread finishes its frame early and spins at Swap until the emulated GPU catches up. The
  bottleneck is the GPU side (Xenos emulation of ~1,580 draws and ~58 resolves per frame), not the recompiled game
  code. This is exactly what a native renderer removes.

## Device

`0x4006C400` = the D3D device (r3 of every device method below).

## Function map (calls per gameplay frame; confidence)

| address | per frame | args (r3..r7) | callers | identification |
|---|---|---|---|---|
| 83037BB0 | 1 | dev, B9795088, 0, 0x20, 6 | 82D9F17C | **Swap** (confirmed, Stage 0) |
| 83037660 | 1 | dev, ... | 82D9F124 | pre-Swap (likely end-of-frame / BlockOnFence setup) |
| 8302A120 | 1,580 | dev, **4** (triangle list), 0, 0, 0xC | 82DA0024, 82D9FF70 | **DrawIndexedVertices** (likely: primitive type 4, calls the shader upload 8303D680) |
| 83029848 | 114 | dev, 4, 0x1E, 0x18 | 82D9F040 | **DrawVertices** / non-indexed draw (likely) |
| 83029838 | 114 | dev, ptr, 0x70, 0, float | 82D9C000 | its wrapper / BeginVertices (to confirm) |
| 83027F48 | 1,581 | dev, 0, 2, 0x20 | 82D9FFD4 (same RAGE function as the draw) | per-draw setup: SetIndices / SetStreamSource (to confirm) |
| 83031690 / 83031898 | 618 / 510 | dev, x, B999B878, BCFE9D40 | 82DAB64C / 82DAB5A4 | **SetVertexShader / SetPixelShader** pair (likely; 0x208 apart like GTA V's pair) |
| 83031448 / 83031520 | 4,960 / 4,647 | dev, 0, data, 0x10 | RAGE 82DAxxxx | **Set{Vertex,Pixel}ShaderConstantF** (likely: start, data, count) |
| 83031AB0 | 580 | dev, 4027B0C0, C9260220, C9260260, 0x2B50 | 82D9FFC8 | shader / vertex declaration bind (to confirm) |
| 83027E28 | 1,633 | dev, 3, 0 | many RAGE sites | **SetTexture**(dev, sampler, texture) (likely) |
| 8302E008 | 58 | dev, 0, 0, B9795088 | 82DA8A28, 82DA89F4 | **Resolve** (likely: ~58/frame matches the GPU's resolve count) |
| 83028A70 | 92 | dev, 40279C40, 0, 0x500, 0x2D0 | 82D9E9D8 | SetRenderTarget / viewport, 1280x720 (likely) |
| 83027FD8 / 83027DD8 / 830285B0 | 144 / 123 / 294 | dev, surface, 0, 0x320, 0x320 | 82D9Exxx | the same for 800x800 targets (shadow maps) (likely) |
| 830286E0 / 83028D48 | 108 | dev, 0, 0, B98CD020 | 82D9EECC | depth-stencil / surface set (to confirm) |
| 83028D70 | 17 | dev, 1, 0x58, F8FFF000, 4 | 823CF64C | Clear candidate (to confirm) |
| 830259F0..83026778 (~50) | 1-440 each | dev, value, 0, 0x500, 0x2D0; r8 = own address | 82D9DFBC dispatch | **per-state SetRenderState_*** (r8 = the setter, called through a table) |
| 8303C550 / 8303C790 / 8303C8E8 | 2,461 / 1,576 / 2,162 | dev, mask, reg base 0x2300 / 0x2182 / 0x4400, shadow | runtime | pending-register flushes (render state, PS constants) |
| 8303D680 / 8303D490 | 870 / 1,335 | dev, ... | from the draw | shader microcode upload (IM_LOAD_IMMEDIATE) / ALU constant load |
| 83033018 | 2 | dev, target | Swap | wait for the GPU read pointer |
| 83028EE8 | 4,090,000 | | 83033018 | spin delay inside that wait |

## Next (Stage 2)

Hook Swap, the draws, shaders, constants, textures, render targets, Clear and Resolve with detours that record each
call's state into a per-frame list (still calling the originals, so the picture stays emulated), check the list
against the GPU's own counts, then draw the first pass (HUD / menus) natively.
