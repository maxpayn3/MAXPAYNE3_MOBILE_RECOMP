// MAX PAYNE 3 MOBILE (CATONIX) - Android entry point.
// SDL's Java SDLActivity loads libmain.so and calls SDL_main(argc, argv). The ReXGlue title app
// defines a plain main() (REX_TITLE_APP in main.cpp), so SDL_main forwards to it.
//
// Diagnostics for phone-only testing: everything the runtime prints to stdout/stderr goes to
// logcat (tag MP3Mobile) and to Download/MP3Mobile/logs/runtime_stdout.txt, and a fatal signal
// writes Download/MP3Mobile/logs/native_crash.txt before the normal Android crash handling.
#if defined(__ANDROID__)
#include <android/log.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <cstdlib>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <unwind.h>
#include <dlfcn.h>
#include <initializer_list>
#include <jni.h>
#include <android/native_window_jni.h>
#include <SDL3/SDL.h>
#include <rex/main_android.h>
#include <adrenotools/driver.h>
#include <dlfcn.h>

extern "C" void SDL_SetMainReady(void);
int main(int argc, char** argv);

namespace {
constexpr const char* kTag = "MP3Mobile";
constexpr const char* kLogDir = "/storage/emulated/0/Download/MP3Mobile/logs";
int g_out_file = -1;
int g_crash_fd = -1;
struct sigaction g_old_actions[32];

void RawWrite(int fd, const void* data, size_t len) {
  const ssize_t r = write(fd, data, len);
  (void)r;
}

void* StdioPump(void* arg) {
  const int fd = static_cast<int>(reinterpret_cast<intptr_t>(arg));
  char buf[2048];
  size_t used = 0;
  for (;;) {
    const ssize_t n = read(fd, buf + used, sizeof(buf) - 1 - used);
    if (n <= 0) break;
    used += static_cast<size_t>(n);
    if (g_out_file >= 0) RawWrite(g_out_file, buf + used - n, static_cast<size_t>(n));
    char* start = buf;
    char* nl;
    while ((nl = static_cast<char*>(memchr(start, '\n', buf + used - start))) != nullptr) {
      *nl = '\0';
      __android_log_write(ANDROID_LOG_INFO, kTag, start);
      start = nl + 1;
    }
    used = static_cast<size_t>(buf + used - start);
    memmove(buf, start, used);
    if (used >= sizeof(buf) - 1) {
      buf[used] = '\0';
      __android_log_write(ANDROID_LOG_INFO, kTag, buf);
      used = 0;
    }
  }
  return nullptr;
}

void RedirectStdio() {
  mkdir("/storage/emulated/0/Download/MP3Mobile", 0777);
  mkdir(kLogDir, 0777);
  char path[256];
  snprintf(path, sizeof(path), "%s/runtime_stdout.txt", kLogDir);
  g_out_file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  snprintf(path, sizeof(path), "%s/native_crash.txt", kLogDir);
  g_crash_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  int fds[2];
  if (pipe(fds) != 0) return;
  setvbuf(stdout, nullptr, _IOLBF, 0);
  setvbuf(stderr, nullptr, _IONBF, 0);
  dup2(fds[1], STDOUT_FILENO);
  dup2(fds[1], STDERR_FILENO);
  pthread_t t;
  pthread_create(&t, nullptr, StdioPump, reinterpret_cast<void*>(static_cast<intptr_t>(fds[0])));
  pthread_detach(t);
}

void WriteStr(const char* s) {
  if (g_crash_fd >= 0) RawWrite(g_crash_fd, s, strlen(s));
}
void WriteHex(uintptr_t v) {
  char b[19] = "0x0000000000000000";
  for (int i = 17; i >= 2; --i) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; }
  WriteStr(b);
}

_Unwind_Reason_Code CrashFrame(struct _Unwind_Context* ctx, void* arg) {
  int* depth = static_cast<int*>(arg);
  const uintptr_t pc = _Unwind_GetIP(ctx);
  if (!pc || (*depth)++ > 40) return _URC_END_OF_STACK;
  Dl_info info{};
  WriteStr("  #"); WriteHex(static_cast<uintptr_t>(*depth)); WriteStr(" pc "); WriteHex(pc);
  if (dladdr(reinterpret_cast<void*>(pc), &info) && info.dli_fname) {
    const char* slash = strrchr(info.dli_fname, '/');
    WriteStr(" "); WriteStr(slash ? slash + 1 : info.dli_fname);
    WriteStr("+"); WriteHex(pc - reinterpret_cast<uintptr_t>(info.dli_fbase));
    if (info.dli_sname) { WriteStr(" "); WriteStr(info.dli_sname); }
  }
  WriteStr("\n");
  return _URC_NO_REASON;
}

void CrashHandler(int sig, siginfo_t* info, void* uctx) {
  static volatile sig_atomic_t in_handler = 0;
  if (!in_handler) {
    in_handler = 1;
    WriteStr("MP3Mobile native crash\nsignal ");
    WriteHex(static_cast<uintptr_t>(sig));
    WriteStr("  code "); WriteHex(static_cast<uintptr_t>(info ? info->si_code : 0));
    WriteStr("  fault addr "); WriteHex(reinterpret_cast<uintptr_t>(info ? info->si_addr : nullptr));
    WriteStr("\nbacktrace:\n");
    int depth = 0;
    _Unwind_Backtrace(CrashFrame, &depth);
    if (g_crash_fd >= 0) fsync(g_crash_fd);
  }
  // Hand over to the previous handler (the runtime's guest-memory handler or debuggerd).
  struct sigaction* old = &g_old_actions[sig];
  if (old->sa_flags & SA_SIGINFO) {
    if (old->sa_sigaction) { old->sa_sigaction(sig, info, uctx); return; }
  } else if (old->sa_handler != SIG_DFL && old->sa_handler != SIG_IGN && old->sa_handler) {
    old->sa_handler(sig);
    return;
  }
  signal(sig, SIG_DFL);
  raise(sig);
}

void InstallCrashHandler() {
  struct sigaction sa{};
  sa.sa_sigaction = CrashHandler;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  for (int sig : {SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGTRAP}) {
    sigaction(sig, &sa, &g_old_actions[sig]);
  }
  // SIGSEGV is used by the runtime for guest memory faults; it installs its own handler later and
  // chains to debuggerd for real crashes, so only take it before the runtime starts.
  sigaction(SIGSEGV, &sa, &g_old_actions[SIGSEGV]);
}
}  // namespace

// Live window from the Java SurfaceHolder: the Vulkan presenter re-creates its surface from it
// after the app returns from the background (the old ANativeWindow is gone by then).
extern "C" JNIEXPORT void JNICALL Java_com_catonix_maxpayne3_MP3Activity_nativeCatonixSurface(
    JNIEnv* env, jclass, jobject surface) {
  ANativeWindow* w = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  rex::SetAndroidWindow(w);
  __android_log_print(ANDROID_LOG_INFO, "MP3Mobile", "surface %s (%p)", w ? "ready" : "gone", (void*)w);
  if (w) {
    ANativeWindow_release(w);
    // Nudge the renderer to reconnect to the new window.
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    if (windows && count > 0) {
      SDL_Event ev;
      SDL_zero(ev);
      ev.type = SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;
      ev.window.windowID = SDL_GetWindowID(windows[0]);
      int pw = 0, ph = 0;
      SDL_GetWindowSizeInPixels(windows[0], &pw, &ph);
      ev.window.data1 = pw;
      ev.window.data2 = ph;
      SDL_PushEvent(&ev);
    }
    SDL_free(windows);
  }
}

extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv) {
  RedirectStdio();
  InstallCrashHandler();
  time_t now = time(nullptr);
  printf("MP3Mobile: SDL_main start %s", ctime(&now));
  for (int i = 0; i < argc; ++i) printf("  arg[%d] = %s\n", i, argv[i]);
  // Optional custom Vulkan driver (Mesa Turnip) through libadrenotools. The launcher sets
  // REX_VK_DRIVER_DIR / REX_VK_DRIVER / REX_VK_HOOK_DIR when a driver was imported.
  {
    const char* dir = getenv("REX_VK_DRIVER_DIR");
    const char* name = getenv("REX_VK_DRIVER");
    const char* hooks = getenv("REX_VK_HOOK_DIR");
    if (dir && name && hooks && dir[0] && name[0] && hooks[0]) {
      void* handle = adrenotools_open_libvulkan(RTLD_NOW | RTLD_LOCAL, ADRENOTOOLS_DRIVER_CUSTOM,
                                                dir, hooks, dir, name, nullptr, nullptr);
      __android_log_print(ANDROID_LOG_INFO, "MP3Mobile", "custom Vulkan driver %s%s: %s", dir,
                          name, handle ? "loaded" : "FAILED");
      printf("MP3Mobile: custom Vulkan driver %s -> %s\n", name, handle ? "loaded" : "FAILED (system driver)");
      if (handle) rex::SetAndroidVulkanLoader(handle);
    }
  }
  SDL_SetMainReady();
  const int rc = main(argc, argv);
  printf("MP3Mobile: runtime exited with %d\n", rc);
  return rc;
}
#endif
