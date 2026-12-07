// mp3 - ReXGlue Recompiled Project

#include <rex/app/title_app.h>

#include "generated/default/mp3_init.h"

class Mp3App : public rex::app::TitleApp {
 public:
  Mp3App() : TitleApp("mp3", kPPCImageConfig) {}
};

REX_TITLE_APP(Mp3App)
