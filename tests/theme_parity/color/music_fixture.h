#pragma once
#include "../../../modules/ui_shared/src/ui/screens/music/music_state.h"

// The simulator's in-memory service advances a synthetic clock and supplies
// metadata and a generated cover only. No audio device or files are used.
extern "C" void native_preview_music_playing(int);
static void music_fixture()
{
    native_preview_music_playing(1);
}
