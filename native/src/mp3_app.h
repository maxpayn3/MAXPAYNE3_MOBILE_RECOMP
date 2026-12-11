// MAX PAYNE 3 MOBILE (CATONIX) - the native renderer build's app: Max Payne 3 on ReXGlue 0.10 + the WWE 2K14 port's
// SDK patches (the native renderer, truth frames, sub-720p + SGSR, async submit, batched readback, disk pipeline cache)
// + this port's own SDK patches (patches/k14-sdk: frame generation, Max Payne 3 resolve / depth fixes).
//
// The launcher (MP3Activity) passes the settings as command-line cvars (--name=value) and MP3_* environment variables.
// Anything the player puts in Download/MP3Mobile/args.txt wins over the defaults set here.
#pragma once

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/system/gpu_plugin.h>

#include "android_driver.h"
#include "native_renderer.h"

class Mp3App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Mp3App>(new Mp3App(ctx, "mp3", PPCImageConfig));
  }

 protected:
  void OnConfigurePaths(rex::PathConfig& paths) override {
    REXLOG_INFO("[mp3] MAX PAYNE 3 MOBILE (CATONIX), native renderer build: game {}, user data {}",
                rex::path_to_utf8(paths.game_data_root), rex::path_to_utf8(paths.user_data_root));
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    // The GPU is the runtime-loaded "xenos" plugin (librexgpu-xenos.so next to libmain.so). Loaded here so its settings
    // (Vulkan, readback, the native renderer) exist before the lines below set them.
    if (config.gpu_plugin.empty()) config.gpu_plugin = "xenos";
    if (!config.graphics) {
      config.graphics = rex::system::LoadGpuPlugin(config.gpu_plugin, "vulkan");
      if (!config.graphics) config.graphics = rex::system::LoadGpuPlugin(config.gpu_plugin, "any");
    }

    // Renderer profile (native_renderer.h): native (default) / native_plus / classic.
    mp3::native_renderer::Apply();

    // Host render targets (phones have no fragment shader interlock).
    SetDefault("render_target_path_vulkan", "fbo");
    // Max Payne 3 binds some textures with an "invalid" fetch constant type (cutscenes); the console tolerates it.
    SetDefault("gpu_allow_invalid_fetch_constants", "true");
    // Auto-exposure reads the luminance resolves on the CPU every frame: delayed readback gave one-frame black
    // flicker on Turnip (classic build v0.4.24), immediate readback fixed it (v0.4.25).
    SetDefault("readback_resolve", "full");
    // Show frames even while new shaders compile: skipping them looked like a frozen black scene at the first
    // gameplay section (classic build).
    SetDefault("vulkan_async_skip_incomplete_frames", "false");

#if defined(__ANDROID__)
    // The phone's driver sends a stream of debug messages; formatting them costs real time.
    SetDefault("vulkan_log_debug_messages", "false");
    // Phones share memory with the CPU: the PC texture budget would push the game out of memory.
    SetDefault("texture_cache_memory_limit_soft", "768");
    SetDefault("texture_cache_memory_limit_hard", "1536");
    SetDefault("texture_cache_memory_limit_render_to_texture", "64");
    SetDefault("mnk_mode", "false");
    // Custom Vulkan driver (launcher: GRAPHICS DRIVER), before anything starts Vulkan.
    mp3::android_driver::Install();
#endif

    REXLOG_INFO("[mp3] renderer {}: gpu_native={} draw_height={} present={} sgsr_sharpness={} frame_generation={} "
                "readback_resolve={} readback_resolve_batch={} async_submit={} disk_pipeline_cache={} driver={}",
                mp3::native_renderer::Profile(), rex::cvar::GetFlagByName("gpu_native"),
                rex::cvar::GetFlagByName("gpu_native_truth_draw_height"), rex::cvar::GetFlagByName("present_effect"),
                rex::cvar::GetFlagByName("present_sgsr_edge_sharpness"),
                rex::cvar::GetFlagByName("present_frame_generation"), rex::cvar::GetFlagByName("readback_resolve"),
                rex::cvar::GetFlagByName("readback_resolve_batch"), rex::cvar::GetFlagByName("vulkan_async_submit"),
                rex::cvar::GetFlagByName("vulkan_disk_pipeline_cache"), EnvOr("REX_VK_DRIVER", "phone"));
  }

 private:
  // A value from the command line / args.txt wins: only settings still at their default are set.
  static void SetDefault(const char* name, const char* value) {
    if (rex::cvar::GetFlagSource(name) != rex::cvar::Source::kDefault || rex::cvar::HasNonDefaultValue(name)) return;
    if (!rex::cvar::SetFlagByName(name, value)) REXLOG_WARN("[mp3] {} is not a setting of this SDK", name);
  }

  static const char* EnvOr(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? v : fallback;
  }
};
