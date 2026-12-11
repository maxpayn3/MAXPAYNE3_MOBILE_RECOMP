// MAX PAYNE 3 MOBILE (CATONIX) - native renderer Stage 1: one detour per probed guest function (d3d_probe_list.inc).
// A strong definition of sub_XXXXXXXX replaces the generated weak one, so direct calls and indirect calls (function
// table) both come here; the original runs unchanged as __imp__sub_XXXXXXXX.
#include "generated/default/mp3_funcs.h"

#include "d3d_probe.h"

#define MP3_PROBE(name, address, index)                                                                                  \
  extern "C" REX_FUNC(name) {                                                                                     \
    if (mp3::d3d_probe::g_on)                                                                                     \
      mp3::d3d_probe::Hit(index, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32,           \
                          uint32_t(ctx.lr), base);                                                                      \
    if (mp3::d3d_probe::g_post_wanted == (address)) {                                                             \
      const uint32_t r4_in = ctx.r4.u32;                                                                          \
      __imp__##name(ctx, base);                                                                                   \
      mp3::d3d_probe::PostHit(address, r4_in, base);                                                              \
      return;                                                                                                     \
    }                                                                                                             \
    __imp__##name(ctx, base);                                                                                     \
  }
#include "d3d_probe_list.inc"
