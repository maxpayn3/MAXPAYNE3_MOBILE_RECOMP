// MAX PAYNE 3 MOBILE (CATONIX) - native renderer build entry point. ReXGlue 0.10 writes the init header into
// generated_k14/ (an include folder of this build); the SDK provides the SDL entry point (SDL_main on Android).
#include "mp3_init.h"

#include "mp3_app.h"

REX_DEFINE_APP(mp3, Mp3App::Create)
