#ifndef PAUSE_H
#define PAUSE_H

#include <gba_types.h>

// PICO-8 style pause menu ("continue" / "reset cart"), opened with START.
// Returns true while the game is paused (the caller then skips the frame).
bool pause_update();
// Copies the menu into VRAM/OAM; call right after VBlankIntrWait while paused.
void pause_present();

#endif
