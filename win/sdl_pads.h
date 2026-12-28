#ifndef SDL_PADS_H
#define SDL_PADS_H

#include <stdbool.h>

#include <windows.h>
#include <xinput.h>

#define PAD_COUNT 4

bool SDLPadsInit(void);
void SDLPadsQuit(void);
void SDLPadsPoll(XINPUT_STATE states[PAD_COUNT], BOOL connected[PAD_COUNT]);
void SDLPadsRumble(WORD left, WORD right);

#endif
