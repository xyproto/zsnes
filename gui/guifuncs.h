#ifndef GUIFUNCS_H
#define GUIFUNCS_H

#include <stdbool.h>

#include "../types.h"

bool Keep43Check(void);
u4 GUILoadKeysNavigate(u1 gui_key_extended);
void CheatCodeLoad(void);
void CheatCodeSave(void);
void GUIGenericJumpTo(void);
void GUILoadData(void);
void GUILoadKeysJumpTo(void);
void GUIQuickLoadUpdate(void);
u1 GUIScanlineIntensity(u1 level);
void GUIFilterForMode(void);
int GUIScanlineSlider(void);
void GUISetScanlines(u1 intensity);
void GUISetScanlineStep(u1 level);
void GUISaveVars(void);
void GetLoadData(void);
void GetMovieForcedLength(void);
void LoadCheatSearchFile(void);
void SaveCheatSearchFile(void);
void SetMovieForcedLength(void);
void dumpsound(void);
void loadquickfname(u1 slot);

char const* const* horizon_get(u4 distance);

void GetCustomXY(void);
void SetCustomXY(void);

extern char GUICustomX[5];
extern char GUICustomY[5];

extern char GUIMovieForcedText[11];
extern char** d_names; // Directory Names
extern char** selected_names; // Used to point to requested one
extern s4 GUIJT_entries;
extern s4 GUIJT_offset;
extern s4 GUIJT_viewable;
extern s4 GUIcurrentcursloc; // current cursor position (GUI)
extern s4 GUIcurrentdircursloc; // current dir position (GUI)
extern s4 GUIcurrentdirviewloc; // current directory position
extern s4 GUIcurrentviewloc; // current file position
extern s4 GUIdirentries;
extern s4 GUIfileentries;
extern s4* GUIJT_currentcursloc;
extern s4* GUIJT_currentviewloc;
extern u4 GUIcurrentfilewin;

#define KEY_USER_PLAYER(player) (1u << ((player) - 1))
#define KEY_USER_PLAYERS 0x1Fu
#define KEY_USER_HOTKEY 0x20u

u4 KeyBindingUsers(u4 first, u4 count);
void ClampKeyBindings(void);

#endif
