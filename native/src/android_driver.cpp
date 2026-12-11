// MAX PAYNE 3 MOBILE (CATONIX) - native renderer build: the custom Vulkan driver chosen in the launcher (Turnip or
// another adrenotools driver package), handed to the SDK's Vulkan loader override.
//
// From the CATONIX WWE 2K16 port's loader, itself adapted from the WWE 2K14 recompilation's Android driver loader
// (src/android_driver.h, Jarrod Feng, BSD 3-Clause), using libadrenotools (bylaws, BSD 2-Clause).
//
// The launcher (MP3Activity) passes:
//   REX_VK_DRIVER=<file name>    the driver library, e.g. libvulkan_freedreno.so; unset = the phone's driver
//   REX_VK_DRIVER_DIR=<dir>/     the folder it was unpacked to (app storage)
//   REX_VK_HOOK_DIR=<dir>/       the APK's native library folder (libadrenotools' hook libraries are there)
//   TMPDIR                       a writable folder (Android 9 needs it for patched libraries)
//
// The driver is test-started (an instance and at least one GPU) before the SDK gets it; if that fails, the phone's
// own driver is used and the log says why.

#include "android_driver.h"

#if defined(__ANDROID__) && defined(MP3_HAVE_ADRENOTOOLS)

#include <dlfcn.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include <adrenotools/driver.h>
#include <vulkan/vulkan.h>

#include <rex/logging.h>

namespace rex::ui::vulkan {
using VulkanLoaderOverride = void* (*)();
void SetVulkanLoaderOverride(VulkanLoaderOverride override_fn);
}  // namespace rex::ui::vulkan

namespace mp3::android_driver {
namespace {

constexpr uint32_t kTrialFrames = 600;
std::string g_driver_used;
uint32_t g_frames = 0;

std::string Env(const char* name) {
  const char* v = std::getenv(name);
  return v ? std::string(v) : std::string();
}

std::string WithSlash(std::string dir) {
  if (!dir.empty() && dir.back() != '/') dir += '/';
  return dir;
}

bool TestStart(void* handle, const std::string& name) {
  auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(handle, "vkGetInstanceProcAddr"));
  if (!gipa) {
    REXLOG_WARN("[driver] {}: no vkGetInstanceProcAddr", name);
    return false;
  }
  auto create = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
  if (!create) {
    REXLOG_WARN("[driver] {}: no vkCreateInstance", name);
    return false;
  }
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "mp3 driver test";
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ci.pApplicationInfo = &app;
  VkInstance instance = VK_NULL_HANDLE;
  const VkResult result = create(&ci, nullptr, &instance);
  if (result != VK_SUCCESS || !instance) {
    REXLOG_WARN("[driver] {}: vkCreateInstance failed ({})", name, int(result));
    return false;
  }
  auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
  auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(instance, "vkEnumeratePhysicalDevices"));
  auto props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(gipa(instance, "vkGetPhysicalDeviceProperties"));
  uint32_t count = 0;
  const bool ok = enumerate && props && enumerate(instance, &count, nullptr) == VK_SUCCESS && count > 0;
  if (ok) {
    std::vector<VkPhysicalDevice> devices(count);
    enumerate(instance, &count, devices.data());
    VkPhysicalDeviceProperties p{};
    props(devices[0], &p);
    REXLOG_INFO("[driver] {}: {} GPU(s); first: {}, Vulkan {}.{}.{}, driver 0x{:08X}", name, count, p.deviceName,
                VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
                VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion);
  } else {
    REXLOG_WARN("[driver] {}: the driver reports no GPU", name);
  }
  if (destroy) destroy(instance, nullptr);
  return ok;
}

void* OpenDriverOnce() {
  const std::string name = Env("REX_VK_DRIVER");
  if (name.empty()) return nullptr;
  const std::string lib_dir = WithSlash(Env("REX_VK_HOOK_DIR"));
  std::string driver_dir = WithSlash(Env("REX_VK_DRIVER_DIR"));
  const std::string tmp_dir = WithSlash(Env("TMPDIR"));
  if (lib_dir.empty() || driver_dir.empty()) {
    REXLOG_WARN("[driver] {} chosen but the folders were not passed: the phone's driver is used", name);
    return nullptr;
  }
  REXLOG_INFO("[driver] opening {} from {}", name, driver_dir);
  void* handle = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM,
                                            tmp_dir.empty() ? nullptr : tmp_dir.c_str(), lib_dir.c_str(),
                                            driver_dir.c_str(), name.c_str(), nullptr, nullptr);
  if (!handle) {
    const char* error = dlerror();
    REXLOG_WARN("[driver] libadrenotools could not open {} ({}): the phone's driver is used", name,
                error ? error : "no details");
    return nullptr;
  }
  if (!TestStart(handle, name)) {
    REXLOG_WARN("[driver] {} did not start: the phone's driver is used", name);
    return nullptr;  // left open: unloading a half-started driver is not safe
  }
  REXLOG_INFO("[driver] using {} (custom driver)", name);
  g_driver_used = name;
  return handle;
}

void* OpenDriver() {
  static void* const handle = OpenDriverOnce();
  return handle;
}

}  // namespace

void Install() {
  if (Env("REX_VK_DRIVER").empty()) {
    REXLOG_INFO("[driver] the phone's own Vulkan driver");
    return;
  }
  rex::ui::vulkan::SetVulkanLoaderOverride(&OpenDriver);
}

void OnFrame() {
  if (g_frames > kTrialFrames) return;
  if (++g_frames == kTrialFrames) {
    const std::string trial = Env("MP3_DRIVER_TRIAL");
    if (!trial.empty() && unlink(trial.c_str()) == 0) {
      REXLOG_INFO("[driver] {} frames drawn with {}: trial file removed", kTrialFrames,
                  g_driver_used.empty() ? std::string("the phone's driver") : g_driver_used);
    }
  }
}

}  // namespace mp3::android_driver

#else

namespace mp3::android_driver {
void Install() {}
void OnFrame() {}
}  // namespace mp3::android_driver

#endif
