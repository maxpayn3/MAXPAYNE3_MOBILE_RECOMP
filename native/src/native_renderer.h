// MAX PAYNE 3 MOBILE (CATONIX) - renderer profiles (native_renderer.cpp), chosen with MP3_RENDERER:
//   native       (default) the scene drawn by the SDK's native renderer: no EDRAM emulation, truth frames
//   native_plus  native + resolve write-back skips and shader specialisations (faster, less margin)
//   classic      the emulated renderer of this SDK (for comparison)
#pragma once

#include <string_view>

namespace mp3::native_renderer {
std::string_view Profile();
// In OnPreSetup, after the GPU plugin is loaded (its settings must exist).
void Apply();
}  // namespace mp3::native_renderer
