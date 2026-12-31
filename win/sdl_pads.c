#include <stdio.h>
#include <string.h>

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "../zlog.h"
#include "sdl_pads.h"

#define MAX_DEVICES 32
#define RUMBLE_MS 1000

static SDL_Gamepad* pads[PAD_COUNT];
static SDL_JoystickID known_ids[MAX_DEVICES];
static int known_count;

static struct {
    SDL_GamepadButton button;
    WORD mask;
} const button_map[] = {
    { SDL_GAMEPAD_BUTTON_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP },
    { SDL_GAMEPAD_BUTTON_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT },
    { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT },
    { SDL_GAMEPAD_BUTTON_START, XINPUT_GAMEPAD_START },
    { SDL_GAMEPAD_BUTTON_BACK, XINPUT_GAMEPAD_BACK },
    { SDL_GAMEPAD_BUTTON_LEFT_STICK, XINPUT_GAMEPAD_LEFT_THUMB },
    { SDL_GAMEPAD_BUTTON_RIGHT_STICK, XINPUT_GAMEPAD_RIGHT_THUMB },
    { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER },
    { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER },
    { SDL_GAMEPAD_BUTTON_SOUTH, XINPUT_GAMEPAD_A },
    { SDL_GAMEPAD_BUTTON_EAST, XINPUT_GAMEPAD_B },
    { SDL_GAMEPAD_BUTTON_WEST, XINPUT_GAMEPAD_X },
    { SDL_GAMEPAD_BUTTON_NORTH, XINPUT_GAMEPAD_Y },
};

static bool MapUnknownJoystick(SDL_JoystickID const id)
{
    char guid[33];
    char mapping[256];

    switch (SDL_GetJoystickTypeForID(id)) {
    case SDL_JOYSTICK_TYPE_UNKNOWN:
    case SDL_JOYSTICK_TYPE_GAMEPAD:
    case SDL_JOYSTICK_TYPE_ARCADE_STICK:
    case SDL_JOYSTICK_TYPE_ARCADE_PAD:
    case SDL_JOYSTICK_TYPE_DANCE_PAD:
        break;
    default:
        return false;
    }
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), guid, sizeof(guid));
    snprintf(mapping, sizeof(mapping),
        "%s,Generic,a:b0,b:b1,x:b2,y:b3,leftshoulder:b4,rightshoulder:b5,"
        "back:b6,start:b7,leftstick:b8,rightstick:b9,leftx:a0,lefty:a1,"
        "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,",
        guid);
    return SDL_SetGamepadMapping(id, mapping);
}

static bool IsOpen(SDL_JoystickID const id)
{
    int i;

    for (i = 0; i < PAD_COUNT; i++) {
        if (pads[i] && SDL_GetGamepadID(pads[i]) == id) {
            return true;
        }
    }
    return false;
}

static void OpenPad(SDL_JoystickID const id)
{
    int i;

    for (i = 0; i < PAD_COUNT; i++) {
        if (pads[i]) {
            continue;
        }
        if (SDL_IsGamepad(id) || MapUnknownJoystick(id)) {
            pads[i] = SDL_OpenGamepad(id);
            if (!pads[i]) {
                zlog_error("Could not open gamepad: %s\n", SDL_GetError());
            } else {
                zlog("Gamepad %d: %s", i, SDL_GetGamepadName(pads[i]));
            }
        }
        return;
    }
}

static void RefreshPads(void)
{
    int count = 0;
    int i;
    SDL_JoystickID* const ids = SDL_GetJoysticks(&count);

    if (!ids) {
        count = 0;
    }
    if (count > MAX_DEVICES) {
        count = MAX_DEVICES;
    }
    if (count != known_count
        || (count > 0 && memcmp(ids, known_ids, (size_t)count * sizeof(*ids)) != 0)) {
        for (i = 0; i < PAD_COUNT; i++) {
            if (pads[i] && !SDL_GamepadConnected(pads[i])) {
                SDL_CloseGamepad(pads[i]);
                pads[i] = NULL;
            }
        }
        for (i = 0; i < count; i++) {
            if (!IsOpen(ids[i])) {
                OpenPad(ids[i]);
            }
            known_ids[i] = ids[i];
        }
        known_count = count;
    }
    SDL_free(ids);
}

bool SDLPadsInit(void)
{
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        zlog_error("Could not initialize SDL gamepads: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetJoystickEventsEnabled(false);
    SDL_SetGamepadEventsEnabled(false);
    return true;
}

void SDLPadsQuit(void)
{
    int i;

    for (i = 0; i < PAD_COUNT; i++) {
        if (pads[i]) {
            SDL_CloseGamepad(pads[i]);
            pads[i] = NULL;
        }
    }
    known_count = 0;
    SDL_Quit();
}

void SDLPadsPoll(XINPUT_STATE states[PAD_COUNT], BOOL connected[PAD_COUNT])
{
    int i;
    size_t b;

    SDL_UpdateGamepads();
    RefreshPads();
    for (i = 0; i < PAD_COUNT; i++) {
        SDL_Gamepad* const pad = pads[i];
        XINPUT_GAMEPAD* const state = &states[i].Gamepad;

        memset(state, 0, sizeof(*state));
        connected[i] = pad && SDL_GamepadConnected(pad);
        if (!connected[i]) {
            continue;
        }
        state->sThumbLX = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        state->sThumbLY = (SHORT)~SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        state->sThumbRX = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX);
        state->sThumbRY = (SHORT)~SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY);
        state->bLeftTrigger = (BYTE)(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >> 7);
        state->bRightTrigger = (BYTE)(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >> 7);
        for (b = 0; b < sizeof(button_map) / sizeof(*button_map); b++) {
            if (SDL_GetGamepadButton(pad, button_map[b].button)) {
                state->wButtons |= button_map[b].mask;
            }
        }
    }
}

void SDLPadsRumble(WORD const left, WORD const right)
{
    if (pads[0]) {
        SDL_RumbleGamepad(pads[0], left, right, RUMBLE_MS);
    }
}
