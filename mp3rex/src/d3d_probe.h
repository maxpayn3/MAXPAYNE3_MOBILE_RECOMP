// MAX PAYNE 3 MOBILE (CATONIX) - native renderer Stage 1: graphics call probe (d3d_probe.cpp).
#pragma once

#include <cstdint>

namespace mp3::d3d_probe {
// Whether the probe is on (MP3_D3D_PROBE, default on in the probe build; "0" turns it off).
extern bool g_on;
// Called at the entry of every probed guest function (d3d_probe_hooks.cpp), before the original runs: its first
// argument registers and the guest return address (who called it).
// base = host address of guest address 0 (to read the device's register shadow at draws during a frame capture).
void Hit(uint32_t index, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6, uint32_t r7, uint32_t r8, uint32_t lr,
         const uint8_t* base);
// Stage 3a: the one function whose effect is read after it returns (the shader upload into the command buffer,
// 0x8303CA38), while a capture is recording; 0 otherwise.
extern volatile uint32_t g_post_wanted;
void PostHit(uint32_t address, uint32_t r4_in, const uint8_t* base);
}  // namespace mp3::d3d_probe
