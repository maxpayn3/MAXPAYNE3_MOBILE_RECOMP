# Native renderer, Stage 0: Max Payne 3's Direct3D runtime map

Goal of the native renderer (GTA V recomp style): catch the game's own graphics calls (draw, set state, set shader,
set texture, clear, resolve, present) and draw them with our own Vulkan code instead of emulating the Xbox GPU.
Stage 0 finds those functions in `default.xex` (SHA-1 `d36c6b8e6afc796b4c82f831aff6bf41ba494e6a`). The approach
(map the XDK Direct3D runtime, then confirm by a call probe) follows the public write-up of the GTA V recomp
(`docs/d3d_map.md` there); no code from it is used.

Sources: the ReXGlue 0.13.1 code generator's output for this xex (64,682 functions) and its MMIO report, read with
`docs/native/scripts/` (call graph from the generated C, PM4 packet header scan).

## Confirmed (static evidence)

| address | function | evidence |
|---|---|---|
| 83037BB0 | **D3DDevice_Swap** (present) | the only caller of `VdSwap`, also calls `VdGetSystemCommandBuffer` and `VdPersistDisplay`; r3 = the device |
| 82D9F108 | RAGE caller of Swap (end of frame) | calls 83037BB0 |
| 83045088 | second caller of Swap (system / loading screen path) | calls 83037BB0 |
| 83034820 | ring buffer init | calls `VdInitializeRingBuffer`, `VdEnableRingBufferRPtrWriteBack`; writes the PM4 `ME_INIT` packet |
| 8303FE40 | engine init | calls `VdInitializeEngines`, `VdSetGraphicsInterruptCallback` |
| 8303FC70 | display mode setup | calls `VdQueryVideoMode`, `VdSetDisplayMode(Override)`, `VdGetCurrentDisplayInformation` |
| 83043D80 / 830440D0 | L2 lock / unlock (XPS / command buffer) | call `KeLockL2` / `KeUnlockL2` |

## PM4 packet writers (static scan of `lis 0xC0xx` + `ori opcode<<8`)

| packet | functions |
|---|---|
| DRAW_INDX_2 (0x36) | 83032240, 8303AE30, 8303AF88, 83040EC0 |
| EVENT_WRITE_SHD (0x58) | 830339C8, 83043978, 83043A08, 830444E0, 830484B8, 830486B0 |
| EVENT_WRITE_ZPD (0x5B, occlusion query) | 830456C0 |
| WAIT_REG_MEM (0x3C) | 8302CEB0, 8302ECF0, 830337B8, 83033B08, 830376F0, 83037988, 83039488, 8303AB60, 8303B998, 8303BB08, 8303C610 |
| LOAD_ALU_CONSTANT (0x2F) | 8303D490 (from 8303D680) |
| IM_LOAD_IMMEDIATE (0x27, shader upload) | 8303D680 (called from 83029848, 83029D08, 8302A120, 8302CC50, 830397F8, 83039EA8, 8303A2C8) |

The main indexed draw (`DRAW_INDX`, 0x22) is not built with a plain `lis/ori` pair, so the scan does not see it: the
Stage 1 probe finds it by call count (hundreds per frame) and arguments.

## Region

The runtime sits at about **0x83020000-0x8304B000**, with related code from 0x82FD0000 (the lowest GPU MMIO writer is
82FD7B20). 215 functions in 0x82FD0000-0x8304C000 are called from outside the region: those are the API entry
points RAGE uses (most called: 82FEC908, 8303B918, 8302E008, 83021A98, 83023120, 830271B0, 83029848, 83029838).

## Stage 1: call probe (build v0.7.0-probe)

`mp3rex/src/d3d_probe*.cpp`: a detour on all 1,868 functions in 0x82FD0000-0x8304C000 (strong definitions replace
the generated weak ones; the original runs unchanged). Every 5 seconds it writes
`Download/MP3Mobile/logs/d3d_probe.csv`: calls per frame (frames counted at 83037BB0), the last r3-r8 of each
function, and up to 4 callers with counts. `MP3_D3D_PROBE=0` (args.txt: `env:MP3_D3D_PROBE=0`) turns it off.

From that table Stage 1 names: DrawIndexed / Draw / BeginVertices, SetVertexShader / SetPixelShader,
SetTexture / fetch constants, shader constants, render state flush, SetRenderTarget / SetDepthStencil, Clear,
Resolve, and the device layout (r3 of the device methods = the D3D device).
