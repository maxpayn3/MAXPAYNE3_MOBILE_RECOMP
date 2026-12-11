# Native renderer, Stage 2: one-frame capture results (v0.7.1-capture, 2026-12-11)

8 captures (`d3d_frame_1..8.csv`): 2 menu / loading frames (135 and 321 calls), 6 gameplay frames (24,800-54,000
calls). Analysed: frame 6 (frame 1892), 54,000 calls; 46,321 on the render thread, 7,496 on a second thread.

## Verified

- **Device register shadow layout.** At every draw, dev+10368 holds registers 0x2000.. exactly as the GPU sees them:
  `RB_SURFACE_INFO RB_COLOR_INFO RB_DEPTH_INFO`, e.g. `14000500 000302D0 00010000` (1280 pitch, colour format 3
  = 2_10_10_10_FLOAT at EDRAM 0x2D0, depth at 0) and `14000500 000C02D0` (format 12, the HDR target the WWE 2K14
  native renderer refused). These are the same values the emulator logged (`colour 0x000302D0 / 0x000C02D0`). So the
  game's own copy of the GPU state can be read at every draw without touching the emulator.
- **Frame boundary.** One Swap per frame on the render thread; the capture between two Swaps is a whole frame.

## Frame structure (gameplay frame 6)

| order | pass | evidence |
|---|---|---|
| 1 | 3 shadow cascades at 800x800 (191, 318, 107 draws), each ended by Resolve(flags 0x14) | 8302E008 r4=0x14 after each |
| 2 | small targets: 320x180, 128x128, 256x256, 512x1024, 32x32 (luminance chain), 640x360 | target-size calls (r6/r7) |
| 3 | main scene at 1280x720: G-buffer (format 0 / 3 / 12 colour targets), lighting, post | 1,381 draws on `RB_COLOR_INFO 0x00000180`, 616 on `0x000302D0`, 259 on `0x002C02D0` |
| 4 | **HUD / 2D**: `DrawVertices` (83029848) with primitive 8 (rectangle list) and inline vertices (83029838 hands a vertex pointer in the command buffer, `A8E5xxxx`), one texture + state change per sprite | last ~150 calls before Swap |
| 5 | final Resolve to the front buffer, then Swap | 8302E008 (dev, 0, 0, B97950BC) from 82DA1EC4, then 83037660, Swap |

Draws per gameplay frame: 1,580-3,003 indexed + ~114 non-indexed.

## Corrections to the Stage 1 map

| address | Stage 1 guess | from the ordered capture |
|---|---|---|
| 83036A00 | unknown | **SetTexture**(dev, sampler 0-19, texture object, fetch-slot bit `0x80000000 >> sampler`): the end-of-frame reset clears samplers 0..0x13 with exactly those bits |
| 83027E28 | SetTexture | stream / vertex fetch slot set (dev, 0..3, null at frame end): SetStreamSource-like (to confirm) |
| 83031690 / 83031898 | shader pair | confirmed as a pair set before every draw; reset to null at frame end |
| 83028A70, 83027FD8, 83027DD8, 830285B0, 83028020 | render target sets | called in a fixed block with (width, height) in r6/r7: viewport / scissor / target-size setters (exact roles to confirm) |
| 8302E008 | Resolve | confirmed: ends each shadow cascade, each small target, and the frame (to the front buffer) |
| 83029838 | wrapper | **BeginVertices**-style: returns the inline vertex pointer the HUD quads are written to |

## Not working

- The GPU-side frame log hook (`rex_mp3_request_framelog`) was not found from the game (`dlopen("librexgpu.so",
  RTLD_NOLOAD)` + `dlsym`). The device shadow already gives the GPU state per draw, so the cross-check above did not
  need it; it will be fixed when the emulator side is needed again.

## Stage 3 plan (native HUD)

Inputs, all available at the hooked calls: the shader objects (83031690 / 83031898 args -> microcode in guest memory),
the texture objects (83036A00 r5 -> fetch constant), the inline vertices (83029838), the render states (per-state
setters, plus the device shadow), the target (front buffer composite after the scene). The Xenos shaders will be
translated with the SDK's own shader translator (already in the build), then drawn by our Vulkan pass on top of
the emulated scene; the emulated HUD draws are then skipped.

## Stage 3a results (v0.7.2-stage3a dumps, 2026-12-11)

Verified from `d3d_objects_*.txt` (217 shader objects, textures, 400 vertex draws per capture):

- **Fetch-constant shadow at dev+0x480** holds standard Xenos texture fetch constants, 6 dwords each. Example slot:
  `8A004800 19048097 0059E4FF 01000D11 00000000 00000210` = base 0x19048000 (the frame's good depth copy),
  1280x720 (width-1 0x4FF, height-1 0x2CF). So every draw's textures can be read from the game's own state.
- **Texture objects** (83036A00 r5) embed the same 6-dword fetch constant at +0x1C, e.g. `82000002 00CE9400
  001FE0FF 00000D10 000000C0 ...` = a 256x256 texture.
- **HUD / inline vertices**: 36-byte vertices in the command buffer (`A8xxxxxx`), float positions + a packed colour
  (`FFFFFFFF`) + UVs; primitive 5 (triangle fan) and 8 (rectangle list), counts 3-20.
- **Shader objects**: physical (address, size) pairs at +0x44 / +0x48 (e.g. `05F80000`, `0x1D1` = 465 dwords: one
  dumped fragment shader is exactly 1,860 bytes), more pairs at +0x50 / +0x5C. Not yet proven: the dump read those
  addresses through the virtual view (all zeros). v0.7.3 reads them through the 0xA0000000 physical view so the
  bytes can be matched against the emulator's microcode dumps.

## Stage 3a: where the shader microcode lives (v0.7.7, 2026-12-11) - SOLVED

The emulator's shader-load log (`DIAG shaderload`, 1,500 unique loads in one run):

- **1,369 loads are `IM_LOAD_IMMEDIATE`**: the microcode copied inline into the command buffer (addresses 0x088xxxxx,
  0x1942xxxx = ring / command buffer).
- **131 loads are `IM_LOAD`** (PM4 opcode **0x27**, not 0x25 as v0.7.6 assumed): the microcode stays in physical memory
  at 0x0508xxxx-0x0520xxxx and 0x193Fxxxx; the packet carries `address | type` and the size in dwords.
- In the command buffer, the runtime writes per shader change `C0022F00 <phys> <size> <0x10>` (LOAD_ALU_CONSTANT,
  opcode 0x2F: the shader's constants) followed by `C0012700 <phys | type> <size>` (IM_LOAD). Seen verbatim in the
  v0.7.7 command-buffer dumps (e.g. `C0012700 050FE6E0 000000D8` = vertex shader at 0x050FE6E0, 216 dwords).
- The objects RAGE passes to 83031690 / 83031898 do not hold these addresses (they are RAGE shader wrappers; their
  0x05F8xxxx fields are something else).

Consequence for the native renderer: the reliable per-draw source of shaders (and constants) is what the D3D runtime
writes into the command buffer for that draw (IM_LOAD / IM_LOAD_IMMEDIATE / LOAD_ALU_CONSTANT), read with the
emulator's own packet decoding, not the game's objects. The HUD path therefore belongs in the SDK's GPU module
(shader translator, texture loader, Vulkan device all there), fed by the draws the probe identifies as HUD.
