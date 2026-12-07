// MAX PAYNE 3 MOBILE (CATONIX) - Android entry point.
// SDL's Java SDLActivity loads libmain.so and calls SDL_main(argc, argv). The ReXGlue title app
// defines a plain main() (REX_TITLE_APP in main.cpp), so SDL_main forwards to it.
#if defined(__ANDROID__)
#include <android/log.h>

extern "C" void SDL_SetMainReady(void);
int main(int argc, char** argv);

extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv) {
  __android_log_print(ANDROID_LOG_INFO, "MP3Mobile", "SDL_main: starting Max Payne 3 runtime");
  SDL_SetMainReady();
  const int rc = main(argc, argv);
  __android_log_print(ANDROID_LOG_INFO, "MP3Mobile", "SDL_main: runtime exited with %d", rc);
  return rc;
}
#endif
