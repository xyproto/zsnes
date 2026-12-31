#define DIRECTINPUT_VERSION 0x0800
#define DIRECTSOUND_VERSION 0x0800
#define __STDC_CONSTANT_MACROS
#define COBJMACROS

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include <dinput.h>
#include <dsound.h>
#include <windows.h>
#include <winuser.h>
#include <xinput.h>

#include "../c_init.h"
#include "../c_intrf.h"
#include "../gui/c_gui.h"
#include "../gui/guifuncs.h"
#include "../gui/guimouse.h"
#include "../gui/mouse_scale.h"
#include "../link.h"
#include "../types.h"
#include "../ui.h"
#include "../video/copyvwin.h"
#include "../video/sw_draw.h"
#include "../zlog.h"
#include "../zmovie.h"
#include "c_winintrf.h"
#include "cfg.h"
#include "input.h"
#include "resource.h"
#include "sdl_pads.h"
#include "winlink.h"

#ifdef __OPENGL__
#include "gl_draw.h"
#endif

void zexit(void);
void zexit_error(void);

#ifdef QT_DEBUGGER
#include "../debugger/load.h"
#endif

DWORD Moving = 0;
DWORD SoundBufferSize = 1024 * 18;
DWORD FirstSound = 1;

int SoundEnabled = 1;
int UsePrimaryBuffer = 0;

DWORD FirstActivate = 1;

HANDLE debugWindow = 0;

HWND hMainWindow;
HDC hDC;
HGLRC hRC;
DWORD FullScreen = 0;
DWORD WindowWidth = 256;
DWORD WindowHeight = 224;

LPDIRECTSOUND8 lpDirectSound = NULL;
LPDIRECTSOUNDBUFFER8 lpSoundBuffer = NULL;
LPDIRECTSOUNDBUFFER lpPrimaryBuffer = NULL;
DSBUFFERDESC dsbd;

LPVOID lpvPtr1;
DWORD dwBytes1;
LPVOID lpvPtr2;
DWORD dwBytes2;

LPDIRECTINPUT8 DInput = NULL;
LPDIRECTINPUTDEVICE8 MouseInput = NULL;
LPDIRECTINPUTDEVICE8 KeyboardInput = NULL;
XINPUT_STATE xstate[PAD_COUNT];
BOOL XInputConnected[PAD_COUNT];
#ifdef __SDL_PADS__
static bool sdl_pads_ready;
#endif
XINPUT_VIBRATION vibration = { 0 };

BYTE BitDepth;
BYTE BackColor = 0;
DEVMODE mode;
HWND DebugWindowHandle;

float MouseMinX = 0;
float MouseMaxX = 255;
float MouseMinY = 0;
float MouseMaxY = 223;
float MouseX;
float MouseY;
static float WinMouseMoveX;
static float WinMouseMoveY;
static float GUIMouseMoveFracX;
static float GUIMouseMoveFracY;
BYTE MouseButtonPressed;
BYTE IsActivated = 1;
BYTE PrevRes = 0;

u1 MouseButton;
s4 SurfaceX = 0;
s4 SurfaceY = 0;
RECT BlitArea;
BYTE AltSurface = 0;
RECT rcWindow;
DWORD GBitMask;

HANDLE hLock, hThread;
DWORD dwThreadId, dwThreadParam, semaphore_run;

int SemaphoreMax = 5;
void InitSemaphore(void);
void ShutdownSemaphore(void);
void InitDebugger(void);
void DockDebugger(void);
void Clear2xSaIBuffer(void);
void clear_display(void);
DWORD CurMode = ~0;
extern WORD totlines;
static char dinput8_dll[] = { "dinput8.dll\0" };
static char dinput8_imp[] = { "DirectInput8Create\0" };

static char ddraw_dll[] = { "ddraw.dll\0" };
static char ddraw_imp[] = { "DirectDrawCreateEx\0" };

static char dsound_dll[] = { "dsound.dll\0" };
static char dsound_imp[] = { "DirectSoundCreate8\0" };

static HMODULE hM_ddraw = NULL, hM_dsound = NULL, hM_dinput8 = NULL;

static void EnableDpiAwareness(void)
{
    HMODULE user32 = GetModuleHandle("user32.dll");
    if (user32) {
        typedef BOOL(WINAPI * lpSetProcessDPIAware)(void);
        lpSetProcessDPIAware set_process_dpi_aware;

        set_process_dpi_aware = (lpSetProcessDPIAware)(void (*)(void))GetProcAddress(user32, "SetProcessDPIAware");
        if (set_process_dpi_aware) {
            set_process_dpi_aware();
        }
    }
}

typedef HRESULT(WINAPI* lpDirectInput8Create)(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf,
    LPVOID* ppvOut, LPUNKNOWN punkOuter);
static lpDirectInput8Create pDirectInput8Create;

typedef HRESULT(WINAPI* lpDirectDrawCreateEx)(GUID FAR* lpGuid, LPVOID* lplpDD, REFIID iid,
    IUnknown FAR* pUnkOuter);

lpDirectDrawCreateEx pDirectDrawCreateEx;

typedef HRESULT(WINAPI* lpDirectSoundCreate8)(LPCGUID pcGuidDevice, LPDIRECTSOUND8* ppDS8,
    LPUNKNOWN pUnkOuter);
static lpDirectSoundCreate8 pDirectSoundCreate8;

void FreeDirectX(void)
{
    FreeLibrary(hM_dsound);
    FreeLibrary(hM_ddraw);
    FreeLibrary(hM_dinput8);
    zexit();
}

void DXLoadError(void)
{
    if (MessageBox(NULL,
            "Sorry, you need to install or reinstall DirectX v8.0 or higher\nto use ZSNESW.\nWould you like to go to the DirectX homepage?",
            "Error", MB_ICONINFORMATION | MB_YESNO)
        == IDYES) {
        ShellExecute(NULL, NULL, "http://www.microsoft.com/directx/", NULL, NULL, 0);
    }
    FreeDirectX();
}

void ImportDirectX(void)
{
    hM_dinput8 = LoadLibrary(dinput8_dll);

    if (hM_dinput8 == NULL) {
        DXLoadError();
    }

    pDirectInput8Create = (lpDirectInput8Create)(void (*)(void))GetProcAddress(hM_dinput8, dinput8_imp);

    if (pDirectInput8Create == NULL) {
        char err[256];
        wsprintf(err, "Failed to import %s:%s", dinput8_dll, dinput8_imp);
        MessageBox(NULL, err, "Error", MB_ICONERROR);
        DXLoadError();
    }

    hM_ddraw = LoadLibrary(ddraw_dll);

    if (hM_ddraw == NULL) {
        char err[256];
        wsprintf(err, "Failed to import %s", ddraw_dll);
        MessageBox(NULL, err, "Error", MB_ICONERROR);
        DXLoadError();
    }

    pDirectDrawCreateEx = (lpDirectDrawCreateEx)(void (*)(void))GetProcAddress(hM_ddraw, ddraw_imp);

    if (pDirectDrawCreateEx == NULL) {
        char err[256];
        wsprintf(err, "Failed to import %s:%s", ddraw_dll, ddraw_imp);
        MessageBox(NULL, err, "Error", MB_ICONERROR);
        DXLoadError();
    }

    hM_dsound = LoadLibrary(dsound_dll);

    if (hM_dsound == NULL) {
        char err[256];
        wsprintf(err, "Failed to import %s", dsound_dll);
        MessageBox(NULL, err, "Error", MB_ICONERROR);
        DXLoadError();
    }

    pDirectSoundCreate8 = (lpDirectSoundCreate8)(void (*)(void))GetProcAddress(hM_dsound, dsound_imp);

    if (pDirectSoundCreate8 == NULL) {
        char err[256];
        wsprintf(err, "Failed to import %s:%s", dsound_dll, dsound_imp);
        MessageBox(NULL, err, "Error", MB_ICONERROR);
        DXLoadError();
    }
}

// milliseconds per world update
#define UPDATE_TICKS_GAME (1000.0 / 59.948743718592964824120603015060)
#define UPDATE_TICKS_GAMEPAL (20.0)
#define UPDATE_TICKS_GUI (1000.0 / 36.0)
#define UPDATE_TICKS_UDP (1000.0 / 60.0)

double start, end, freq, update_ticks_pc, start2, end2, update_ticks_pc2;

void ReleaseDirectDraw(void);
void ReleaseDirectSound(void);
void ReleaseDirectInput(void);
int InitDirectDraw(void);
int ReInitSound(void);

void MultiMouseInit(void);
void MultiMouseShutdown(void);
extern BYTE device1, device2;
extern BYTE GUIOn;
extern BYTE GUIOn2;
DWORD InputEn = 0;
void reInitSound(void)
{
    ReInitSound();
}

BOOL InputAcquire(void)
{
    if (device1 && device2 && !GUIOn2) {
        MultiMouseInit();
    } else if (MouseInput && GUIOn2) {
        IDirectInputDevice8_Acquire(MouseInput);
    }
    if (KeyboardInput) {
        IDirectInputDevice8_Acquire(KeyboardInput);
    }
    InputEn = 1;
    return TRUE;
}

BOOL InputDeAcquire(void)
{
    if (KeyboardInput) {
        IDirectInputDevice8_Unacquire(KeyboardInput);
    }

    if (device1 && device2 && !GUIOn2) {
        MultiMouseShutdown();
    } else if (MouseInput) {
        IDirectInputDevice8_Unacquire(MouseInput);
    }
    InputEn = 0;
    return TRUE;
}

extern BYTE EMUPause;
extern int CurKeyPos;
extern int CurKeyReadPos;
extern int KeyBuffer[16];
extern BYTE debugger;

void CheckPriority(void)
{
    if (HighPriority == 1) {
        if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS)) {
            SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
        }
    } else {
        SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
    }
}

void CheckAlwaysOnTop(void)
{
    if (AlwaysOnTop == 1) {
        SetWindowPos(hMainWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    } else {
        SetWindowPos(hMainWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    }
}

static void ActivateMainWindow(void)
{
    HWND const foreground = GetForegroundWindow();
    DWORD const current_thread = GetCurrentThreadId();
    DWORD const foreground_thread = foreground ? GetWindowThreadProcessId(foreground, NULL) : 0;
    BOOL const attached = foreground_thread != 0 && foreground_thread != current_thread
        && AttachThreadInput(current_thread, foreground_thread, TRUE);

    ShowWindow(hMainWindow, SW_SHOW);
    BringWindowToTop(hMainWindow);
    SetForegroundWindow(hMainWindow);
    SetActiveWindow(hMainWindow);
    SetFocus(hMainWindow);

    if (attached) {
        AttachThreadInput(current_thread, foreground_thread, FALSE);
    }
}

void CheckScreenSaver(void)
{
    if (DisableScreenSaver == 1 && IsActivated == 1) {
        SystemParametersInfo(SPI_SETSCREENSAVEACTIVE, FALSE, 0, SPIF_SENDCHANGE);
        SystemParametersInfo(SPI_SETLOWPOWERACTIVE, FALSE, 0, SPIF_SENDCHANGE);
        SystemParametersInfo(SPI_SETPOWEROFFACTIVE, FALSE, 0, SPIF_SENDCHANGE);
    } else {
        SystemParametersInfo(SPI_SETSCREENSAVEACTIVE, TRUE, 0, SPIF_SENDCHANGE);
        SystemParametersInfo(SPI_SETLOWPOWERACTIVE, TRUE, 0, SPIF_SENDCHANGE);
        SystemParametersInfo(SPI_SETPOWEROFFACTIVE, TRUE, 0, SPIF_SENDCHANGE);
    }
}

void MinimizeWindow(void)
{
    ShowWindow(hMainWindow, SW_MINIMIZE);
    IsActivated = 0;
}

BOOL InputRead(void)
{
    static int PrevZ = 0;
    WinMouseMoveX = 0;
    WinMouseMoveY = 0;
    if (MouseInput && InputEn == 1) {
        DIMOUSESTATE dims;
        HRESULT hr;
        hr = IDirectInputDevice8_GetDeviceState(MouseInput, sizeof(DIMOUSESTATE), &dims);

        if (SUCCEEDED(hr)) {
            WinMouseMoveX = (float)dims.lX;
            WinMouseMoveY = (float)dims.lY;

            if (MouseWheel == 1) {
                long zDelta = dims.lZ - PrevZ;
                if (!dims.lZ) {
                    zDelta = 0;
                }
                while (zDelta > 0) {
                    zDelta -= 40;
                    if (!((CurKeyPos + 1 == CurKeyReadPos) || ((CurKeyPos + 1 == 16) && (CurKeyReadPos == 0)))) {
                        KeyBuffer[CurKeyPos] = 72 + 256;
                        CurKeyPos++;
                        if (CurKeyPos == 16) {
                            CurKeyPos = 0;
                        }
                    }
                }
                while (zDelta < 0) {
                    zDelta += 40;
                    if (!((CurKeyPos + 1 == CurKeyReadPos) || ((CurKeyPos + 1 == 16) && (CurKeyReadPos == 0)))) {
                        KeyBuffer[CurKeyPos] = 80 + 256;
                        CurKeyPos++;
                        if (CurKeyPos == 16) {
                            CurKeyPos = 0;
                        }
                    }
                }
                PrevZ = dims.lZ;
            }

            MouseButton = (dims.rgbButtons[0] >> 7) | (dims.rgbButtons[1] >> 6) | (dims.rgbButtons[2] >> 5) | (dims.rgbButtons[3] >> 4);
        } else {
            return FALSE;
        }
    }
    return TRUE;
}

void ExitFunction(void)
{
    // We need to clean up the debug window if it's running

    if (debugWindow) {
        FreeConsole();
    }

    IsActivated = 0;
    CheckScreenSaver();
#ifdef __SDL_PADS__
    if (sdl_pads_ready) {
        sdl_pads_ready = false;
        SDLPadsQuit();
    }
#endif
    ReleaseDirectInput();
    ReleaseDirectSound();
    ReleaseDirectDraw();
    FreeLibrary(hM_dsound);
    FreeLibrary(hM_ddraw);
    FreeLibrary(hM_dinput8);
    DestroyWindow(hMainWindow);
}

BOOL ctrlptr = false;

LRESULT CALLBACK Main_Proc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    static bool shiftpr;
    bool accept;
    int vkeyval = 0;

#ifdef QT_DEBUGGER
    if (debugger_quit) {
        debug_exit(0);
    }
#endif

    switch (uMsg) {
    case WM_KEYDOWN:
        // sent when user presses a key
        if (!((CurKeyPos + 1 == CurKeyReadPos) || ((CurKeyPos + 1 == 16) && (CurKeyReadPos == 0)))) {
            accept = false;

            if (wParam == 16) {
                shiftpr = true;
            } else if (wParam == 17) {
                ctrlptr = true;
            }
            if (((wParam >= 'A') && (wParam <= 'Z')) || ((wParam >= 'a') && (wParam <= 'z')) || (wParam == 27) || (wParam == 32) || (wParam == 8) || (wParam == 13) || (wParam == 9)) {
                accept = true;
                vkeyval = wParam;
            }
            if ((wParam >= '0') && (wParam <= '9')) {
                accept = true;
                vkeyval = wParam;
                if (shiftpr) {
                    switch (wParam) {
                    case '1':
                        vkeyval = '!';
                        break;
                    case '2':
                        vkeyval = '@';
                        break;
                    case '3':
                        vkeyval = '#';
                        break;
                    case '4':
                        vkeyval = '$';
                        break;
                    case '5':
                        vkeyval = '%';
                        break;
                    case '6':
                        vkeyval = '^';
                        break;
                    case '7':
                        vkeyval = '&';
                        break;
                    case '8':
                        vkeyval = '*';
                        break;
                    case '9':
                        vkeyval = '(';
                        break;
                    case '0':
                        vkeyval = ')';
                        break;
                    }
                }
            }
            if ((wParam >= VK_NUMPAD0) && (wParam <= VK_NUMPAD9)) {
                accept = true;
                vkeyval = wParam - VK_NUMPAD0 + '0';
            }
            if (!shiftpr) {
                switch (wParam) {
                case 189:
                    vkeyval = '-';
                    accept = true;
                    break;
                case 187:
                    vkeyval = '=';
                    accept = true;
                    break;
                case 219:
                    vkeyval = '[';
                    accept = true;
                    break;
                case 221:
                    vkeyval = ']';
                    accept = true;
                    break;
                case 186:
                    vkeyval = ';';
                    accept = true;
                    break;
                case 222:
                    vkeyval = 39;
                    accept = true;
                    break;
                case 188:
                    vkeyval = ',';
                    accept = true;
                    break;
                case 190:
                    vkeyval = '.';
                    accept = true;
                    break;
                case 191:
                    vkeyval = '/';
                    accept = true;
                    break;
                case 192:
                    vkeyval = '`';
                    accept = true;
                    break;
                case 220:
                    vkeyval = 92;
                    accept = true;
                    break;
                }
            } else {
                switch (wParam) {
                case 189:
                    vkeyval = '_';
                    accept = true;
                    break;
                case 187:
                    vkeyval = '+';
                    accept = true;
                    break;
                case 219:
                    vkeyval = '{';
                    accept = true;
                    break;
                case 221:
                    vkeyval = '}';
                    accept = true;
                    break;
                case 186:
                    vkeyval = ':';
                    accept = true;
                    break;
                case 222:
                    vkeyval = '"';
                    accept = true;
                    break;
                case 188:
                    vkeyval = '<';
                    accept = true;
                    break;
                case 190:
                    vkeyval = '>';
                    accept = true;
                    break;
                case 191:
                    vkeyval = '?';
                    accept = true;
                    break;
                case 192:
                    vkeyval = '~';
                    accept = true;
                    break;
                case 220:
                    vkeyval = '|';
                    accept = true;
                    break;
                }
            }
            switch (wParam) {
            case 33:
                vkeyval = 256 + 73;
                accept = true;
                break;
            case 38:
                vkeyval = 256 + 72;
                accept = true;
                break;
            case 36:
                vkeyval = 256 + 71;
                accept = true;
                break;
            case 39:
                vkeyval = 256 + 77;
                accept = true;
                break;
            case 12:
                vkeyval = 256 + 76;
                accept = true;
                break;
            case 37:
                vkeyval = 256 + 75;
                accept = true;
                break;
            case 34:
                vkeyval = 256 + 81;
                accept = true;
                break;
            case 40:
                vkeyval = 256 + 80;
                accept = true;
                break;
            case 35:
                vkeyval = 256 + 79;
                accept = true;
                break;
            case 107:
                vkeyval = '+';
                accept = true;
                break;
            case 109:
                vkeyval = '-';
                accept = true;
                break;
            case 106:
                vkeyval = '*';
                accept = true;
                break;
            case 111:
                vkeyval = '/';
                accept = true;
                break;
            case 110:
                vkeyval = '.';
                accept = true;
                break;
            }
            /* Printable characters come from WM_CHAR, which honours the
               keyboard layout; the mapping above assumes US-QWERTY, so drop its
               printable results and keep only the control keys (Esc, backspace,
               tab, enter) and the 256+ navigation codes. */
            if (accept && vkeyval >= 0x20 && vkeyval <= 0x7E) {
                accept = false;
            }
            if (accept) {
                KeyBuffer[CurKeyPos] = vkeyval;
                CurKeyPos++;
                if (CurKeyPos == 16) {
                    CurKeyPos = 0;
                }
            }
        }
        break;
    case WM_CHAR: {
        /* The character the layout produced, so a non-US layout types the right
           symbol. The menus store text as UTF-8: ASCII goes in as one byte and a
           Latin-1 byte (wParam is the ANSI code page, CP1252 on a Western
           install) becomes its two UTF-8 bytes. */
        unsigned char utf8[2];
        int n = 0;
        int i;

        if (wParam >= 0x20 && wParam <= 0x7E) {
            utf8[n++] = (unsigned char)wParam;
        } else if (wParam >= 0xA0 && wParam <= 0xFF) {
            utf8[n++] = (unsigned char)(0xC0 | (wParam >> 6));
            utf8[n++] = (unsigned char)(0x80 | (wParam & 0x3F));
        }
        for (i = 0; i < n; i++) {
            if ((CurKeyPos + 1 == CurKeyReadPos) || ((CurKeyPos + 1 == 16) && (CurKeyReadPos == 0))) {
                break;
            }
            KeyBuffer[CurKeyPos] = utf8[i];
            CurKeyPos++;
            if (CurKeyPos == 16) {
                CurKeyPos = 0;
            }
        }
        break;
    }
    case WM_KEYUP:
        // sent when user releases a key
        if (wParam == 16) {
            shiftpr = false;
        } else if (wParam == 17) {
            ctrlptr = false;
        }
        break;
    case WM_MOUSEMOVE:
        if (MouseInput && GUIOn2) {
            IDirectInputDevice8_Acquire(MouseInput);
        }
        break;
    case WM_MOVE:
        break;
    case WM_PAINT:
        ValidateRect(hWnd, NULL);
        break;
    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE) {
            IsActivated = 1;
            if (debugger) {
                if (!IsWindowVisible(DebugWindowHandle))
                    ShowWindow(DebugWindowHandle, SW_SHOW);
            }

            if (FirstActivate == 0) {
                initwinvideo();
            }
            if (PauseFocusChange && !MovieProcessing) {
                EMUPause = 0;
            }
            InputAcquire();

            if (FirstActivate == 1) {
                FirstActivate = 0;
            }
            if (FullScreen == 1) {
                Clear2xSaIBuffer();
            }
            CheckPriority();
            CheckScreenSaver();
            SetForegroundWindow(hMainWindow);
        }
        if (LOWORD(wParam) == WA_INACTIVE) {
            IsActivated = 0;
            if (PauseFocusChange) {
                EMUPause = 1;
            }
            InputDeAcquire();
            if (GUIOn || GUIOn2 || EMUPause) {
                SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
            }
            CheckScreenSaver();
        }
        break;
    case WM_SETFOCUS:
        if (FullScreen == 0) {
            ShowWindow(hMainWindow, SW_SHOWNORMAL);
        }
        CheckPriority();
        CheckScreenSaver();
        InputAcquire();
        break;
    case WM_KILLFOCUS:
        InputDeAcquire();
        IsActivated = 0;
        if (GUIOn || GUIOn2 || EMUPause) {
            SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
        }
        CheckScreenSaver();
        break;
    case WM_DESTROY:
        break;
    case WM_CLOSE:
        break;
    }
    return DefWindowProc(hWnd, uMsg, wParam, lParam);
    ;
}

static int RegisterWinClass(HINSTANCE const hInst)
{
    EnableDpiAwareness();

    if (AllowMultipleInst == 0) {
        HWND hFindWindow;
        hFindWindow = FindWindow("ZSNES", NULL);

        if (hFindWindow != NULL) {
            ShowWindow(hFindWindow, SW_SHOWNORMAL);
            SetForegroundWindow(hFindWindow);
            DosExit();
        }
    }

    WNDCLASS wcl;

    wcl.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW | CS_NOCLOSE;
    wcl.cbClsExtra = 0;
    wcl.cbWndExtra = 0;
    wcl.hIcon = LoadIcon(hInst, MAKEINTRESOURCE(IDI_ICON1));
    wcl.hCursor = NULL;
    wcl.hInstance = hInst;
    wcl.lpfnWndProc = (WNDPROC)Main_Proc;
    wcl.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wcl.lpszMenuName = NULL;
    wcl.lpszClassName = "ZSNES";

    if (RegisterClass(&wcl) == 0) {
        return FALSE;
    }

    return TRUE;
}

BYTE PrevStereoSound;
DWORD PrevSoundQuality;
extern unsigned int SoundOutputRate; /* initdata.c */

BOOL InitSound(void)
{
    WAVEFORMATEX wfx;
    DSBCAPS dsbcaps;

    SoundEnabled = 0;

    if (soundon == 0) {
        return FALSE;
    }

    PrevSoundQuality = SoundQuality;
    PrevStereoSound = StereoSound;

    if (DS_OK == pDirectSoundCreate8(NULL, &lpDirectSound, NULL)) {
        IDirectSound8_Initialize(lpDirectSound, NULL);

        if (PrimaryBuffer) {
            if (DS_OK != IDirectSound8_SetCooperativeLevel(lpDirectSound, hMainWindow, DSSCL_WRITEPRIMARY)) {
                if (DS_OK != IDirectSound8_SetCooperativeLevel(lpDirectSound, hMainWindow, DSSCL_EXCLUSIVE)) {
                    return FALSE;
                }
            } else {
                UsePrimaryBuffer = 1;
            }
        } else {
            if (DS_OK != IDirectSound8_SetCooperativeLevel(lpDirectSound, hMainWindow, DSSCL_NORMAL)) {
                if (DS_OK != IDirectSound8_SetCooperativeLevel(lpDirectSound, hMainWindow, DSSCL_EXCLUSIVE)) {
                    return FALSE;
                }
            } else {
                UsePrimaryBuffer = 0;
            }
        }
    } else {
        return FALSE;
    }

    wfx.wFormatTag = WAVE_FORMAT_PCM;

    switch (SoundQuality) {
    case 0:
        wfx.nSamplesPerSec = 8000;
        SoundBufferSize = 1024 * 2;
        break;
    case 1:
        wfx.nSamplesPerSec = 11025;
        SoundBufferSize = 1024 * 2;
        break;
    case 2:
        wfx.nSamplesPerSec = 22050;
        SoundBufferSize = 1024 * 4;
        break;
    case 3:
        wfx.nSamplesPerSec = 44100;
        SoundBufferSize = 1024 * 8;
        break;
    case 4:
        wfx.nSamplesPerSec = 16000;
        SoundBufferSize = 1024 * 4;
        break;
    case 5:
        wfx.nSamplesPerSec = 32000;
        SoundBufferSize = 1024 * 8;
        break;
    case 6:
        wfx.nSamplesPerSec = 48000;
        SoundBufferSize = 1024 * 8;
        break;
    default:
        wfx.nSamplesPerSec = 11025;
        SoundBufferSize = 1024 * 2;
    }

    /* DirectSound is handed the rate outright rather than resampling for us,
       so the mixer has to render at it instead of at the DSP's own
       (initdata.c, cpu/c_dspproc.c). */
    SoundOutputRate = wfx.nSamplesPerSec;

    if (StereoSound == 1) {
        wfx.nChannels = 2;
        wfx.nBlockAlign = 4;
        SoundBufferSize *= 2;
    } else {
        wfx.nChannels = 1;
        wfx.nBlockAlign = 2;
    }

    wfx.wBitsPerSample = 16;
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
    wfx.cbSize = 0;

    memset(&dsbd, 0, sizeof(DSBUFFERDESC));
    dsbd.dwSize = sizeof(DSBUFFERDESC);
    dsbd.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_STICKYFOCUS;
    if (UsePrimaryBuffer) {
        dsbd.dwFlags |= DSBCAPS_PRIMARYBUFFER;
    }
    dsbd.dwBufferBytes = UsePrimaryBuffer ? 0 : SoundBufferSize;
    dsbd.lpwfxFormat = UsePrimaryBuffer ? NULL : &wfx;

    if (DS_OK == IDirectSound8_CreateSoundBuffer(lpDirectSound, &dsbd, &lpPrimaryBuffer, NULL)) {
        if (!UsePrimaryBuffer) {
            if (DS_OK == IDirectSoundBuffer_QueryInterface(lpPrimaryBuffer, &IID_IDirectSoundBuffer8, (LPVOID*)&lpSoundBuffer)) {
                if (DS_OK != IDirectSoundBuffer8_Play(lpSoundBuffer, 0, 0, DSBPLAY_LOOPING)) {
                    return FALSE;
                }
            } else {
                return FALSE;
            }
        } else {
            IDirectSoundBuffer_SetFormat(lpPrimaryBuffer, &wfx);
            dsbcaps.dwSize = sizeof(DSBCAPS);
            IDirectSoundBuffer_GetCaps(lpPrimaryBuffer, &dsbcaps);
            SoundBufferSize = dsbcaps.dwBufferBytes;

            if (DS_OK != IDirectSoundBuffer_Play(lpPrimaryBuffer, 0, 0, DSBPLAY_LOOPING)) {
                return FALSE;
            }
        }

        SoundEnabled = 1;
        FirstSound = 0;
        zlog("Audio: DirectSound, %d Hz", (int)wfx.nSamplesPerSec);
        return TRUE;
    } else {
        return FALSE;
    }
}

BOOL ReInitSound(void)
{
    WAVEFORMATEX wfx;
    DSBCAPS dsbcaps;

    if (lpSoundBuffer) {
        IDirectSoundBuffer8_Stop(lpSoundBuffer);
        IDirectSoundBuffer8_Release(lpSoundBuffer);
        lpSoundBuffer = NULL;
    }

    if (lpPrimaryBuffer) {
        IDirectSoundBuffer_Stop(lpPrimaryBuffer);
        IDirectSoundBuffer_Release(lpPrimaryBuffer);
        lpPrimaryBuffer = NULL;
    }

    if (soundon == 0) {
        SoundEnabled = 0;
        ReleaseDirectSound();
        return FALSE;
    } else if (SoundEnabled == 0) {
        return InitSound();
    }

    SoundEnabled = 0;

    PrevSoundQuality = SoundQuality;
    PrevStereoSound = StereoSound;

    wfx.wFormatTag = WAVE_FORMAT_PCM;

    switch (SoundQuality) {
    case 0:
        wfx.nSamplesPerSec = 8000;
        SoundBufferSize = 1024 * 2;
        break;
    case 1:
        wfx.nSamplesPerSec = 11025;
        SoundBufferSize = 1024 * 2;
        break;
    case 2:
        wfx.nSamplesPerSec = 22050;
        SoundBufferSize = 1024 * 4;
        break;
    case 3:
        wfx.nSamplesPerSec = 44100;
        SoundBufferSize = 1024 * 8;
        break;
    case 4:
        wfx.nSamplesPerSec = 16000;
        SoundBufferSize = 1024 * 4;
        break;
    case 5:
        wfx.nSamplesPerSec = 32000;
        SoundBufferSize = 1024 * 8;
        break;
    case 6:
        wfx.nSamplesPerSec = 48000;
        SoundBufferSize = 1024 * 8;
        break;
    default:
        wfx.nSamplesPerSec = 11025;
        SoundBufferSize = 1024 * 2;
    }

    /* DirectSound is handed the rate outright rather than resampling for us,
       so the mixer has to render at it instead of at the DSP's own
       (initdata.c, cpu/c_dspproc.c). */
    SoundOutputRate = wfx.nSamplesPerSec;

    if (StereoSound == 1) {
        wfx.nChannels = 2;
        wfx.nBlockAlign = 4;
        SoundBufferSize *= 2;
    } else {
        wfx.nChannels = 1;
        wfx.nBlockAlign = 2;
    }

    wfx.wBitsPerSample = 16;
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
    wfx.cbSize = 0;

    memset(&dsbd, 0, sizeof(DSBUFFERDESC));
    dsbd.dwSize = sizeof(DSBUFFERDESC);
    dsbd.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_STICKYFOCUS;
    if (UsePrimaryBuffer) {
        dsbd.dwFlags |= DSBCAPS_PRIMARYBUFFER;
    }
    dsbd.dwBufferBytes = UsePrimaryBuffer ? 0 : SoundBufferSize;
    dsbd.lpwfxFormat = UsePrimaryBuffer ? NULL : &wfx;

    if (DS_OK == IDirectSound8_CreateSoundBuffer(lpDirectSound, &dsbd, &lpPrimaryBuffer, NULL)) {
        if (!UsePrimaryBuffer) {
            if (DS_OK == IDirectSoundBuffer_QueryInterface(lpPrimaryBuffer, &IID_IDirectSoundBuffer8, (LPVOID*)&lpSoundBuffer)) {
                if (DS_OK != IDirectSoundBuffer8_Play(lpSoundBuffer, 0, 0, DSBPLAY_LOOPING)) {
                    return FALSE;
                }
            } else {
                return FALSE;
            }
        } else {
            IDirectSoundBuffer_SetFormat(lpPrimaryBuffer, &wfx);
            dsbcaps.dwSize = sizeof(DSBCAPS);
            IDirectSoundBuffer_GetCaps(lpPrimaryBuffer, &dsbcaps);
            SoundBufferSize = dsbcaps.dwBufferBytes;

            if (DS_OK != IDirectSoundBuffer_Play(lpPrimaryBuffer, 0, 0, DSBPLAY_LOOPING)) {
                return FALSE;
            }
        }

        SoundEnabled = 1;
        FirstSound = 0;
        zlog("Audio: DirectSound, %d Hz", (int)wfx.nSamplesPerSec);
        return TRUE;
    } else {
        return FALSE;
    }
}

void ReleaseDirectInput(void)
{
    if (MouseInput) {
        IDirectInputDevice8_Release(MouseInput);
        MouseInput = NULL;
    }

    if (KeyboardInput) {
        IDirectInputDevice8_Release(KeyboardInput);
        KeyboardInput = NULL;
    }

    if (DInput) {
        IDirectInput8_Release(DInput);
        DInput = NULL;
    }
}

void ReleaseDirectSound(void)
{
    if (lpSoundBuffer) {
        IDirectSoundBuffer8_Release(lpSoundBuffer);
        lpSoundBuffer = NULL;
    }

    if (lpPrimaryBuffer) {
        IDirectSoundBuffer_Release(lpPrimaryBuffer);
        lpPrimaryBuffer = NULL;
    }

    if (lpDirectSound) {
        IDirectSound8_Release(lpDirectSound);
        lpDirectSound = NULL;
    }
}

void DInputError(void)
{
    char message1[256];

    sprintf(message1,
        "Error initializing DirectInput\nYou may need to install DirectX 8.0a or higher located at www.microsoft.com/directx%c",
        0);
    MessageBox(NULL, message1, "DirectInput Error", MB_ICONERROR);
}

static void PollPads(void)
{
    int i;

#ifdef __SDL_PADS__
    if (sdl_pads_ready) {
        SDLPadsPoll(xstate, XInputConnected);
        return;
    }
#endif
    for (i = 0; i < PAD_COUNT; i++) {
        XInputConnected[i] = XInputGetState(i, &xstate[i]) == ERROR_SUCCESS;
    }
}

static void SetPadRumble(WORD const left, WORD const right)
{
    vibration.wLeftMotorSpeed = left;
    vibration.wRightMotorSpeed = right;
#ifdef __SDL_PADS__
    if (sdl_pads_ready) {
        SDLPadsRumble(left, right);
        return;
    }
#endif
    XInputSetState(0, &vibration);
}

static bool InitInput(HINSTANCE const hInst)
{
    char message1[256];
    HRESULT hr;

    if (FAILED(hr = pDirectInput8Create(hInst, DIRECTINPUT_VERSION, &IID_IDirectInput8A, (void**)&DInput,
                   NULL))) {
        sprintf(message1,
            "Error initializing DirectInput\nYou may need to install DirectX 8.0a or higher located at www.microsoft.com/directx%c",
            0);
        MessageBox(NULL, message1, "DirectInput Error", MB_ICONERROR);

        switch (hr) {
        case DIERR_BETADIRECTINPUTVERSION:
            sprintf(message1, "Beta %X\n", (unsigned int)hr);
            MessageBox(NULL, message1, "Init", MB_ICONERROR);
            break;
        case DIERR_INVALIDPARAM:
            sprintf(message1, "Invalid %X\n", (unsigned int)hr);
            MessageBox(NULL, message1, "Init", MB_ICONERROR);
            break;
        case DIERR_OLDDIRECTINPUTVERSION:
            sprintf(message1, "OLDDIRECTINPUTVERSION %X\n", (unsigned int)hr);
            MessageBox(NULL, message1, "Init", MB_ICONERROR);
            break;
        case DIERR_OUTOFMEMORY:
            sprintf(message1, "OUTOFMEMORY %X\n", (unsigned int)hr);
            MessageBox(NULL, message1, "Init", MB_ICONERROR);
            break;
        default:
            sprintf(message1, "UNKNOWN %X\n", (unsigned int)hr);
            MessageBox(NULL, message1, "Init", MB_ICONERROR);
            break;
        }
        return FALSE;
    }

    hr = IDirectInput8_CreateDevice(DInput, &GUID_SysKeyboard, &KeyboardInput, NULL);
    if (FAILED(hr)) {
        DInputError();
        return FALSE;
    }

    hr = IDirectInputDevice8_SetDataFormat(KeyboardInput, &c_dfDIKeyboard);
    if (FAILED(hr)) {
        DInputError();
        return FALSE;
    }

    hr = IDirectInputDevice8_SetCooperativeLevel(KeyboardInput, hMainWindow, DISCL_NONEXCLUSIVE | DISCL_FOREGROUND);

    hr = IDirectInput8_CreateDevice(DInput, &GUID_SysMouse, &MouseInput, NULL);
    if (FAILED(hr)) {
        DInputError();
        return FALSE;
    }

    hr = IDirectInputDevice8_SetDataFormat(MouseInput, &c_dfDIMouse);
    if (FAILED(hr)) {
        DInputError();
        return FALSE;
    }

    hr = IDirectInputDevice8_SetCooperativeLevel(MouseInput, hMainWindow, DISCL_EXCLUSIVE | DISCL_FOREGROUND);
    if (FAILED(hr)) {
        DInputError();
        return FALSE;
    }

#ifdef __SDL_PADS__
    sdl_pads_ready = SDLPadsInit();
#endif
    PollPads();

    InputAcquire();

    return TRUE;
}

// BYTE changeRes = 1;
extern unsigned char* BitConv32Ptr; /* ui.c */
extern unsigned char* RGBtoYUVPtr; /* ui.c */
extern unsigned short resolutn;
extern BYTE hqFilterlevel;
BYTE changeRes = 1;

DWORD FirstVid = 1;
DWORD FirstFull = 1;
DWORD SMode = 0;
DWORD NTSCMode = 0;
DWORD prevHQMode = ~0;
DWORD prevNTSCMode = 0;
DWORD prevScanlines = ~0;

DWORD LockSurface(void);
void UnlockSurface(void);
void clear_ddraw(void);

// The big extern
char CheckOGLMode(void);
BYTE* SurfBuf;
DWORD DMode = 0;
DWORD DSMode = 0;
WORD Refresh = 0;

short Buffer[1800 * 2];

int X, Y;
u4 pitch;
MSG msg;
int count, x, count2;
HRESULT hr;
int i;
short* Sound;
DWORD CurrentPos;
DWORD WritePos;
DWORD T60HZEnabled = 0;
u1 T36HZEnabled = 0;

DWORD WINAPI SemaphoreThread(LPVOID lpParam)
{
    while (semaphore_run) {
        if (T60HZEnabled) {
            ReleaseSemaphore(hLock, 1, NULL);
            Sleep(1);
        } else {
            Sleep(20);
        }
    }
    return 0;
}

void InitSemaphore(void)
{
    if (!hLock) {
        hLock = CreateSemaphore(NULL, 1, SemaphoreMax, NULL);

        semaphore_run = 1;

        hThread = CreateThread(NULL, 0, SemaphoreThread, &dwThreadParam, 0, &dwThreadId);
    }
}

void ShutdownSemaphore(void)
{
    if (hLock) {
        semaphore_run = 0;

        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);

        CloseHandle(hLock);

        hLock = NULL;
    }
}

extern unsigned char pressed[256 + 128 + 64] ASM_ALIGNED(2); /* cpu/execute.h */
extern unsigned char romispal;

void Start60HZ(void)
{
    update_ticks_pc2 = UPDATE_TICKS_UDP * freq / 1000.0;

    if (romispal == 1) {
        update_ticks_pc = UPDATE_TICKS_GAMEPAL * freq / 1000.0;
    } else {
        update_ticks_pc = UPDATE_TICKS_GAME * freq / 1000.0;
    }

    QueryPerformanceCounter((LARGE_INTEGER*)&start);
    QueryPerformanceCounter((LARGE_INTEGER*)&start2);

    T36HZEnabled = 0;
    T60HZEnabled = 1;

    InitSemaphore();

    if (device1 && device2) {
        IDirectInputDevice8_Unacquire(MouseInput);
        MultiMouseInit();
    }

    // if (!device1 && !device2) IDirectInputDevice8_Unacquire(MouseInput);
}

void Stop60HZ(void)
{
    T60HZEnabled = 0;

    if (device1 && device2) {
        MultiMouseShutdown();
    }

    IDirectInputDevice8_Acquire(MouseInput);

    ShutdownSemaphore();
}

void Start36HZ(void)
{
    update_ticks_pc2 = UPDATE_TICKS_UDP * freq / 1000.0;
    update_ticks_pc = UPDATE_TICKS_GUI * freq / 1000.0;

    QueryPerformanceCounter((LARGE_INTEGER*)&start);
    QueryPerformanceCounter((LARGE_INTEGER*)&start2);

    T60HZEnabled = 0;
    T36HZEnabled = 1;
}

void Stop36HZ(void)
{
    T36HZEnabled = 0;
}

char WinMessage[256];

char WinName[] = { "ZSNESW\0" };
void NTSCFilterInit(void);
void NTSCFilterDraw(int SurfaceX, int SurfaceY, int pitch, unsigned char* buffer);

void SetHiresOpt(void)
{
    if (CustomResX >= 512 && CustomResY >= 448) {
        GUIM7VID[cvidmode] = 1;
    } else {
        GUIM7VID[cvidmode] = 0;
    }
}

void KeepTVRatio(void)
{
    int ratiox = WindowWidth * 3;
    int ratioy = WindowHeight * 4;

    int marginchange;
    int marginmod;

    if (ratiox < ratioy) {
        marginchange = (WindowHeight - (ratiox / 4)) / 2;
        marginmod = (WindowHeight - (ratiox / 4)) % 2;
        rcWindow.top += marginchange;
        rcWindow.bottom -= (marginchange + marginmod);
    } else if (ratiox > ratioy) {
        marginchange = (WindowWidth - (ratioy / 3)) / 2;
        marginmod = (WindowWidth - (ratioy / 3)) % 2;
        rcWindow.left += marginchange;
        rcWindow.right -= (marginchange + marginmod);
    }
}

char CheckTVRatioReq(void)
{
    return (GUIKEEP43[cvidmode] && Keep4_3Ratio);
}

WINDOWPLACEMENT wndpl;
RECT rc1;
DWORD newmode = 0;

// DirectDraw fullscreen covers the monitor at its current mode instead of
// switching to an exclusive 16-bit mode, which modern drivers may not provide.
char BorderlessFullScreen(void)
{
    return FullScreen == 1 && !CheckOGLMode();
}

void MoveMainWindow(void)
{
    if (BorderlessFullScreen()) {
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfo(MonitorFromWindow(hMainWindow, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            RECT const* const r = &mi.rcMonitor;
            MoveWindow(hMainWindow, r->left, r->top, r->right - r->left, r->bottom - r->top, TRUE);
            return;
        }
    }
    MoveWindow(hMainWindow, X, Y, WindowWidth, WindowHeight, TRUE);
}

void initwinvideo(void)
{
    DWORD HQMode = 0;
    newmode = 0;

    if (FirstActivate && NTSCFilter) {
        NTSCFilterInit();
    }

    if (cvidmode == 37 || cvidmode == 38 || cvidmode == 41) {
        SetHiresOpt();
    }

    if (hqFilter != 0) {
        if ((GUIHQ2X[cvidmode] != 0) && (hqFilterlevel == 2)) {
            HQMode = 2;
        }
        if ((GUIHQ3X[cvidmode] != 0) && (hqFilterlevel == 3)) {
            HQMode = 3;
        }
        if ((GUIHQ4X[cvidmode] != 0) && (hqFilterlevel == 4)) {
            HQMode = 4;
        }
    }

    if ((CurMode != cvidmode) || (prevHQMode != HQMode) || (prevNTSCMode != NTSCFilter) || (changeRes)) {
        CurMode = cvidmode;
        prevHQMode = HQMode;
        prevNTSCMode = NTSCFilter;
        changeRes = 0;
        newmode = 1;
        SurfaceX = 256;
        SurfaceY = 240;
        X = 0;
        Y = 0;
        FullScreen = GUIWFVID[cvidmode];
        DMode = GUIDSIZE[cvidmode];
        SMode = GUISMODE[cvidmode];
        DSMode = GUIDSMODE[cvidmode];
        NTSCMode = GUINTVID[cvidmode];

        switch (cvidmode) {
        case 0:
            WindowWidth = 256;
            WindowHeight = 224;
            break;
        case 1:
            WindowWidth = 640;
            WindowHeight = 480;
            break;
        case 2:
        case 3:
        case 43:
            WindowWidth = 512;
            WindowHeight = 448;
            break;
        case 4:
        case 5:
        case 6:
        case 7:
        case 8:
        case 44:
        case 45:
            WindowWidth = 640;
            WindowHeight = 480;
            break;
        case 9:
        case 10:
        case 46:
            WindowWidth = 768;
            WindowHeight = 672;
            break;
        case 11:
        case 12:
        case 13:
        case 14:
        case 15:
        case 47:
        case 48:
            WindowWidth = 800;
            WindowHeight = 600;
            break;
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
        case 49:
        case 50:
            WindowWidth = 1024;
            WindowHeight = 768;
            break;
        case 21:
        case 22:
        case 51:
            WindowWidth = 1024;
            WindowHeight = 896;
            break;
        case 23:
        case 24:
        case 25:
        case 26:
        case 27:
        case 52:
        case 53:
            WindowWidth = 1280;
            WindowHeight = 960;
            break;
        case 28:
        case 29:
        case 30:
        case 31:
        case 32:
        case 54:
        case 55:
            WindowWidth = 1280;
            WindowHeight = 1024;
            break;
        case 33:
        case 34:
        case 35:
        case 36:
        case 37:
        case 56:
        case 57:
            WindowWidth = 1600;
            WindowHeight = 1200;
            break;
        case 38:
        case 39:
        case 40:
        case 41:
        case 42:
        case 58:
        case 59:
            WindowWidth = CustomResX;
            WindowHeight = CustomResY;
            break;
        default:
            WindowWidth = 256;
            WindowHeight = 224;
            break;
        }

        if (DMode == 1) {
            if ((DSMode == 1) || (FullScreen == 0)) {
                SurfaceX = 512;
            } else {
                SurfaceX = 640;
            }

            SurfaceY = 480;

            if (NTSCMode && NTSCFilter) {
                SurfaceX = 602;
                SurfaceY = 446;
            }
        } else {
            if ((SMode == 0) && (FullScreen == 1)) {
                SurfaceX = 320;
            } else {
                SurfaceX = 256;
            }
            SurfaceY = 240;
        }

        switch (HQMode) {
        case 2:
            SurfaceX = 512;
            SurfaceY = 480;
            break;
        case 3:
            SurfaceX = 768;
            SurfaceY = 720;
            break;
        case 4:
            SurfaceX = 1024;
            SurfaceY = 960;
            break;
        }

        BlitArea.top = 0;
        BlitArea.left = 0;
        BlitArea.right = SurfaceX;

        if (PrevRes == 0) {
            PrevRes = resolutn;
        }
        zlog("Video mode %u: %dx%d%s, surface %dx%d, vsync %s, triple buffering %s, %s", (unsigned)cvidmode,
            (int)WindowWidth, (int)WindowHeight, FullScreen ? " fullscreen" : "", (int)SurfaceX, (int)SurfaceY,
            vsyncon ? "on" : "off", TripleBufferWin ? "on" : "off", CheckOGLMode() ? "OpenGL" : "DirectDraw");
    }

    if (((PrevStereoSound != StereoSound) || (PrevSoundQuality != SoundQuality)) && FirstSound != 1) {
        ReInitSound();
    }

    if (!FirstVid) {
        /*
      if (X<0)X=0;
      if (X>(int)(GetSystemMetrics(SM_CXSCREEN) - WindowWidth)) X=(GetSystemMetrics(SM_CXSCREEN) - WindowWidth);
      if (Y<0)Y=0;
      if (Y>(int)(GetSystemMetrics(SM_CYSCREEN) - WindowHeight)) Y=(GetSystemMetrics(SM_CYSCREEN) - WindowHeight);
      */

        if (FullScreen == 1) {
            X = 0;
            Y = 0;
        }

        if (FullScreen == 0 && newmode == 1) {
            X = MainWindowX;
            Y = MainWindowY;
        } else if (FullScreen == 0) {
            MainWindowX = X;
            MainWindowY = Y;
        }

        MoveMainWindow();

        wndpl.length = sizeof(wndpl);
        GetWindowPlacement(hMainWindow, &wndpl);
        SetRect(&rc1, 0, 0, WindowWidth, WindowHeight);

        AdjustWindowRectEx(&rc1, GetWindowLong(hMainWindow, GWL_STYLE), GetMenu(hMainWindow) != NULL,
            GetWindowLong(hMainWindow, GWL_EXSTYLE));

        GetClientRect(hMainWindow, &rcWindow);
        ClientToScreen(hMainWindow, (LPPOINT)&rcWindow);
        ClientToScreen(hMainWindow, (LPPOINT)&rcWindow + 1);

        if (debugger)
            DockDebugger();

    } else {
        atexit(ExitFunction);

        if (!QueryPerformanceFrequency((LARGE_INTEGER*)&freq)) {
            return;
        }

        HINSTANCE const hInst = GetModuleHandle(0);
        if (!RegisterWinClass(hInst)) {
            zexit_error();
        }
        X = (GetSystemMetrics(SM_CXSCREEN) - WindowWidth) / 2;
        Y = (GetSystemMetrics(SM_CYSCREEN) - WindowHeight) / 2;

        if (FullScreen == 1) {
            X = 0;
            Y = 0;
        }

        if (hMainWindow) {
            CloseWindow(hMainWindow);
        }

        if (SaveMainWindowPos == 1 && MainWindowX != -1 && FullScreen == 0) {
            X = MainWindowX;
            Y = MainWindowY;
        }

        hMainWindow = CreateWindow("ZSNES", WinName, WS_VISIBLE | WS_POPUP, X, Y,
            // WS_OVERLAPPED "ZSNES"
            WindowWidth, WindowHeight, NULL, NULL, hInst, NULL);

        if (!hMainWindow) {
            return;
        }
        MoveMainWindow();

        // Hide the cursor
        ShowCursor(0);

        // Set window attributes
        ShowWindow(hMainWindow, SW_SHOWNORMAL);
        SetWindowText(hMainWindow, "ZSNES");

        // Run ZSNES Windows GUI callback functions to set initial values
        CheckPriority();
        CheckAlwaysOnTop();
        CheckScreenSaver();

        // Init various DirectX subsystems
        InitInput(hInst);
        InitSound();

        if (debugger)
            DockDebugger();
    }

    if (FirstVid == 1) {
        FirstVid = 0;
        if (KitchenSync) {
            Refresh = totlines == 263 ? 120 : 100;
        } else if (KitchenSyncPAL && totlines == 314) {
            Refresh = 100;
        } else if (ForceRefreshRate) {
            Refresh = SetRefreshRate;
        }
        InitDirectDraw();
        clearwin();
        Clear2xSaIBuffer();
        clear_display();
        ActivateMainWindow();
    } else if (newmode == 1 && Moving != 1) {
        ReleaseDirectDraw();
        InitDirectDraw();
        if (CheckTVRatioReq()) {
            KeepTVRatio();
        }
        clearwin();
        Clear2xSaIBuffer();
        clear_display();
    }

#ifdef __OPENGL__
    if (CheckOGLMode())
        gl_start(WindowWidth, WindowHeight, 16, FullScreen);
#endif
}

extern int DSPBuffer;
int* DSPBuffer1;
DWORD ScreenPtr2;
void Game60hzcall(void);

void CheckTimers(void)
{
    // Lame fix for GUI using 100% CPU
    if (GUIOn || GUIOn2 || EMUPause) {
        Sleep(1);
    }

    QueryPerformanceCounter((LARGE_INTEGER*)&end2);

    while ((end2 - start2) >= update_ticks_pc2) {
        start2 += update_ticks_pc2;
    }

    if (T60HZEnabled == 1) {
        QueryPerformanceCounter((LARGE_INTEGER*)&end);

        while ((end - start) >= update_ticks_pc) {
            Game60hzcall();
            start += update_ticks_pc;
        }
    }

    if (T36HZEnabled == 1) {
        QueryPerformanceCounter((LARGE_INTEGER*)&end);

        while ((end - start) >= update_ticks_pc) {
            GUI36hzcall();
            start += update_ticks_pc;
        }
    }
}

void ResetFrameClock(void)
{
    QueryPerformanceCounter((LARGE_INTEGER*)&start);
}

void DoRumble(void)
{
    extern u2 RumbleData;
    extern u1 RumbleTimer;

    if (RumbleTimer >= 60) {
        // Stop vibration
        SetPadRumble(0, 0);
        RumbleTimer = 0;
    }

    if (RumbleData == 0xFFFF) {
        RumbleData = 0;
    }

    if ((RumbleData & 0xFF00) == 0x7200) {
        SetPadRumble((RumbleData & 0x000F) * 4369, ((RumbleData & 0x00F0) >> 4) * 4369);
        RumbleTimer++;
        RumbleData = 0;
    }
}

volatile int SPCSize;
void UpdateVFrame(void)
{
    extern u1 MultiTap;
    static uint32_t LastUsedPos = 0;

    int DataNeeded;
    SPCSize = 256;

    // if (StereoSound==1) SPCSize=256;

    if (SNESRumble && !MultiTap) {
        DoRumble();
    } else {
        // Stop vibration
        SetPadRumble(0, 0);
    }

    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    WinUpdateDevices();
    CheckTimers();

    if (SoundEnabled == 0) {
        return;
    }

    if (!UsePrimaryBuffer) {
        IDirectSoundBuffer8_GetCurrentPosition(lpSoundBuffer, &CurrentPos, &WritePos);
    } else {
        IDirectSoundBuffer_GetCurrentPosition(lpPrimaryBuffer, &CurrentPos, &WritePos);
    }

    if (LastUsedPos <= CurrentPos) {
        DataNeeded = CurrentPos - LastUsedPos;
    } else {
        DataNeeded = SoundBufferSize - LastUsedPos + CurrentPos;
    }

    DataNeeded /= SPCSize * 2;
    DataNeeded *= SPCSize * 2;

    while (DataNeeded > 0) {
        SoundProcess();

        DSPBuffer1 = (int*)&DSPBuffer;

        if (T36HZEnabled == 1) {
            memset(Buffer, 0, SPCSize * 2);
        } else {
            for (i = 0; i < SPCSize; i++) {
                Buffer[i] = DSPBuffer1[i];
                if (DSPBuffer1[i] > 32767)
                    Buffer[i] = 32767;
                if (DSPBuffer1[i] < -32767)
                    Buffer[i] = -32767;
            }
        }

        if (!UsePrimaryBuffer) {
            if (DS_OK != IDirectSoundBuffer8_Lock(lpSoundBuffer, LastUsedPos, SPCSize * 2, &lpvPtr1, &dwBytes1, &lpvPtr2, &dwBytes2, 0)) {
                return;
            }
        } else {
            if (DS_OK != IDirectSoundBuffer_Lock(lpPrimaryBuffer, LastUsedPos, SPCSize * 2, &lpvPtr1, &dwBytes1, &lpvPtr2, &dwBytes2, 0)) {
                return;
            }
        }

        Sound = (short*)lpvPtr1;

        CopyMemory(lpvPtr1, &Buffer[0], dwBytes1);

        if (NULL != lpvPtr2) {
            CopyMemory(lpvPtr2, &Buffer[0] + dwBytes1, dwBytes2);
        }

        if (!UsePrimaryBuffer) {
            if (DS_OK != IDirectSoundBuffer8_Unlock(lpSoundBuffer, lpvPtr1, dwBytes1, lpvPtr2, dwBytes2)) {
                return;
            }
        } else {
            if (DS_OK != IDirectSoundBuffer_Unlock(lpPrimaryBuffer, lpvPtr1, dwBytes1, lpvPtr2, dwBytes2)) {
                return;
            }
        }

        LastUsedPos += SPCSize * 2;
        if (LastUsedPos == SoundBufferSize)
            LastUsedPos = 0;
        DataNeeded -= SPCSize * 2;
    }
}

extern unsigned char curblank;
void hq2x_16b(void);
void hq2x_32b(void);
void hq3x_16b(void);
void hq3x_32b(void);
void hq4x_16b(void);
void hq4x_32b(void);
extern uint32_t NGNoTransp; /* a dword where it is defined (video/c_newgfx16data.c) */

void clearwin(void)
{
    pitch = LockSurface();
    if (pitch == 0) {
        return;
    }

    SurfBufD = SurfBuf;

    if (AltSurface == 0) {
        switch (BitDepth) {
        case 16:
            ClearWin16();
            break;
        case 32:
            ClearWin32();
            break;
        }
    } else {
        ClearWin16();
    }

    UnlockSurface();
}

void initDirectDraw(void)
{
    InitDirectDraw();
    if (CheckTVRatioReq()) {
        KeepTVRatio();
    }
    clearwin();
    Clear2xSaIBuffer();
    clear_display();
}

void clear_display(void)
{
    if (!CheckOGLMode()) {
        clear_ddraw();
    }
}

u8 copymaskRB = UINT64_C(0x001FF800001FF800);
u8 copymaskG = UINT64_C(0x0000FC000000FC00);
u8 copymagic = UINT64_C(0x0008010000080100);

void drawscreenwin(void)
{
    DWORD i, j, color32;
    DWORD* SURFDW;

    NGNoTransp = 0; // Set this value to 1 within the appropriate
                    // video mode if you want to add a custom
                    // transparency routine or hardware
                    // transparency.  This only works if
                    // the value of newengen is equal to 1.
                    // (see ProcessTransparencies in newgfx16.asm
                    //  for ZSNES' current transparency code)

    UpdateVFrame();
    if (curblank != 0) {
        return;
    }

    ScreenPtr = vidbuffer;
    ScreenPtr += 16 * 2 + 32 * 2 + 256 * 2;

    DWORD HQMode = 0;

    hqFilter = 0;

    if (hqFilter != 0) {
        if ((GUIHQ2X[cvidmode] != 0) && (hqFilterlevel == 2)) {
            HQMode = 2;
        }
        if ((GUIHQ3X[cvidmode] != 0) && (hqFilterlevel == 3)) {
            HQMode = 3;
        }
        if ((GUIHQ4X[cvidmode] != 0) && (hqFilterlevel == 4)) {
            HQMode = 4;
        }
    }

    if (PrevRes != resolutn) {
        if ((SurfaceX == 640) || (SurfaceX == 320)) {
            BlitArea.bottom = SurfaceY;
        } else if (!NTSCFilter) {
            BlitArea.bottom = (SurfaceY / 240) * resolutn;
        }

        if ((FullScreen == 0) && (SMode == 0) && (DSMode == 0) && !NTSCFilter) {
            WindowHeight = (WindowHeight / 224) * resolutn;
        }

        initwinvideo();
        PrevRes = resolutn;
    }

    if (prevHQMode != HQMode) {
        initwinvideo();
    }

    if (prevNTSCMode != NTSCFilter) {
        initwinvideo();
    }

    if (prevScanlines != scanlines) {
        initwinvideo();
        prevScanlines = scanlines;
    }

    if (changeRes) {
        initwinvideo();
    }

    if (!(KitchenSync || (KitchenSyncPAL && totlines == 314)) && Refresh != 0 && !ForceRefreshRate) {
        Refresh = 0;
        ReleaseDirectDraw();
        InitDirectDraw();
        clearwin();
        Clear2xSaIBuffer();
        clear_display();
    }

    if (KitchenSync && Refresh != 120 && totlines == 263) {
        Refresh = 120;
        ReleaseDirectDraw();
        InitDirectDraw();
        clearwin();
        Clear2xSaIBuffer();
        clear_display();
    }

    if ((KitchenSync || KitchenSyncPAL) && Refresh != 100 && totlines == 314) {
        Refresh = 100;
        ReleaseDirectDraw();
        InitDirectDraw();
        clearwin();
        Clear2xSaIBuffer();
        clear_display();
    }

    if (!KitchenSync && KitchenSyncPAL && totlines == 263 && Refresh != SetRefreshRate && ForceRefreshRate) {
        Refresh = SetRefreshRate;
        ReleaseDirectDraw();
        InitDirectDraw();
        clearwin();
        Clear2xSaIBuffer();
        clear_display();
    }

    if (!(pitch = LockSurface())) {
        return;
    }

    SurfBufD = SurfBuf;
    SURFDW = (DWORD*)&SurfBuf[0];

    if (!HQMode) {
        if (SurfaceX == 256 && SurfaceY == 240) {
            switch (BitDepth) {
            case 16: {
                DrawWin256x224x16();
                break;
            }
            case 32: {
                DrawWin256x224x32();
                break;
            }
            case 24:
                MessageBox(NULL,
                    "Sorry.  ZSNESw does not work in windowed 24 bit color modes. \nClick 'OK' to switch to a full screen mode.",
                    "DDRAW Error", MB_ICONERROR);
                cvidmode = 3;
                initwinvideo();
                Sleep(1000);
                drawscreenwin();
                break;
            default:
                UnlockSurface();
                MessageBox(NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error",
                    MB_ICONERROR);
                cvidmode = 2;
                initwinvideo();
                Sleep(1000);
                drawscreenwin();
                break;
            }
        }

        if (SurfaceX == 320 && SurfaceY == 240) {
            switch (BitDepth) {
            case 16: {
                DrawWin320x240x16();
                break;
            }
            case 32:
                for (j = 0; j < 8; j++) {
                    SURFDW = (DWORD*)&SurfBuf[j * pitch];
                    color32 = 0x7F000000;

                    for (i = 0; i < 320; i++) {
                        SURFDW[i] = color32;
                    }
                }

                for (j = 8; (int)j < (resolutn - 1) + 8; j++) {
                    color32 = 0x7F000000;
                    for (i = 0; i < 32; i++) {
                        SURFDW[i] = color32;
                    }

                    for (i = 32; i < (256 + 32); i++) {
                        color32 = (((*(WORD*)(ScreenPtr)) & 0xF800) << 8) + (((*(WORD*)(ScreenPtr)) & 0x07E0) << 5) + (((*(WORD*)(ScreenPtr)) & 0x001F) << 3) + 0xFF000000;
                        SURFDW[i] = color32;
                        ScreenPtr += 2;
                    }

                    color32 = 0x7F000000;
                    for (i = (256 + 32); i < 320; i++) {
                        SURFDW[i] = color32;
                    }

                    ScreenPtr = ScreenPtr + 576 - 512;
                    SURFDW = (DWORD*)&SurfBuf[(j)*pitch];
                }

                for (j = ((resolutn - 1) + 8); j < 240; j++) {
                    SURFDW = (DWORD*)&SurfBuf[j * pitch];

                    color32 = 0x7F000000;
                    for (i = 0; i < 320; i++) {
                        SURFDW[i] = color32;
                    }
                }
                break;
            default:
                UnlockSurface();
                MessageBox(NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error",
                    MB_ICONERROR);
                cvidmode = 2;
                initwinvideo();
                Sleep(1000);
                drawscreenwin();
                break;
            }
        }

        if (SurfaceX == 512 && SurfaceY == 480) {
            switch (BitDepth) {
            case 16:
            case 32:
                // using 16bpp AltSurface
                AddEndBytes = pitch - 1024;
                NumBytesPerLine = pitch;
                WinVidMemStart = &SurfBuf[0];
                copy640x480x16bwin();
                break;
            default:
                UnlockSurface();
                MessageBox(NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error",
                    MB_ICONERROR);
                cvidmode = 2;
                initwinvideo();
                Sleep(1000);
                drawscreenwin();
            }
        }

        if (SurfaceX == 640 && SurfaceY == 480) {
            switch (BitDepth) {
            case 16:
            case 32:
                // using 16bpp AltSurface
                AddEndBytes = pitch - 1024;
                NumBytesPerLine = pitch;
                WinVidMemStart = &SurfBuf[(240 - resolutn) * pitch + 64 * 2];
                copy640x480x16bwin();
                break;
            default:
                UnlockSurface();
                MessageBox(NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error",
                    MB_ICONERROR);
                cvidmode = 2;
                initwinvideo();
                Sleep(1000);
                drawscreenwin();
            }
        }
        if (SurfaceX == 602 && SurfaceY == 446) {
            switch (BitDepth) {
            case 16:
            case 32:
                // using 16bpp AltSurface
                AddEndBytes = pitch - 1024;
                NumBytesPerLine = pitch;
                WinVidMemStart = &SurfBuf[0];
                NTSCFilterDraw(SurfaceX, SurfaceY, pitch, WinVidMemStart);
                break;
            default:
                UnlockSurface();
                MessageBox(NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error",
                    MB_ICONERROR);
                cvidmode = 2;
                initwinvideo();
                Sleep(1000);
                drawscreenwin();
            }
        }
    } else {
        // HQMode != 0
        NumBytesPerLine = pitch;
        AddEndBytes = pitch - SurfaceX * (BitDepth / 8);
        WinVidMemStart = &SurfBuf[0];
        switch (BitDepth) {
        case 16: {
            switch (HQMode) {
            case 2:
                hq2x_16b();
                break;
            case 3:
                hq3x_16b();
                break;
            case 4:
                hq4x_16b();
                break;
            }
            break;
        }
        case 32: {
            switch (HQMode) {
            case 2:
                hq2x_32b();
                break;
            case 3:
                hq3x_32b();
                break;
            case 4:
                hq4x_32b();
                break;
            }
            break;
        }
        default: {
            UnlockSurface();
            MessageBox(NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error",
                MB_ICONERROR);
            cvidmode = 2;
            initwinvideo();
            Sleep(1000);
            drawscreenwin();
        }
        }
    }
    UnlockSurface();
#ifdef __OPENGL__
    if (CheckOGLMode())
        gl_drawwin();
    else
#endif
        DDDrawScreen();
}

#define PAD_BANK_SIZE 32
#define PAD_BANK(pad) (0x100 + (pad) * PAD_BANK_SIZE)
#define PAD_STICK_COUNT 2
#define PAD_STICK_CODES 4
#define PAD_FIRST_BUTTON (PAD_STICK_COUNT * PAD_STICK_CODES)

static u4 const pad_bits[] = {
    0x00200000, 0x00100000,
    0x08000000, 0x04000000, 0x02000000, 0x01000000,
    0x10000000, 0x20000000,
    0, 0,
    0x00200000, 0x00100000,
    0x80000000, 0x00800000, 0x40000000, 0x00400000
};

static void AssignPads(u4 players[PAD_COUNT], bool bound[PAD_COUNT])
{
    u4 taken = 0;
    u4 next = 1;
    int i;

    for (i = 0; i < PAD_COUNT; i++) {
        players[i] = XInputConnected[i]
            ? KeyBindingUsers(PAD_BANK(i), PAD_BANK_SIZE) & KEY_USER_PLAYERS
            : 0;
        bound[i] = players[i] != 0;
        taken |= players[i];
    }
    for (i = 0; i < PAD_COUNT; i++) {
        if (!XInputConnected[i] || bound[i]) {
            continue;
        }
        while (taken & KEY_USER_PLAYER(next)) {
            next++;
        }
        if (next > 5) {
            break;
        }
        players[i] = KEY_USER_PLAYER(next++);
    }
}

static u4 ReadPad(int const pad, bool const bound)
{
    u4 const bank = PAD_BANK(pad);
    u4 bits = 0;
    u4 i;

    for (i = 0; i < PAD_STICK_COUNT; i++) {
        u4 const stick = bank + i * PAD_STICK_CODES;
        u1 const* const on = pressed + stick;

        if (KeyBindingUsers(stick, PAD_STICK_CODES) == 0) {
            bits |= StickPadBits(i == 0 ? LeftStick : RightStick,
                (on[0] != 0) - (on[1] != 0), (on[3] != 0) - (on[2] != 0), 0);
        }
    }
    if (bound) {
        return bits;
    }
    for (i = 0; i < sizeof(pad_bits) / sizeof(*pad_bits); i++) {
        u4 const code = bank + PAD_FIRST_BUTTON + i;

        if (pressed[code] != 0 && KeyBindingUsers(code, 1) == 0) {
            bits |= pad_bits[i];
        }
    }
    return bits;
}

u4 GamepadReadPlayer(u4 const player)
{
    u4 players[PAD_COUNT];
    bool bound[PAD_COUNT];
    u4 bits = 0;
    int i;

    if (player < 1 || player > 5 || InputEn != 1) {
        return 0;
    }
    AssignPads(players, bound);
    for (i = 0; i < PAD_COUNT; i++) {
        if (players[i] & KEY_USER_PLAYER(player)) {
            bits |= ReadPad(i, bound[i]);
        }
    }
    return bits;
}

u4 GamepadCount(void)
{
    u4 players[PAD_COUNT];
    bool bound[PAD_COUNT];
    u4 count = 0;
    u4 player;
    int i;

    if (MovieProcessing) {
        return 0;
    }
    AssignPads(players, bound);
    for (i = 0; i < PAD_COUNT; i++) {
        for (player = count + 1; player <= 5; player++) {
            if (players[i] & KEY_USER_PLAYER(player)) {
                count = player;
            }
        }
    }
    return count;
}

static void UpdateGamepadMultiTap(void)
{
    extern u1 MultiTap;
    extern bool BSEnable;
    static bool was_multitap;
    bool multitap;

    if (MovieProcessing) {
        return;
    }
    multitap = GamepadCount() >= 3;
    if (multitap == was_multitap) {
        return;
    }
    was_multitap = multitap;
    if (!BSEnable) {
        MultiTap = pl12s34 != 1 && (pl3contrl != 0 || pl4contrl != 0 || pl5contrl != 0 || multitap);
    }
}

void WinUpdateDevices(void)
{
    int const left_deadzone = max(joy_sensitivity, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
    int const right_deadzone = max(joy_sensitivity, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
    static bool alt_enter_down;
    int i;
    unsigned char* keys;
    unsigned char keys2[256];

    PollPads();
    UpdateGamepadMultiTap();

    for (i = 0; i < 256; i++) {
        keys2[i] = 0;
    }
    keys = pressed;

    if (KeyboardInput && InputEn == 1) {
        if (FAILED(IDirectInputDevice8_GetDeviceState(KeyboardInput, 256, keys2))) {
            IDirectInputDevice8_Acquire(KeyboardInput);
            if (FAILED(IDirectInputDevice8_GetDeviceState(KeyboardInput, 256, keys2))) {
                return;
            }
        }
    } else {
        return;
    }
    if (keys2[0x38] != 0 && keys2[0x3E] != 0) {
        zexit();
    }
    bool const alt_enter = (keys2[0x38] != 0 || keys2[0xB8] != 0) && keys2[0x1C] != 0;
    if (alt_enter && !alt_enter_down) {
        alt_enter_down = true;
        SwitchFullScreen();
        return;
    }
    alt_enter_down = alt_enter;

    for (i = 0; i < 256; i++) {
        if (keys2[i] == 0) {
            keys[i] = 0;
        }
        if (keys2[i] != 0 && keys[i] == 0) {
            keys[i] = 1;
        }
    }

    keys[0] = 0;

    for (i = 0; i < 4; i++) {
        if (XInputConnected[i]) {

            if (xstate[i].Gamepad.sThumbLX > left_deadzone) {
                keys[0x100 + i * 32 + 0] = 1;
            } else {
                keys[0x100 + i * 32 + 0] = 0;
            }

            if (xstate[i].Gamepad.sThumbLX < -left_deadzone) {
                keys[0x100 + i * 32 + 1] = 1;
            } else {
                keys[0x100 + i * 32 + 1] = 0;
            }

            if (xstate[i].Gamepad.sThumbLY > left_deadzone) {
                keys[0x100 + i * 32 + 2] = 1;
            } else {
                keys[0x100 + i * 32 + 2] = 0;
            }

            if (xstate[i].Gamepad.sThumbLY < -left_deadzone) {
                keys[0x100 + i * 32 + 3] = 1;
            } else {
                keys[0x100 + i * 32 + 3] = 0;
            }

            if (xstate[i].Gamepad.sThumbRX > right_deadzone) {
                keys[0x100 + i * 32 + 4] = 1;
            } else {
                keys[0x100 + i * 32 + 4] = 0;
            }

            if (xstate[i].Gamepad.sThumbRX < -right_deadzone) {
                keys[0x100 + i * 32 + 5] = 1;
            } else {
                keys[0x100 + i * 32 + 5] = 0;
            }

            if (xstate[i].Gamepad.sThumbRY > right_deadzone) {
                keys[0x100 + i * 32 + 6] = 1;
            } else {
                keys[0x100 + i * 32 + 6] = 0;
            }

            if (xstate[i].Gamepad.sThumbRY < -right_deadzone) {
                keys[0x100 + i * 32 + 7] = 1;
            } else {
                keys[0x100 + i * 32 + 7] = 0;
            }

            // Analog triggers' range is 0 - 255
            if (xstate[i].Gamepad.bLeftTrigger > 0) {
                keys[0x100 + i * 32 + 8] = 1;
            } else {
                keys[0x100 + i * 32 + 8] = 0;
            }

            if (xstate[i].Gamepad.bRightTrigger > 0) {
                keys[0x100 + i * 32 + 9] = 1;
            } else {
                keys[0x100 + i * 32 + 9] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_UP) {
                keys[0x100 + i * 32 + 10] = 1;
            } else {
                keys[0x100 + i * 32 + 10] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) {
                keys[0x100 + i * 32 + 11] = 1;
            } else {
                keys[0x100 + i * 32 + 11] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) {
                keys[0x100 + i * 32 + 12] = 1;
            } else {
                keys[0x100 + i * 32 + 12] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) {
                keys[0x100 + i * 32 + 13] = 1;
            } else {
                keys[0x100 + i * 32 + 13] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_START) {
                keys[0x100 + i * 32 + 14] = 1;
            } else {
                keys[0x100 + i * 32 + 14] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_BACK) {
                keys[0x100 + i * 32 + 15] = 1;
            } else {
                keys[0x100 + i * 32 + 15] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) {
                keys[0x100 + i * 32 + 16] = 1;
            } else {
                keys[0x100 + i * 32 + 16] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) {
                keys[0x100 + i * 32 + 17] = 1;
            } else {
                keys[0x100 + i * 32 + 17] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) {
                keys[0x100 + i * 32 + 18] = 1;
            } else {
                keys[0x100 + i * 32 + 18] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) {
                keys[0x100 + i * 32 + 19] = 1;
            } else {
                keys[0x100 + i * 32 + 19] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_A) {
                keys[0x100 + i * 32 + 20] = 1;
            } else {
                keys[0x100 + i * 32 + 20] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_B) {
                keys[0x100 + i * 32 + 21] = 1;
            } else {
                keys[0x100 + i * 32 + 21] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_X) {
                keys[0x100 + i * 32 + 22] = 1;
            } else {
                keys[0x100 + i * 32 + 22] = 0;
            }

            if (xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_Y) {
                keys[0x100 + i * 32 + 23] = 1;
            } else {
                keys[0x100 + i * 32 + 23] = 0;
            }
        }
    }
}

static bool pad_click_ready;

void GamepadHoldClicks(void)
{
    pad_click_ready = false;
}

static bool PadClick(void)
{
    bool down = false;
    int i;

    for (i = 0; i < PAD_COUNT; i++) {
        if (XInputConnected[i] && xstate[i].Gamepad.wButtons & XINPUT_GAMEPAD_A) {
            down = true;
        }
    }
    if (!GUIOn2) {
        pad_click_ready = false;
    } else if (!down) {
        pad_click_ready = true;
    }
    return down && pad_click_ready;
}

static void MovePointerWithSticks(void)
{
    static DWORD last;
    DWORD const now = GetTickCount();
    DWORD const ms = now - last;
    int i;

    last = now;
    if (!GUIOn2) {
        return;
    }
    for (i = 0; i < PAD_COUNT; i++) {
        XINPUT_GAMEPAD const* const pad = &xstate[i].Gamepad;

        if (XInputConnected[i]) {
            MouseX += StickGUIMouseMotion(pad->sThumbLX, ms) + StickGUIMouseMotion(pad->sThumbRX, ms);
            MouseY -= StickGUIMouseMotion(pad->sThumbLY, ms) + StickGUIMouseMotion(pad->sThumbRY, ms);
        }
    }
    MouseX = min(max(MouseX, MouseMinX), MouseMaxX);
    MouseY = min(max(MouseY, MouseMinY), MouseMaxY);
}

s4 GetMouseX(void)
{
    InputRead();
    MovePointerWithSticks();
    MouseX += ScaleGUIMouseMotion(WinMouseMoveX / MouseSensitivity, 256, WindowWidth);

    if (MouseX > MouseMaxX) {
        MouseX = MouseMaxX;

        if (TrapMouseCursor == 1) {
            if (abs((int)WinMouseMoveX) > (10 / MouseSensitivity) && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0) {
                IDirectInputDevice8_Unacquire(MouseInput);
                SetCursorPos(X + WindowWidth + 32, (int)(Y + (MouseY * WindowHeight / 224)));
            }
        } else if (FullScreen == 0 && device1 == 0 && device2 == 0 && MouseButtonPressed == 0 && GUIOn2 == 1) {
            IDirectInputDevice8_Unacquire(MouseInput);
            SetCursorPos(X + WindowWidth + 1, (int)(Y + (MouseY * WindowHeight / 224)));
        }
    }

    if (MouseX < MouseMinX) {
        MouseX = MouseMinX;

        if (TrapMouseCursor == 1) {
            if (abs((int)WinMouseMoveX) > (10 / MouseSensitivity) && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0) {
                IDirectInputDevice8_Unacquire(MouseInput);
                SetCursorPos(X - 32, (int)(Y + (MouseY * WindowHeight / 224)));
            }
        } else if (FullScreen == 0 && device1 == 0 && device2 == 0 && MouseButtonPressed == 0 && GUIOn2 == 1) {
            IDirectInputDevice8_Unacquire(MouseInput);
            SetCursorPos(X - 1, (int)(Y + (MouseY * WindowHeight / 224)));
        }
    }
    return ((int)MouseX);
}

s4 GetMouseY(void)
{
    MouseY += ScaleGUIMouseMotion(WinMouseMoveY / MouseSensitivity, 224, WindowHeight);

    if (MouseY > MouseMaxY) {
        MouseY = MouseMaxY;

        if (TrapMouseCursor == 1) {
            if (abs((int)WinMouseMoveY) > (10 / MouseSensitivity) && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0) {
                IDirectInputDevice8_Unacquire(MouseInput);
                SetCursorPos((int)(X + (MouseX * WindowWidth / 256)), Y + WindowHeight + 32);
            }
        } else if (FullScreen == 0 && device1 == 0 && device2 == 0 && MouseButtonPressed == 0 && GUIOn2 == 1) {
            IDirectInputDevice8_Unacquire(MouseInput);
            SetCursorPos((int)(X + (MouseX * WindowWidth / 256)), Y + WindowHeight + 1);
        }
    }

    if (MouseY < MouseMinY) {
        MouseY = MouseMinY;

        if (TrapMouseCursor == 1) {
            if (abs((int)WinMouseMoveY) > (10 / MouseSensitivity) && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0) {
                IDirectInputDevice8_Unacquire(MouseInput);
                SetCursorPos((int)(X + (MouseX * WindowWidth / 256)), Y - 32);
            }
        } else if (FullScreen == 0 && device1 == 0 && device2 == 0 && MouseButtonPressed == 0 && GUIOn2 == 1) {
            IDirectInputDevice8_Unacquire(MouseInput);
            SetCursorPos((int)(X + (MouseX * WindowWidth / 256)), Y - 1);
        }
    }

    return ((int)MouseY);
}

s4 GetMouseMoveX(void)
{
    if (GUIOn2) {
        return AccumulateGUIMouseMotion(
            ScaleGUIMouseMotion(WinMouseMoveX / MouseSensitivity, 256, WindowWidth),
            &GUIMouseMoveFracX);
    }
    return ((int)WinMouseMoveX / MouseSensitivity);
}

s4 GetMouseMoveY(void)
{
    if (GUIOn2) {
        return AccumulateGUIMouseMotion(
            ScaleGUIMouseMotion(WinMouseMoveY / MouseSensitivity, 224, WindowHeight),
            &GUIMouseMoveFracY);
    }
    return ((int)WinMouseMoveY / MouseSensitivity);
}

s4 GetMouseButton(void)
{
    if (MouseButton == (lhguimouse ? 2 : 1)) {
        MouseButtonPressed = 1;
    } else {
        MouseButtonPressed = 0;
    }
    if (MouseButton & (lhguimouse ? 1 : 2)) {
        while (MouseButton != 0 && T36HZEnabled && FullScreen == 0) {
            Moving = 1;
            X += (int)WinMouseMoveX;
            Y += (int)WinMouseMoveY;

            InputRead();
            initwinvideo();
        }
    }
    if (Moving == 1) {
        Moving = 0;
        initwinvideo();
    }
    return (s4)(MouseButton | (PadClick() ? 1 : 0));
}

void SetMouseMinX(int MinX)
{
    MouseMinX = (float)MinX;
}

void SetMouseMaxX(int MaxX)
{
    MouseMaxX = (float)MaxX;
}

void SetMouseMinY(int MinY)
{
    MouseMinY = (float)MinY;
}

void SetMouseMaxY(int MaxY)
{
    MouseMaxY = (float)MaxY;
}

void SetMouseX(int X)
{
    MouseX = (float)X;
}

void SetMouseY(int Y)
{
    MouseY = (float)Y;
}

void FrameSemaphore(void)
{
    if (T60HZEnabled) {
        double delay;
        QueryPerformanceCounter((LARGE_INTEGER*)&end);

        delay = ((update_ticks_pc - (end - start)) * 1000.0 / freq) - 3.0;

        if (delay > 0.0) {
            WaitForSingleObject(hLock, (unsigned int)delay);
        }
    }
}

void ProjectPage(void)
{
    ShellExecute(NULL, "open", "https://github.com/xyproto/zsnes", NULL, NULL, SW_SHOWNORMAL);
    MouseX = 0;
    MouseY = 0;
}

char* CBBuffer;
u4 CBLength;

void PasteClipBoard(void)
{
    if (OpenClipboard(0)) {
        char* p = (char*)GetClipboardData(CF_TEXT);
        if (p) {
            strncpy(CBBuffer, p, CBLength);
            CBBuffer[CBLength - 1] = 0;

            for (p = CBBuffer; *p; p++) {
                if (isspace(*p)) {
                    *p = ' ';
                }
            }
            for (p--; p >= CBBuffer; p--) {
                if (isspace(*p)) {
                    *p = 0;
                } else {
                    break;
                }
            }
        }
        CloseClipboard();
    }
}

extern int NumberOfOpcodes;

void WriteLine(void)
{
    char buf[50];
    sprintf(buf, "%d\n", NumberOfOpcodes);
    WriteConsole(debugWindow, buf, strlen(buf), NULL, NULL);
}

// This function creates the debug console
void InitDebugger(void)
{
    if (AllocConsole()) {
        debugWindow = GetStdHandle(STD_OUTPUT_HANDLE);
        WriteConsole(debugWindow, "Welcome to the ZSNES Debugger v0.01\n",
            sizeof("Welcome to the ZSNES Debugger v0.01\n"), NULL, NULL);
    }
}

int CheckBattery(void)
{
    SYSTEM_POWER_STATUS SysPowerStat;
    GetSystemPowerStatus(&SysPowerStat);

    if (SysPowerStat.ACLineStatus == 0) // Definitly running off of battery
    {
        return (1); // Running off of battery
    }

    if ((SysPowerStat.BatteryFlag == 255) || // Unknown
        (SysPowerStat.BatteryFlag & 128)) // No battery
    {
        return (-1);
    }

    if ((SysPowerStat.BatteryFlag & 8) || // Charging
        (SysPowerStat.ACLineStatus == 1)) // Plugged in
    {
        return (0); // Plugged in
    }

    return (1); // Running off of battery
}

int CheckBatteryTime(void)
{
    SYSTEM_POWER_STATUS SysPowerStat;
    GetSystemPowerStatus(&SysPowerStat);
    return SysPowerStat.BatteryLifeTime;
}

int CheckBatteryPercent(void)
{
    SYSTEM_POWER_STATUS SysPowerStat;
    GetSystemPowerStatus(&SysPowerStat);
    return ((SysPowerStat.BatteryLifePercent == 255) ? -1 : SysPowerStat.BatteryLifePercent);
}

// Delay function for GUI
void DoSleep(void)
{
    // Fraction value for windows version of sleep
    delayvalue /= 100;

    Sleep(delayvalue);
}

void DockDebugger(void)
{
    RECT MainWindowXY;
    ZeroMemory(&MainWindowXY, sizeof(RECT));
    GetWindowRect(hMainWindow, &MainWindowXY);
    DebugWindowHandle = FindWindow(NULL, "ZSNES Debugger");
    SetWindowPos(DebugWindowHandle, HWND_TOP, MainWindowXY.right, MainWindowXY.top, 0, 0, SWP_NOSIZE);
}
