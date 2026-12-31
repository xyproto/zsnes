#ifdef __UNIXSDL__
#include "gblhdr.h"
#include "unix/sdllink.h"

#ifdef __LIBAO__
#include <ao/ao.h>
#endif // __LIBAO__

#else

#define _POSIX_
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __WIN32__
#include <direct.h>
#include <windows.h>
#undef _POSIX_
#include <io.h>
#else
#include <unistd.h>
#endif // __WIN32__

#endif // __UNIXSDL__

#include "c_intrf.h"
#include "cfg.h"
#include "gui/c_gui.h"
#include "gui/guifuncs.h"
#include "init.h"
#include "initc.h"
#include "input.h"
#include "ui.h"
#include "ver.h"
#include "zloader.h"
#include "zlog.h"
#include "zpath.h"

#ifdef QT_DEBUGGER
#include "debugger/load.h"
#endif

#ifdef __WIN32__
void ImportDirectX(void);
#endif

extern uint8_t ZMVZClose, ZMVRawDump;
extern uint8_t ForcePal;
extern uint8_t MovieForcedLengthEnabled;
extern char* STCart2;
extern uint32_t MovieForcedLength;
void zstart(void);

#ifdef __WIN32__
void InitDebugger(void);
#endif

#define put_line(x) puts(x)

char const* ZVERSION = ZVER;
const unsigned int versionNumber = 0x00000098; // 1.52

static void display_start_message(void)
{
}

static void display_version(void)
{
    printf("ZSNES %s\n", ZVER);
    zexit();
}

static void display_help(void)
{
#ifdef __UNIXSDL__
#ifdef __LIBAO__
    int driver_count;
    ao_info** driver_info;
#endif
    char line[96];
#endif

    put_line("Usage : zsnes [-d,-f #, ... ] <filename.sfc>");
    put_line("   Eg : zsnes -s -r 2 game.sfc");
    put_line("");
    put_line("  -1 #/-2 #   Select Player 1/2 Input :");
    put_line("                0 = None       1 = Keyboard/Gamepad");
#ifndef __UNIXSDL__
    put_line("  -3      Enable triple buffering (replaces vsync)");
#endif
#ifdef __WIN32__
    put_line("  -6 #    Force a user-specified refresh rate for fullscreen modes [50..180]");
#endif
#ifdef __UNIXSDL__
    put_line("  -ad <>  Select Audio Driver :");
    snprintf(line, sizeof(line), "%22s = Auto-detect best backend (recommended)", "auto");
    put_line(line);
    snprintf(line, sizeof(line), "%22s = Disable audio output backend", "none");
    put_line(line);
#ifdef __PIPEWIRE__
    snprintf(line, sizeof(line), "%22s = Native PipeWire output (smooth, low-latency)", "pipewire");
    put_line(line);
#endif
#ifdef __LIBAO__
    snprintf(line, sizeof(line), "%22s = libao output (auto-tries pulse, alsa, sndio, oss, ...)", "ao");
    put_line(line);
#endif
    snprintf(line, sizeof(line), "%22s = Simple DirectMedia Layer output", "sdl");
    put_line(line);
#ifdef __LIBAO__
    put_line("  -ad ao:<name>  Pick a specific libao plugin (e.g. ao:alsa, ao:oss, ao:sndio):");
    driver_info = ao_driver_info_list(&driver_count);
    while (driver_count--) {
        if (driver_info[driver_count]->type == AO_TYPE_LIVE) {
            snprintf(line, sizeof(line), "%22s = %s", driver_info[driver_count]->short_name, driver_info[driver_count]->name);
            put_line(line);
        }
    }
#endif
#endif
#ifndef NO_DEBUGGER
    put_line("  -d      Start with debugger enabled");
#endif
    put_line("  -dd     Disable sound SPC700/DSP emulation which also disables sound output");
    put_line("  -ds     Disable sound output");
    put_line("  -dh     Disable ROM-specific hacks");
    put_line("  -f #    Enable fixed frame rate [0..9]");
    put_line("  -g #    Specify gamma correction value [0..15]");
    put_line("  -h      Force HiROM");
    put_line("  -j      Disable mouse (Automatically turns off right mouse click)");
    put_line("  -js #   Set joystick sensitivity [0..32767]");
    put_line("  -k #    Set volume level [0..100]");
#ifdef __WIN32__
    put_line("  -kp     Enable the KitchenSync for PAL only");
    put_line("  -ks     Enable the KitchenSync");
#endif
    put_line("  -l      Force LoROM");
    put_line("  --log FILENAME  Write a log to this file");
    put_line("  -m      Disable GUI (Must specify ROM filename)");
    put_line("  -mc     Exit ZSNES when closing a movie (use with -zm)");
    put_line("  -md #   Dump Video (use with -zm)");
    put_line("             1 = Raw  2 = FFV1 3 = x264");
    put_line("             4 = XviD 5 = Custom");
    put_line("  -ml #   Define movie dump length in amount of frames (use with -md)");
    put_line("  -mo ID  Open on the monitor with this identifier");
    put_line("  -mo list  List the monitors this machine reports");
    put_line("  -n #    Enable scanlines (when available)");
    put_line("             0 = None, 1 = Full, 2 = 25%, 3 = 50%");
    put_line("  -p #    Percentage of instructions to execute [50..150]");
#ifndef __UNIXSDL__
    put_line("  -r #    Set sound sampling rate:");
    put_line("             0 = 8000Hz  1 = 11025Hz 2 = 22050Hz 3 = 44100Hz");
    put_line("             4 = 16000Hz 5 = 32000Hz 6 = 48000Hz");
#endif
    put_line("  -s      Enable sound output and enable SPC700/DSP emulation");
    put_line("  -sa     Show all files in GUI (*.*)");
    put_line("  -t      Force NTSC timing");
    put_line("  -u      Force PAL timing");
    put_line("  -V      Output status messages (joysticks, mice, audio)");
    put_line("  -v  #    Select video mode :");
#ifdef __WIN32__
#define VIDEO_MODE_COUNT 59
    put_line("             0 = 256x224      R WIN     1 = 256x224      R FULL");
    put_line("             2 = 512x448      R WIN     3 = 512x448     DR WIN");
    put_line("             4 = 640x480      S WIN     5 = 640x480     DS WIN");
    put_line("             6 = 640x480     DR FULL    7 = 640x480     DS FULL");
    put_line("             8 = 640x480      S FULL    9 = 768x672      R WIN");
    put_line("            10 = 768x672     DR WIN    11 = 800x600      S WIN");
    put_line("            12 = 800x600     DS WIN    13 = 800x600      S FULL");
    put_line("            14 = 800x600     DR FULL   15 = 800x600     DS FULL");
    put_line("            16 = 1024x768     S WIN    17 = 1024x768    DS WIN");
    put_line("            18 = 1024x768     S FULL   19 = 1024x768    DR FULL");
    put_line("            20 = 1024x768    DS FULL   21 = 1024x896     R WIN");
    put_line("            22 = 1024x896    DR WIN    23 = 1280x960     S WIN");
    put_line("            24 = 1280x960    DS WIN    25 = 1280x960     S FULL");
    put_line("            26 = 1280x960    DR FULL   27 = 1280x960    DS FULL");
    put_line("            28 = 1280x1024    S WIN    29 = 1280x1024   DS WIN");
    put_line("            30 = 1280x1024    S FULL   31 = 1280x1024   DR FULL");
    put_line("            32 = 1280x1024   DS FULL   33 = 1600x1200    S WIN");
    put_line("            34 = 1600x1200   DS WIN    35 = 1600x1200   DR FULL");
    put_line("            36 = 1600x1200   DS FULL   37 = 1600x1200    S FULL");
    put_line("            38 = CUSTOM      D  WIN    39 = CUSTOM      DS FULL");
    put_line("            40 = CUSTOM         WIN    41 = CUSTOM       S FULL");
    put_line("            42 = CUSTOM      DR FULL");
#endif
#ifdef __UNIXSDL__
    put_line("             0 = 256x224      R WIN     1 = 256x224      R FULL");
    put_line("             2 = 512x448     DR WIN     3 = 512x448     DR FULL");
    put_line("             4 = 640x480     DR FULL");
#ifndef __OPENGL__
#define VIDEO_MODE_COUNT 4
#else
#define VIDEO_MODE_COUNT 22
    put_line("             5 = 256x224    O R WIN     6 = 512x448    ODR WIN");
    put_line("             7 = 640x480    ODS FULL    8 = 640x480    ODS WIN");
    put_line("             9 = 640x560    ODR WIN    10 = 768x672    ODR WIN");
    put_line("            11 = 800x600    ODS FULL   12 = 800x600    ODS WIN");
    put_line("            13 = 896x784    ODR WIN    14 = 1024x768   ODS FULL");
    put_line("            15 = 1024x768   ODS WIN    16 = 1024x896   ODR WIN");
    put_line("            17 = 1280x960   ODS FULL   18 = 1280x1024  ODS FULL");
    put_line("            19 = 1600x1200  ODS FULL   20 = VARIABLE   ODR WIN");
    put_line("            21 = VARIABLE   ODS WIN    22 = CUSTOM     OD  FULL");
#endif
#endif
    put_line("  -v8       Grayscale mode");
#ifndef __UNIXSDL__
    put_line("  -w        Enable vsync (disables triple buffering)");
#endif
    put_line("  -y        Enable anti-aliasing (video interpolation)");
    put_line("  -z        Disable stereo sound");
    put_line("  -zm #     Auto load specified movie slot on startup [0..9]");
    put_line("  -zs #     Auto load specified save state slot on startup [0..99]");
#ifdef __UNIXSDL__
    put_line("  --verbose Same as -V");
    put_line("  --version Output version information");
#endif
    put_line("");
    put_line("  File Formats Supported by GUI : SMC,SFC,SWC,FIG,MGD,MGH,UFO,BIN,");
    put_line("                                  GD3,GD7,USA,EUR,JAP,AUS,ST,BS,");
    put_line("                                  DX2,048,058,078,1,A,GZ,ZIP");
    put_line("");
#ifndef __UNIXSDL__
    put_line("  Microsoft-style options (/option) are also accepted");
#endif
    zexit();
}

#define ConvertJoyMapHelp(a, b) \
    if (b && (a == b)) {        \
        b += 0x81;              \
    }

void ConvertJoyMap1(void)
{
    unsigned int bl;
    // Convert if 2,4,6, or sidewinder
    if (pl1contrl == 2) {
        pl1Bk = 0x83;
        pl1Yk = 0x82;
        pl1upk = 0xCC;
        pl1downk = 0xCD;
        pl1leftk = 0xCE;
        pl1rightk = 0xCF;
    }

    bl = (pl1contrl == 3 || pl1contrl == 4) ? 4 : 0;
    if (pl1contrl == 5) {
        bl = 6;
    }

    if (bl) {
        // Convert button data
        pl1upk = 0xCC;
        pl1downk = 0xCD;
        pl1leftk = 0xCE;
        pl1rightk = 0xCF;
        ConvertJoyMapHelp(bl, pl1startk);
        ConvertJoyMapHelp(bl, pl1selk);
        ConvertJoyMapHelp(bl, pl1Yk);
        ConvertJoyMapHelp(bl, pl1Xk);
        ConvertJoyMapHelp(bl, pl1Bk);
        ConvertJoyMapHelp(bl, pl1Ak);
        ConvertJoyMapHelp(bl, pl1Lk);
        ConvertJoyMapHelp(bl, pl1Rk);
    }

    if (pl1contrl == 6) {
        pl1upk = 0xD4;
        pl1downk = 0xD5;
        pl1leftk = 0xD6;
        pl1rightk = 0xD7;
        pl1startk = 0xC8;
        pl1selk = 0xC9;
        pl1Ak = 0x89;
        pl1Bk = 0x88;
        pl1Xk = 0x8C;
        pl1Yk = 0x8B;
        pl1Lk = 0x8E;
        pl1Rk = 0x8F;
    }
    return;
}

void ConvertJoyMap2(void)
{
    unsigned int bl;
    // If pl1contrl=2 and pl2contrl=2, then set pl2 buttons to 3 & 4
    if (pl2contrl == 2) {
        if (pl1contrl != 2) {
            pl2Bk = 0x83;
            pl2Yk = 0x82;
            pl2upk = 0xCC;
            pl2downk = 0xCD;
            pl2leftk = 0xCE;
            pl2rightk = 0xCF;
        } else {
            pl2Bk = 0x85;
            pl2Yk = 0x84;
            pl2upk = 0xE8;
            pl2downk = 0xE9;
            pl2leftk = 0xEA;
            pl2rightk = 0xEB;
        }
    }

    bl = (pl2contrl == 3 || pl2contrl == 4) ? 4 : 0;
    if (pl2contrl == 5) {
        bl = 6;
    }

    if (bl) {
        // Convert button data
        pl2upk = 0xCC;
        pl2downk = 0xCD;
        pl2leftk = 0xCE;
        pl2rightk = 0xCF;
        ConvertJoyMapHelp(bl, pl2startk);
        ConvertJoyMapHelp(bl, pl2selk);
        ConvertJoyMapHelp(bl, pl2Yk);
        ConvertJoyMapHelp(bl, pl2Xk);
        ConvertJoyMapHelp(bl, pl2Bk);
        ConvertJoyMapHelp(bl, pl2Ak);
        ConvertJoyMapHelp(bl, pl2Lk);
        ConvertJoyMapHelp(bl, pl2Rk);
    }

    // If both sidewinder, set pl2 buttons to sw2
    if (pl2contrl == 6) {
        if (pl1contrl != 6) {
            pl2upk = 0xD4;
            pl2downk = 0xD5;
            pl2leftk = 0xD6;
            pl2rightk = 0xD7;
            pl2startk = 0xC8;
            pl2selk = 0xC9;
            pl2Ak = 0x89;
            pl2Bk = 0x88;
            pl2Xk = 0x8C;
            pl2Yk = 0x8B;
            pl2Lk = 0x8E;
            pl2Rk = 0x8F;
        } else {
            pl2contrl = 7;
            pl2upk = 0xDC;
            pl2downk = 0xDD;
            pl2leftk = 0xDE;
            pl2rightk = 0xDF;
            pl2startk = 0xD0;
            pl2selk = 0xD1;
            pl2Ak = 0x91;
            pl2Bk = 0x90;
            pl2Xk = 0x94;
            pl2Yk = 0x93;
            pl2Lk = 0x96;
            pl2Rk = 0x97;
        }
    }
    return;
}

struct backup_cmdline_vars saved_cmdline_vars;

#ifdef __WIN32__
#define BACKUP_HELP_WIN(func) \
    func(KitchenSync);        \
    func(KitchenSyncPAL);     \
    func(ForceRefreshRate);   \
    func(SetRefreshRate);     \
    func(TripleBufferWin);    \
    func(joy_sensitivity);

#else
#define BACKUP_HELP_WIN(func)
#endif

#ifdef __UNIXSDL__
#define BACKUP_HELP_SDL(func) \
    func(joy_sensitivity);

#else
#define BACKUP_HELP_SDL(func)
#endif

#ifndef __UNIXSDL__
#define BACKUP_HELP_VSYNC(func) func(vsyncon);
#else
#define BACKUP_HELP_VSYNC(func)
#endif

/* Every saved setting the command line can override belongs here, or a one-off
   flag becomes permanent - the config is rewritten on exit from the running
   values. -n, -g, -k, -1 and -2 were missing, so each of them rewrote the
   setting it was meant to override only for that run. The nesting is what the
   formatter makes of a macro this long; the order does not matter.

   Frozen: clang-format 19 and 22 disagree here - on the column the macro's
   continuation backslashes align to, and on whether a one-statement function
   body keeps its brace on the signature line - so leaving it formatted would
   fail the gate under whichever version the committer did not run. */
/* clang-format off */
#define BACKUP_HELP(func)                                                     \
    func(guioff)                                                              \
        func(per2exec)                                                        \
            func(HacksDisable)                                                \
                func(soundon)                                                 \
                    func(antienab)                                            \
                        func(StereoSound)                                     \
                            func(cvidmode)                                    \
                                func(SoundQuality)                            \
                                    func(scanlines)                           \
                                        func(sl_intensity)                    \
                                            func(gammalevel)                  \
                                                func(MusicRelVol)             \
                                                    func(pl1contrl)           \
                                                        func(pl2contrl)       \
                                                            BACKUP_HELP_VSYNC(func) \
                                                                BACKUP_HELP_WIN(func) \
                                                                    BACKUP_HELP_SDL(func)

#define BACKUP_VAR(var) saved_cmdline_vars._##var = var;
static void backup_all_vars(void) {
    BACKUP_HELP(BACKUP_VAR)
}

/* Only what the command line actually changed is reverted; otherwise a GUI
   change would be thrown away, since the snapshot predates the session. */
#define MARK_VAR(var) cmdline_var_set._##var = (unsigned char)(var != saved_cmdline_vars._##var);
static struct backup_cmdline_vars cmdline_var_set;
static void mark_overridden_vars(void) {
    BACKUP_HELP(MARK_VAR)
}
/* clang-format on */

#define SWAP_BACKUP_VAR(var)              \
    if (cmdline_var_set._##var) {         \
        __typeof__(var) swap_tmp = var;          \
        var = saved_cmdline_vars._##var;         \
        saved_cmdline_vars._##var = swap_tmp;    \
    }
void swap_backup_vars(void)
{
    BACKUP_HELP(SWAP_BACKUP_VAR)
}

/* Digits only, and no silent wrap: atoi is undefined on overflow, so a long
   enough number used to become whatever the conversion happened to produce. */
static size_t zatoi(const char* str)
{
    char* end;
    unsigned long val;

    if (!str || !isdigit((unsigned char)*str)) {
        return (~0);
    }
    errno = 0;
    val = strtoul(str, &end, 10);
    if (*end || errno == ERANGE) {
        return (~0);
    }
    return ((size_t)val);
}

/* Parse a CLI integer and require it in [lo, hi]; on parse failure (zatoi
   returns ~0) or out of range, print msg and exit. Validating the full value
   before the caller narrows it avoids the truncate-then-check bug. */
static size_t zatoi_range(const char* str, size_t lo, size_t hi, const char* msg)
{
    size_t const v = zatoi(str);
    if (v < lo || v > hi) {
        puts(msg);
        zexit_error();
    }
    return v;
}

static void handle_params(int argc, char* argv[])
{
    int i;

    backup_all_vars();

    /* cfg.psr persists libAoDriver, so a stale "-ad" from an earlier session
     * would outrank today's default. The scan below puts back an explicit one. */
#if defined(__UNIXSDL__)
    strcpy(libAoDriver, "auto");
#endif

    for (i = 1; i < argc; i++) {
#ifndef __UNIXSDL__
        if (argv[i][0] == '-' || argv[i][0] == '/')
#else
        if (argv[i][0] == '-')
#endif
        {
            /* A lone dash has always shown the help; the spellings people
               actually reach for now do too. -h cannot join them: it has meant
               force HiROM since long before --help was a convention. */
            if (!argv[i][1] || !strcmp(argv[i], "-?")
                || !strcmp(argv[i], "-help") || !strcmp(argv[i], "--help")) {
                display_help();
            } else if (!strcmp(argv[i], "-V") || !strcmp(argv[i], "/V")) {
                verbose_mode = 1;
            } else if (!argv[i][2]) //- followed by a single letter
            {
                switch (tolower(argv[i][1])) {

                case '1': // Player 1 Input
                    i++;
                    {
                        size_t const v = zatoi(argv[i]);
                        if (v >= NumInputDevices) {
                            printf("Player 1 Input must be a value from 0 to %u!\n", NumInputDevices - 1);
                            zexit_error();
                        }
                        pl1contrl = (unsigned char)v;
                    }
                    ConvertJoyMap1();
                    break;

                case '2': // Player 2 Input
                    i++;
                    {
                        size_t const v = zatoi(argv[i]);
                        if (v >= NumInputDevices) {
                            printf("Player 2 Input must be a value from 0 to %u!\n", NumInputDevices - 1);
                            zexit_error();
                        }
                        pl2contrl = (unsigned char)v;
                    }
                    ConvertJoyMap2();
                    break;

#ifndef __UNIXSDL__
                case '3': // Enable triple buffering for Windows
                    vsyncon = 0;
#ifdef __WIN32__
                    TripleBufferWin = 1;
#endif
                    break;
#endif

#ifdef __WIN32__
                case '6': // Force Refresh Rate
                    i++;
                    SetRefreshRate = (unsigned char)zatoi_range(argv[i], 50, 180,
                        "Refresh Rate must be a value 50 to 180!");
                    ForceRefreshRate = 1;
                    break;
#endif

#ifdef QT_DEBUGGER
                case 'd':
                    debugger = 1;
                    break;
#endif

#ifndef NO_DEBUGGER
                case 'd': // Start with debugger enabled
                    debugger = 1;
                    debugdisble = 0;
#ifdef __WIN32__
                    InitDebugger();
#endif
                    break;
#endif

                case 'f': // Enable fixed frame rate
                    i++;
                    {
                        /* Bound before adding: zatoi reports failure as ~0,
                           which adding one wraps to a valid-looking 0. */
                        size_t const skip = zatoi(argv[i]);

                        if (skip > 9) {
                            puts("Frame Skip must be a value of 0 to 9!");
                            zexit_error();
                        }
                        frameskip = (unsigned char)(skip + 1);
                    }
                    break;

                case 'g': // Specify gamma correction value
                    i++;
                    gammalevel = (unsigned char)zatoi_range(argv[i], 0, 15,
                        "Gamma Correction Level must be a value of 0 to 15!");
                    break;

                case 'h': // Force HiROM
                    romtype = 2;
                    break;

                case 'j': // Disable mouse
                    MouseDis = 1;
                    break;

                case 'k': // Set volume level
                    i++;
                    MusicRelVol = (unsigned char)zatoi_range(argv[i], 0, 100,
                        "Volume must be a value from 0 to 100!");
                    break;

                case 'l': // Force LoROM
                    romtype = 1;
                    break;

                case 'm': // Disable GUI
                    guioff = 1;
                    break;

                case 'n': // Enable scanlines (when available)
                    i++;
                    if (zatoi(argv[i]) > 3) {
                        puts("Scanlines must be a value 0 to 3!");
                        zexit_error();
                    }
                    GUISetScanlineStep((u1)zatoi(argv[i]));
                    break;

                case 'p': // Percentage of instructions to execute
                    i++;
                    per2exec = (uint32_t)zatoi_range(argv[i], 50, 150,
                        "Percentage of instructions to execute must be a value from 50 to 150!");
                    break;

                case 'r': // Set sampling rate
                    i++;
#ifdef __UNIXSDL__
                    /* Taken and ignored, and no longer listed in the help.
                       SDL, PipeWire and libao all render at the DSP's own rate
                       and let the sound server resample onward, so there is no
                       rate to pick here. Still accepted so that command lines
                       and scripts carrying it keep working. */
                    (void)argv[i];
#else
                    SoundQuality = (unsigned int)zatoi_range(argv[i], 0, 6,
                        "Sound Sampling Rate must be a value of 0 to 6!");
#endif
                    break;

                case 's': // Enable sound output, and SPC700/DSP emulation
                    spcon = 1;
                    soundon = 1;
                    break;

                case 't': // Force NTSC
                    ForcePal = 1;
                    break;

                case 'u': // Force PAL
                    ForcePal = 2;
                    break;

                case 'v': // Select video mode
                    i++;
                    cvidmode = (unsigned char)zatoi_range(argv[i], 0, VIDEO_MODE_COUNT,
                        "Invalid Video Mode!");
                    break;

#ifndef __UNIXSDL__
                case 'w': // Enable vsync for Windows
                    vsyncon = 1;
#ifdef __WIN32__
                    TripleBufferWin = 0;
#endif
                    break;
#endif

                case 'y': // Enable anti-aliasing
                    antienab = 1;
                    break;

                case 'z': // Disable stereo sound
                    StereoSound = 0;
                    break;

                default:
                    display_help();
                    break;
                }
            } else if (!argv[i][3]) //- followed by two letters
            {
                if (tolower(argv[i][1]) == 'd' && tolower(argv[i][2]) == 'd') // Disable sound DSP emulation
                {
                    DSPDisable = 1;
                }

#ifdef __UNIXSDL__
                else if (tolower(argv[i][1]) == 'a' && tolower(argv[i][2]) == 'd') // Disable sound DSP emulation
                {
                    i++;
                    if (!argv[i]) {
                        display_help();
                    }

                    if (!strcmp(argv[i], "pulse")) {
                        fprintf(stderr, "WARNING: -ad pulse is deprecated; using auto backend selection.\n");
                        strcpy(libAoDriver, "auto");
                        continue;
                    }

                    /* "ao" -> libao with default plugin; "ao:NAME" -> libao with NAME */
                    if (!strcmp(argv[i], "ao") || !strncmp(argv[i], "ao:", 3)) {
#ifdef __LIBAO__
                        if (argv[i][2] == ':' && ao_driver_id(argv[i] + 3) < 0) {
                            printf("Audio driver \"%s\" not available in libao.\n", argv[i] + 3);
                            zexit_error();
                        }
                        if (strlen(argv[i]) >= sizeof(libAoDriver)) {
                            printf("Audio driver name too long: %s\n", argv[i]);
                            zexit_error();
                        }
                        strcpy(libAoDriver, argv[i]);
                        continue;
#else
                        puts("This build has no libao support.");
                        zexit_error();
#endif
                    }

#ifdef __LIBAO__
                    if (!strcmp(argv[i], "auto") || !strcmp(argv[i], "none") || !strcmp(argv[i], "sdl")
#ifdef __PIPEWIRE__
                        || !strcmp(argv[i], "pipewire")
#endif
                        || (ao_driver_id(argv[i]) >= 0))
#else
                    if (!strcmp(argv[i], "auto") || !strcmp(argv[i], "none") || !strcmp(argv[i], "sdl")
#ifdef __PIPEWIRE__
                        || !strcmp(argv[i], "pipewire")
#endif
                    )
#endif
                    {
                        if (strlen(argv[i]) >= sizeof(libAoDriver)) {
                            printf("Audio driver name too long: %s\n", argv[i]);
                            zexit_error();
                        }
                        strcpy(libAoDriver, argv[i]);
                    } else {
                        puts("Audio driver selection invalid.");
                        zexit_error();
                    }
                }
#endif

                else if (tolower(argv[i][1]) == 'd' && tolower(argv[i][2]) == 's') // Disable sound output
                {
                    soundon = 0;
                }

                else if (tolower(argv[i][1]) == 'd' && tolower(argv[i][2]) == 'h') // Disable hacks
                {
                    HacksDisable = 1;
                }

                else if (tolower(argv[i][1]) == 'j' && tolower(argv[i][2]) == 's') // Set joystick sensitivity
                {
                    i++;
                    joy_sensitivity = (uint16_t)(zatoi_range(argv[i], 0, 32766,
                        "Joystick sensitivity must be a value of 0 to 32767!")
                        + 1);
                }

#ifdef __WIN32__
                else if (tolower(argv[i][1]) == 'k' && tolower(argv[i][2]) == 's') // Enable KitchenSync
                {
                    KitchenSync = 1;
                }
#endif

#ifdef __WIN32__
                else if (tolower(argv[i][1]) == 'k' && tolower(argv[i][2]) == 'p') // Enable KitchenSync for PAL only
                {
                    KitchenSyncPAL = 1;
                    KitchenSync = 0;
                }
#endif

                else if (tolower(argv[i][1]) == 'm' && tolower(argv[i][2]) == 'c') // Close ZSNES when ZMV closes
                {
                    ZMVZClose = 1;
                }

                else if (tolower(argv[i][1]) == 'm' && tolower(argv[i][2]) == 'd') // Dump raw vid with ZMV
                {
                    i++;
                    ZMVRawDump = (unsigned char)zatoi_range(argv[i], 0, 5,
                        "Movie mode must be a number 1 to 5");
                }

                else if (tolower(argv[i][1]) == 'm' && tolower(argv[i][2]) == 'l') // Force ZMV length
                {
                    i++;
                    MovieForcedLengthEnabled = true;
                    MovieForcedLength = (uint32_t)zatoi(argv[i]);
                }

                /* -ml is the movie dump length, so the monitor flags live
                   under -mo: an identifier selects that monitor, and the word
                   "list" prints the ones this machine reports. */
                else if (tolower(argv[i][1]) == 'm' && tolower(argv[i][2]) == 'o') // Monitor
                {
                    i++;
                    if (!argv[i]) {
                        puts("-mo needs a monitor identifier, or \"list\"");
                        zexit_error();
                    }
                    if (!strcasecmp(argv[i], "list")) {
                        u4 const count = VideoMonitorCount();
                        u4 m;

                        if (count == 0) {
                            puts("No monitors reported.");
                        }
                        for (m = 0; m < count; m++) {
                            char id[16];

                            char const* const name = VideoMonitorName(m);

                            VideoMonitorID(m, id, (u4)sizeof(id));
                            if (VideoMonitorNameRedundant(id, name)) {
                                printf("  %s\n", id);
                            } else {
                                printf("  %-12s %s\n", id, name);
                            }
                        }
                        zexit();
                    }
                    snprintf(MonitorID, sizeof(MonitorID), "%s", argv[i]);
                }

                else if (tolower(argv[i][1]) == 's' && tolower(argv[i][2]) == 'a') // Show all extensions in GUI
                {
                    showallext = 1;
                }

                else if (tolower(argv[i][1]) == 'v' && argv[i][2] == '8') // V8 Mode
                {
                    V8Mode = 1;
                }

                else if (tolower(argv[i][1]) == 'z' && tolower(argv[i][2]) == 's') // Autoload save state
                {
                    i++;
                    autoloadstate = (unsigned char)(zatoi_range(argv[i], 0, 99,
                        "State load position must be a value of 0 to 99!")
                        + 1);
                }

                else if (tolower(argv[i][1]) == 'z' && tolower(argv[i][2]) == 'm') // Autoload movie
                {
                    i++;
                    autoloadmovie = (unsigned char)(zatoi_range(argv[i], 0, 9,
                        "Movie load position must be a value of 0 to 9!")
                        + 1);
                }

                else {
                    display_help();
                    break;
                }
            } else //- followed by more than 2 letters
            {
                if (!strcmp(argv[i], "--version")) {
                    display_version();
                } else if (!strcmp(argv[i], "--verbose")) {
                    verbose_mode = 1;
                } else if (!strcmp(argv[i], "--log")) {
                    i++;
                    if (!argv[i] || !*argv[i]) {
                        puts("--log needs a filename");
                        zexit_error();
                    }
                    if (!zlog_to_file(argv[i])) {
                        zexit_error();
                    }
                } else {
                    display_help();
                }
            }
        } else // Param with no - or / prefix
        {
            if (argv[i] && !init_rom_path(argv[i])) {
                printf("Could not load: %s\n", argv[i]);
            }

            if ((STCart2 = argv[i + 1])) // Sufami Turbo second cart
            {
                char* p;

                natify_slashes(STCart2);
                p = strrchr(STCart2, DIR_SLASH_C);
                if (!p) {
                    p = STCart2;
                } else {
                    p++;
                }
                /* argv, so not necessarily a name any filesystem would
                   allow: a long enough one used to smash the heap here. */
                snprintf(ZSaveST2Name, NAME_SIZE, "%s", p);
                setextension(ZSaveST2Name, "srm");
            }
            break;
        }
    }

    mark_overridden_vars();
}

static void ZCleanup(void)
{
    void SPC7110_deinit_decompression_state(void);
    void deinit_paths(void);
    void deallocmem(void);
    void DeallocRewindBuffer(void);
    void DeallocPauseFrame(void);
    void DeallocSystemVars(void);
    void free_all_file_lists(void);
    void GUIArenaFree(void);
#ifdef __UNIXSDL__
    void UnloadSDL(void);
#endif

    SPC7110_deinit_decompression_state();
    deinit_paths();
    deallocmem();
    DeallocRewindBuffer();
    DeallocPauseFrame();
    DeallocSystemVars();
    free_all_file_lists();
    GUIArenaFree();
#ifdef __UNIXSDL__
    UnloadSDL();
#endif
}

#ifdef __WIN32__
int PASCAL WinMain(HINSTANCE const hInstance, HINSTANCE const hPrevInstance, PSTR const szCmdLine, int const iCmdShow)
#else
int main(int const argc, char** const argv)
#endif
{
#ifdef __WIN32__
    ImportDirectX();
    int const argc = __argc;
    char** const argv = __argv;
#endif

    if (init_paths(*argv)) {
#ifdef __UNIXSDL__
        /* Before any SDL video init, so the SDL_HINT it sets is read in time. */
        InstallQuitSignalHandlers();
#endif
#ifdef __LIBAO__
        ao_initialize();
        atexit(ao_shutdown);
#endif
        display_start_message();
        zlog_start();
        handle_params(argc, argv);

        atexit(ZCleanup);
        srand((unsigned)time(0));

#ifdef QT_DEBUGGER
        if (debugger)
            debug_main();
#endif
        zstart();
    }

    return 0;
}
