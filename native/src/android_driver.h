// MAX PAYNE 3 MOBILE (CATONIX) - custom Vulkan driver (android_driver.cpp).
#pragma once

namespace mp3::android_driver {
// Before anything starts Vulkan: hands the launcher's driver (if any) to the SDK's loader override.
void Install();
// Once per presented frame: after 600 frames the driver trial file is removed.
void OnFrame();
}  // namespace mp3::android_driver
