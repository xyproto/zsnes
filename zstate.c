#include "types.h" /* IGNORE_RESULT */

#ifdef __UNIXSDL__
#include "gblhdr.h"
#else
#include "zcompat.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __WIN32__
#include <io.h>
#else
#include <unistd.h>
#endif
#endif
#include "c_vcache.h"
#include "cfg.h"
#include "chips/c4proc.h"
#include "chips/dsp4emu.h"
#include "chips/msu1emu.h"
#include "chips/sa1regs.h"
#include "cpu/c_execute.h"
#include "cpu/execute.h"
#include "cpu/regs.h"
#include "cpu/regsw.h"
#include "cpu/spc700.h"
#include "endmem.h"
#include "gblvars.h"
#include "gui/c_guiwindp.h"
#include "gui/guifuncs.h"
#include "init.h"
#include "initc.h"
#include "input.h"
#include "saveload.h"
#include "ui.h"
#include "video/procvid.h"
#include "zmovie.h"
#include "zpath.h"
#include "zstate.h"
#include <stdarg.h>

#define NUMCONV_FR3
#define NUMCONV_FW3
#include "numconv.h"

#define clim()
#define stim()

void SA1UpdateDPageC(void), unpackfunct(void), repackfunct(void), UpdateVolumes(void);
void PrepareOffset(void), ResetOffset(void), initpitch(void), UpdateBanksSDD1(void);
void procexecloop(void);

void copy_spc7110_state_data(uint8_t**, void (*)(unsigned char**, void*, size_t), bool);

extern uint8_t intrset, cycpl, cycphb, xdbt, xpbt;
extern uint8_t xirqb, curnmi;
extern uint16_t stackand, stackor, xat, xst, xdt, xxt, xyt;

u4 Totalbyteloaded;

/* ZSNES 1.51 heads its states "V143" exactly as we do, so only the length
   separates them: its PPU register block and DSP block are shorter, and the
   162 added register bytes are interleaved rather than appended. */
#define ZST_151_PPUREG 3019
#define ZST_151_DSPSAVE 1068

/* 1.51's 3019-byte sndrot block matches this build's register file except at two
   gaps: hdmadata (152 data bytes there, host pointers here - 280 at 64-bit, 152
   at 32-bit) and this build's extra h_dot_counter before tempdat. copy_snes_data
   derives the copy runs from live offsets, so it is right at either width. */
extern u4 h_dot_counter;

/* Zero means "this build's own layout". */
static size_t zst_ppureg_run;
static size_t zst_dspsave_run;

enum { HDMA_SAVED_BYTES = 8 * (4 * 4 + 3) }; /* hdmadata at 32-bit width */
/* The 64-bit 2.3.0/2.3.1 releases wrote hdmadata and Voice0BufPtr at pointer
   width, ZST_WIDE_EXTRA (zstate.h) bytes wider. Set while loading one. */
_Static_assert(ZST_WIDE_EXTRA == 8 * (4 * 8 + 3) - HDMA_SAVED_BYTES + 8 * (8 - 4),
    "ZST_WIDE_EXTRA");
static int zst_wide_ptrs;

static void copy_snes_data(uint8_t** buffer, void (*copy_func)(uint8_t**, void*, size_t))
{
    // 65816 status, etc.
    copy_func(buffer, &curcyc, 1);
    copy_func(buffer, &curypos, 2);
    copy_func(buffer, &cacheud, 1);
    copy_func(buffer, &ccud, 1);
    copy_func(buffer, &intrset, 1);
    copy_func(buffer, &cycpl, 1);
    copy_func(buffer, &cycphb, 1);
    copy_func(buffer, &spcon, 1);
    copy_func(buffer, &stackand, 2);
    copy_func(buffer, &stackor, 2);
    copy_func(buffer, &xat, 2);
    copy_func(buffer, &xdbt, 1);
    copy_func(buffer, &xpbt, 1);
    copy_func(buffer, &xst, 2);
    copy_func(buffer, &xdt, 2);
    copy_func(buffer, &xxt, 2);
    copy_func(buffer, &xyt, 2);
    copy_func(buffer, &xp, 1);
    copy_func(buffer, &xe, 1);
    copy_func(buffer, &xpc, 2);
    copy_func(buffer, &xirqb, 1);
    copy_func(buffer, &debugger, 1);
    copy_func(buffer, &Curtableaddr, 4);
    copy_func(buffer, &curnmi, 1);
    // SPC Timers
    copy_func(buffer, &cycpbl, 4);
    copy_func(buffer, &cycpblt, 4);
    // SNES PPU register block (sndrot is start; size is exported from asm).
    if (zst_ppureg_run) {
        static uint8_t old[ZST_151_PPUREG];
        /* volatile: &sndrot names a one-byte object, but the register file runs
           past it; without this the copy is bounds-checked against that byte. */
        void* volatile block = &sndrot;
        uint8_t* const dst = (uint8_t*)block;
        /* Gap offsets in this build; HDMA_SAVED_BYTES is 1.51's on-disk hdmadata.
           hdmadata keeps its own host pointers - a $420C write rebuilds it. */
        size_t const hd_to = (size_t)((uint8_t*)hdmadata - dst);
        size_t const hdc_to = (size_t)((uint8_t*)&h_dot_counter - dst);
        /* .from tracks 1.51's shorter layout as each gap is skipped. */
        struct {
            size_t from, to, len;
        } const run[3] = {
            { 0, 0, hd_to },
            { hd_to + HDMA_SAVED_BYTES, hd_to + sizeof(hdmadata),
                hdc_to - (hd_to + sizeof(hdmadata)) },
            { hd_to + HDMA_SAVED_BYTES + (hdc_to - (hd_to + sizeof(hdmadata))),
                hdc_to + sizeof(h_dot_counter), 0 },
        };
        size_t i;

        copy_func(buffer, old, sizeof(old));
        for (i = 0; i < 3; i++) {
            size_t const len = i == 2 ? ZST_151_PPUREG - run[2].from : run[i].len;
            size_t j;

            for (j = 0; j < len; j++) {
                dst[run[i].to + j] = old[run[i].from + j];
            }
        }
    } else {
        /* Through a plain &sndrot, __builtin_object_size bounds the copy at
           sizeof(sndrot) == 1 and _FORTIFY_SOURCE aborts the restore: the
           block being copied is the whole register file that follows it, and
           its length lives in the assembly. The 1.51 branch above hides the
           address the same way.

           hdmadata holds host pointers, so it is stepped over and the file
           keeps the 32-bit width; a load clears nexthdma and setuphdma
           rebuilds it on the next $420C write. */
        static uint8_t hdma_slot[8 * (4 * 8 + 3)];
        void* volatile block = &sndrot;
        uint8_t* const base = (uint8_t*)block;
        size_t const upto = (size_t)((uint8_t*)hdmadata - base);
        size_t const live = sizeof(hdmadata);

        copy_func(buffer, base, upto);
        copy_func(buffer, hdma_slot, zst_wide_ptrs ? sizeof(hdma_slot) : HDMA_SAVED_BYTES);
        copy_func(buffer, base + upto + live, PHnum2writeppureg - upto - live);
    }
}

extern uint8_t oamram[1024] ASM_ALIGNED(1), pcgram[512] ASM_ALIGNED(1); /* inside the PPU register file */
extern uint8_t spcram_run[0x10140]; /* SPCRAM and the blocks saved with it */
static uint32_t nmiprevaddr_slot[2];

/* Held the two SA-1 DMA host pointers; both are set before every transfer. */
static uint8_t sa1dmaptr_slot[8];
extern s2* Voice0BufPtr[8] ASM_ALIGNED(8);
extern uint32_t Voice0BufPtrSt[8];

static void copy_spc_data(uint8_t** buffer, void (*copy_func)(uint8_t**, void*, size_t))
{
    size_t const dsp = zst_dspsave_run ? zst_dspsave_run : (size_t)PHdspsave;
    /* volatile: the run continues past Voice0BufPtr, and _FORTIFY_SOURCE
       would otherwise bound the copy at that array. */
    uint8_t* volatile after = (uint8_t*)Voice0BufPtr + sizeof(Voice0BufPtr);
    size_t const upto = (size_t)((uint8_t*)Voice0BufPtr - (uint8_t*)BRRBuffer);

    copy_func(buffer, spcram_run, PHspcsave);
    /* Only Voice0BufPtr narrows between 1.51 and this build; BRRPlace0 and every
       other field in the block have the same width, so the surrounding runs are
       byte-identical and only the pointer array is converted. */
    if (upto < dsp) {
        static uint8_t wide_slot[8 * 8];

        copy_func(buffer, BRRBuffer, upto);
        if (zst_wide_ptrs) {
            copy_func(buffer, wide_slot, sizeof(wide_slot));
        } else {
            copy_func(buffer, Voice0BufPtrSt, sizeof(Voice0BufPtrSt));
        }
        copy_func(buffer, after, (size_t)PHdspsave - upto - sizeof(Voice0BufPtr));
    } else {
        copy_func(buffer, BRRBuffer, dsp);
    }
    copy_func(buffer, &DSPMem, sizeof(DSPMem));
}

/* Each of these names the whole run the savestate copies, so the copy stays
   inside one object; the layout is pinned by the ASM_GSYM block that
   defines it. */
extern uint8_t spc700read_run[40] ASM_ALIGNED(1), opcd_run[24] ASM_ALIGNED(1), oamaddr_run[56];
extern uint8_t DSP1_run[6 + 32 + 32 + 1 + 256];
extern uint8_t DSP1COp, DSP1RLeft, DSP1WLeft, DSP1CPtrW, DSP1CPtrR;
void DSP1_copy_state(uint8_t** buffer, void (*copy_func)(uint8_t**, void*, size_t));

/* How much room the DSP1 section took in a V143 state, written the way the
   old code spelled it so the two can be compared. Only somewhere to put the
   bytes while parsing past them. */
static uint8_t dsp1_v143_discard[(70 + 128)
    + (3 * 4 + 128) + (4 * 4 + 128) + (4 * 4 + 128) + (5 * 4 + 128)
    + (5 * 4 + 128) + (4 * 4 + 128) + (5 * 4 + 128)
    + (11 * 4 + 3 * 4 + 28 * 8 + 128) + (5 * 4 + 14 * 8 + 128)
    + (6 * 4 + 10 * 8 + 4 + 128) + (4 * 4 + 128) + (6 * 4 + 128)
    + (6 * 4 + 128) + (9 * 4 + 128) + (4 * 4 + 128)];

static void copy_extra_data(uint8_t** buffer, void (*copy_func)(uint8_t**, void*, size_t))
{
    copy_func(buffer, &soundcycleft, 4);
    copy_func(buffer, &curexecstate, 4);
    /* nmiprevaddrl/h are host addresses; the loader restarts the window. */
    copy_func(buffer, nmiprevaddr_slot, sizeof(nmiprevaddr_slot));
    copy_func(buffer, &nmirept, 4);
    copy_func(buffer, &nmiprevline, 4);
    copy_func(buffer, &nmistatus, 4);
    copy_func(buffer, &joycontren, 4);
    copy_func(buffer, &NextLineCache, 1);
    copy_func(buffer, spc700read_run, 10 * 4);
    copy_func(buffer, &timer2upd, 4);
    /* The 65816 register block, one dword at a time: these are separate C
       globals in initdata.c, so copying 56 bytes from &xa assumed a layout
       nothing guarantees. Same bytes, same order. */
    copy_func(buffer, &xa, 4);
    copy_func(buffer, &xdb, 4);
    copy_func(buffer, &xpb, 4);
    copy_func(buffer, &xs, 4);
    copy_func(buffer, &xd, 4);
    copy_func(buffer, &xx, 4);
    copy_func(buffer, &xy, 4);
    copy_func(buffer, &flagnz, 4);
    copy_func(buffer, &flago, 4);
    copy_func(buffer, &flagc, 4);
    copy_func(buffer, &bankkp, 4);
    copy_func(buffer, &Sflagnz, 4);
    copy_func(buffer, &Sflago, 4);
    copy_func(buffer, &Sflagc, 4);
    copy_func(buffer, &spcnumread, 1);
    copy_func(buffer, opcd_run, 6 * 4);
    copy_func(buffer, &HIRQCycNext, 4);
    copy_func(buffer, &HIRQNextExe, 1);
    copy_func(buffer, oamaddr_run, 14 * 4);
    copy_func(buffer, &prevoamptr, 1);
}

static size_t load_save_size;

enum copy_state_method { csm_save_zst_new,
    csm_load_zst_new,
    csm_load_zst_143,
    csm_load_zst_old,
    csm_save_rewind,
    csm_load_rewind };

/* The section map is only wanted when the round-trip checker is running, and
   these marks sit inside the copy loop, so a normal build compiles them out.
   See WITH_DEBUG_HOOKS in the Makefile. */
#ifdef ZSNES_DEBUG_HOOKS
void zst_mark(char const* label);
#else
#define zst_mark(label) ((void)0)
#endif

extern uint8_t SetaCmdEnable[4];

extern uint8_t IRAM[2049] ASM_ALIGNED(4), *SA1Ptr, *SA1RegPCS, *CurBWPtr, *SA1BWPtr, *SNSBWPtr;
extern uint8_t *SNSPtr, *SNSRegPCS;
extern zreg SfxRomBuffer, SfxCROM;
extern zreg SfxLastRamAdr, SfxRAMMem;
extern zreg SfxMemTable[256], SfxCPB;
extern u1* SCBRrel;
extern uint8_t *snesmmap[256], *snesmap2[256];

extern uint8_t echoon0[8], tempdh, cpu_mdr, ppu2_mdr, oamlow;
extern uint32_t PHdspsave2, MaxEcho, NoiseInc, dmaowedcyc, numspcvblleft, spc700idle;

/* What a state file has to leave out or rebuild. A rewind snapshot never leaves
   the process it was taken in, so host pointers can go along as they are. */
static void copy_rewind_data(uint8_t** buffer, void (*copy_func)(uint8_t**, void*, size_t))
{
    void* volatile dsprun = echoon0;

    copy_func(buffer, dsprun, PHdspsave2);
    copy_func(buffer, &MaxEcho, sizeof(MaxEcho));
    copy_func(buffer, &NoiseInc, sizeof(NoiseInc));
    copy_func(buffer, &dmaowedcyc, sizeof(dmaowedcyc));
    copy_func(buffer, &numspcvblleft, sizeof(numspcvblleft));
    copy_func(buffer, &spc700idle, sizeof(spc700idle));
    copy_func(buffer, &tempdh, sizeof(tempdh));
    copy_func(buffer, &cpu_mdr, sizeof(cpu_mdr));
    copy_func(buffer, &ppu2_mdr, sizeof(ppu2_mdr));
    copy_func(buffer, &oamlow, sizeof(oamlow));
    copy_func(buffer, &bg1scrolx_m7, sizeof(bg1scrolx_m7));
    copy_func(buffer, &bg1scroly_m7, sizeof(bg1scroly_m7));
    copy_func(buffer, &REGPTW(0x2118), 2 * sizeof(REGPTW(0x2118)));
    copy_func(buffer, &initaddrl, sizeof(initaddrl));
    copy_func(buffer, &nmiprevaddrl, sizeof(nmiprevaddrl));
    copy_func(buffer, &nmiprevaddrh, sizeof(nmiprevaddrh));
    copy_func(buffer, &spcPCRam, sizeof(spcPCRam));
    copy_func(buffer, &spcRamDP, sizeof(spcRamDP));
    copy_func(buffer, Voice0BufPtr, sizeof(Voice0BufPtr));
    copy_func(buffer, hdmadata, sizeof(hdmadata));
    copy_func(buffer, snesmmap, sizeof(snesmmap));
    copy_func(buffer, snesmap2, sizeof(snesmap2));

    if (SFXEnable) {
        copy_func(buffer, &SfxCPB, sizeof(SfxCPB));
        copy_func(buffer, &SfxCROM, sizeof(SfxCROM));
        copy_func(buffer, &SfxRAMMem, sizeof(SfxRAMMem));
        copy_func(buffer, &SfxRomBuffer, sizeof(SfxRomBuffer));
        copy_func(buffer, &SfxLastRamAdr, sizeof(SfxLastRamAdr));
        copy_func(buffer, &SCBRrel, sizeof(SCBRrel));
    }

    if (SA1Enable) {
        copy_func(buffer, &prevedi, sizeof(prevedi));
        copy_func(buffer, &SA1Ptr, sizeof(SA1Ptr));
        copy_func(buffer, &SA1RegPCS, sizeof(SA1RegPCS));
        copy_func(buffer, &CurBWPtr, sizeof(CurBWPtr));
        copy_func(buffer, &SA1BWPtr, sizeof(SA1BWPtr));
        copy_func(buffer, &SNSBWPtr, sizeof(SNSBWPtr));
        copy_func(buffer, &SNSPtr, sizeof(SNSPtr));
        copy_func(buffer, &SNSRegPCS, sizeof(SNSRegPCS));
    }
}

static void copy_state_data(uint8_t* buffer, void (*copy_func)(uint8_t**, void*, size_t), enum copy_state_method method)
{
    copy_snes_data(&buffer, copy_func);
    zst_mark("snes");

    // WRAM (128k), VRAM (64k)
    copy_func(&buffer, wramdata, 8192 * 16);
    zst_mark("wram");
    copy_func(&buffer, vram, 4096 * 16);
    zst_mark("vram");

    if (spcon) {
        copy_spc_data(&buffer, copy_func);
        zst_mark("spc");
        /* The echo-on run after the DSP block is not part of the format. */
    }

    if (C4Enable) {
        copy_func(&buffer, C4Ram, 2048 * 4);
    }

    if (SFXEnable) {
        void* volatile sfxregs = &SfxR0;

        copy_func(&buffer, sfxramdata, 8192 * 16);
        copy_func(&buffer, sfxregs, PHnum2writesfxreg);
    }

    if (SA1Enable) {
        void* volatile sa1regs = &SA1Mode;

        copy_func(&buffer, sa1regs, PHnum2writesa1reg);
        copy_func(&buffer, SA1RAMArea, 8192 * 16);
        if (method != csm_load_zst_old) {
            copy_func(&buffer, &SA1Status, 1);
            copy_func(&buffer, &CurrentExecSA1, 1);
            copy_func(&buffer, &CurrentCPU, 1);
            copy_func(&buffer, &SA1xpc, 1 * 4);
            copy_func(&buffer, sa1dmaptr_slot, sizeof(sa1dmaptr_slot));
        }
    }

    if (DSP1Enable && (method != csm_load_zst_old)) {
        if (method == csm_load_zst_143) {
            /* Replaying V143's runs would write hundreds of bytes over
               two-byte objects, so read and drop them; the game reissues a
               command, inputs and all, before using a result. */
            copy_func(&buffer, dsp1_v143_discard, sizeof dsp1_v143_discard);
            /* The dropped bytes include the command interface, which would
               otherwise describe a transaction the restored CPU is not in. */
            DSP1COp = DSP1RLeft = DSP1WLeft = DSP1CPtrW = DSP1CPtrR = 0;
        } else {
            copy_func(&buffer, DSP1_run, sizeof DSP1_run);
            DSP1_copy_state(&buffer, copy_func);
        }
    }

    if (SETAEnable) {
        copy_func(&buffer, setaramdata, 256 * 16);

        /* The ST-010 command register the game drives through $60:0000; new
           in V144, so the older formats stop short of it. */
        if ((method != csm_load_zst_143) && (method != csm_load_zst_old)) {
            copy_func(&buffer, SetaCmdEnable, sizeof(SetaCmdEnable));
        }
    }

    if (SPC7110Enable) {
        void* volatile spc7110regs = &SPCMultA;

        copy_func(&buffer, spc7110regs, PHnum2writespc7110reg);
        copy_spc7110_state_data(&buffer, copy_func, (method == csm_load_zst_new) || (method == csm_load_rewind));
    }

    if (DSP4Enable) {
        copy_func(&buffer, &DSP4.waiting4command, sizeof(DSP4.waiting4command));
        copy_func(&buffer, &DSP4.half_command, sizeof(DSP4.half_command));
        copy_func(&buffer, &DSP4.command, sizeof(DSP4.command));
        copy_func(&buffer, &DSP4.in_count, sizeof(DSP4.in_count));
        copy_func(&buffer, &DSP4.in_index, sizeof(DSP4.in_index));
        copy_func(&buffer, &DSP4.out_count, sizeof(DSP4.out_count));
        copy_func(&buffer, &DSP4.out_index, sizeof(DSP4.out_index));
        copy_func(&buffer, &DSP4.parameters, sizeof(DSP4.parameters));
        copy_func(&buffer, &DSP4.output, sizeof(DSP4.output));

        copy_func(&buffer, &DSP4_vars.DSP4_Logic, sizeof(DSP4_vars.DSP4_Logic));
        copy_func(&buffer, &DSP4_vars.lcv, sizeof(DSP4_vars.lcv));
        copy_func(&buffer, &DSP4_vars.distance, sizeof(DSP4_vars.distance));
        copy_func(&buffer, &DSP4_vars.raster, sizeof(DSP4_vars.raster));
        copy_func(&buffer, &DSP4_vars.segments, sizeof(DSP4_vars.segments));
        copy_func(&buffer, &DSP4_vars.world_x, sizeof(DSP4_vars.world_x));
        copy_func(&buffer, &DSP4_vars.world_y, sizeof(DSP4_vars.world_y));
        copy_func(&buffer, &DSP4_vars.world_dx, sizeof(DSP4_vars.world_dx));
        copy_func(&buffer, &DSP4_vars.world_dy, sizeof(DSP4_vars.world_dy));
        copy_func(&buffer, &DSP4_vars.world_ddx, sizeof(DSP4_vars.world_ddx));
        copy_func(&buffer, &DSP4_vars.world_ddy, sizeof(DSP4_vars.world_ddy));
        copy_func(&buffer, &DSP4_vars.world_xenv, sizeof(DSP4_vars.world_xenv));
        copy_func(&buffer, &DSP4_vars.world_yofs, sizeof(DSP4_vars.world_yofs));
        copy_func(&buffer, &DSP4_vars.view_x1, sizeof(DSP4_vars.view_x1));
        copy_func(&buffer, &DSP4_vars.view_y1, sizeof(DSP4_vars.view_y1));
        copy_func(&buffer, &DSP4_vars.view_x2, sizeof(DSP4_vars.view_x2));
        copy_func(&buffer, &DSP4_vars.view_y2, sizeof(DSP4_vars.view_y2));
        copy_func(&buffer, &DSP4_vars.view_dx, sizeof(DSP4_vars.view_dx));
        copy_func(&buffer, &DSP4_vars.view_dy, sizeof(DSP4_vars.view_dy));
        copy_func(&buffer, &DSP4_vars.view_xofs1, sizeof(DSP4_vars.view_xofs1));
        copy_func(&buffer, &DSP4_vars.view_yofs1, sizeof(DSP4_vars.view_yofs1));
        copy_func(&buffer, &DSP4_vars.view_xofs2, sizeof(DSP4_vars.view_xofs2));
        copy_func(&buffer, &DSP4_vars.view_yofs2, sizeof(DSP4_vars.view_yofs2));
        copy_func(&buffer, &DSP4_vars.view_yofsenv, sizeof(DSP4_vars.view_yofsenv));
        copy_func(&buffer, &DSP4_vars.view_turnoff_x, sizeof(DSP4_vars.view_turnoff_x));
        copy_func(&buffer, &DSP4_vars.view_turnoff_dx, sizeof(DSP4_vars.view_turnoff_dx));
        copy_func(&buffer, &DSP4_vars.viewport_cx, sizeof(DSP4_vars.viewport_cx));
        copy_func(&buffer, &DSP4_vars.viewport_cy, sizeof(DSP4_vars.viewport_cy));
        copy_func(&buffer, &DSP4_vars.viewport_left, sizeof(DSP4_vars.viewport_left));
        copy_func(&buffer, &DSP4_vars.viewport_right, sizeof(DSP4_vars.viewport_right));
        copy_func(&buffer, &DSP4_vars.viewport_top, sizeof(DSP4_vars.viewport_top));
        copy_func(&buffer, &DSP4_vars.viewport_bottom, sizeof(DSP4_vars.viewport_bottom));
        copy_func(&buffer, &DSP4_vars.sprite_x, sizeof(DSP4_vars.sprite_x));
        copy_func(&buffer, &DSP4_vars.sprite_y, sizeof(DSP4_vars.sprite_y));
        copy_func(&buffer, &DSP4_vars.sprite_attr, sizeof(DSP4_vars.sprite_attr));
        copy_func(&buffer, &DSP4_vars.sprite_size, sizeof(DSP4_vars.sprite_size));
        copy_func(&buffer, &DSP4_vars.sprite_clipy, sizeof(DSP4_vars.sprite_clipy));
        copy_func(&buffer, &DSP4_vars.sprite_count, sizeof(DSP4_vars.sprite_count));
        copy_func(&buffer, &DSP4_vars.poly_clipLf, sizeof(DSP4_vars.poly_clipLf));
        copy_func(&buffer, &DSP4_vars.poly_clipRt, sizeof(DSP4_vars.poly_clipRt));
        copy_func(&buffer, &DSP4_vars.poly_ptr, sizeof(DSP4_vars.poly_ptr));
        copy_func(&buffer, &DSP4_vars.poly_raster, sizeof(DSP4_vars.poly_raster));
        copy_func(&buffer, &DSP4_vars.poly_top, sizeof(DSP4_vars.poly_top));
        copy_func(&buffer, &DSP4_vars.poly_bottom, sizeof(DSP4_vars.poly_bottom));
        copy_func(&buffer, &DSP4_vars.poly_cx, sizeof(DSP4_vars.poly_cx));
        copy_func(&buffer, &DSP4_vars.poly_start, sizeof(DSP4_vars.poly_start));
        copy_func(&buffer, &DSP4_vars.poly_plane, sizeof(DSP4_vars.poly_plane));
        copy_func(&buffer, &DSP4_vars.OAM_attr, sizeof(DSP4_vars.OAM_attr));
        copy_func(&buffer, &DSP4_vars.OAM_index, sizeof(DSP4_vars.OAM_index));
        copy_func(&buffer, &DSP4_vars.OAM_bits, sizeof(DSP4_vars.OAM_bits));
        copy_func(&buffer, &DSP4_vars.OAM_RowMax, sizeof(DSP4_vars.OAM_RowMax));
        copy_func(&buffer, &DSP4_vars.OAM_Row, sizeof(DSP4_vars.OAM_Row));
    }

    if (MSUEnable) {
        copy_func(&buffer, &MSU_Track_Position, sizeof(MSU_Track_Position));
        copy_func(&buffer, &MSU_StatusRead, sizeof(MSU_StatusRead));
        copy_func(&buffer, &MSU_AudioVolume, sizeof(MSU_AudioVolume));
    }

    if (method != csm_load_zst_old) {
        copy_extra_data(&buffer, copy_func);

        // We don't load SRAM from new states if box isn't checked
        if ((method != csm_load_zst_new) || SRAMState) {
            copy_func(&buffer, sram, ramsize);
        }

        if ((method == csm_save_rewind) || (method == csm_load_rewind)) {
            copy_func(&buffer, &tempesi, 4);
            copy_func(&buffer, &tempedi, 4);
            copy_func(&buffer, &tempedx, 4);
            copy_func(&buffer, &tempebp, 4);
            copy_rewind_data(&buffer, copy_func);
        }
    }
}

static void memcpyinc(uint8_t** dest, void* src, size_t len)
{
    memcpy(*dest, src, len);
    *dest += len;
}

static void memcpyrinc(uint8_t** src, void* dest, size_t len)
{
    memcpy(dest, *src, len);
    *src += len;
}

extern uint32_t RewindTimer, DblRewTimer;

uint8_t* StateBackup = 0;
uint8_t AllocatedRewindStates, LatestRewindPos, EarliestRewindPos;
bool RewindPosPassed;

size_t rewind_state_size, cur_zst_size, v143_zst_size, old_zst_size;

void zmv_rewind_save(size_t, bool);
void zmv_rewind_load(size_t, bool);

void ClearCacheCheck(void)
{
    memset(vidmemch2, 1, sizeof(vidmemch2));
    memset(vidmemch4, 1, sizeof(vidmemch4));
    memset(vidmemch8, 1, sizeof(vidmemch8));
    /* The palette is cached the same way the tiles are: video/c_newgfx16.c
       keeps the previous cgram in prevpal2 and, for an entry it thinks is
       unchanged, copies the already-converted colour out of the rotating
       buffer instead of recomputing it. A state restores cgram but not that
       cache, so after loading into a process with a different palette history
       the untouched entries keep the old process's colours. An out-of-range
       prevbright forces setpalallng(), which rebuilds every entry and
       refreshes prevpal2 with it. Same idiom as the graphics-engine switch in
       c_vcache.c. */
    prevbright = 16;
}

static void load_rewind_state(uint8_t* const buffer)
{
    copy_state_data(buffer, memcpyrinc, csm_load_rewind);
    UpdateVolumes();
    if (SFXEnable) {
        UpdateSFX();
    }
    if (SA1Enable) {
        SA1UpdateDPageC();
    }
    ClearCacheCheck();
}

// Code to handle special frames for pausing, and desync checking
uint8_t *SpecialPauseBackup = 0, PauseFrameMode = 0;
/*
Pause frame modes

0 - no pause frame stored
1 - pause frame ready to be stored
2 - pause frame stored
3 - pause frame ready for reload
*/

void BackupPauseFrame(void)
{
    if (SpecialPauseBackup) {
        copy_state_data(SpecialPauseBackup, memcpyinc, csm_save_rewind);
        PauseFrameMode = 2;
    }
}

void RestorePauseFrame(void)
{
    if (SpecialPauseBackup) {
        load_rewind_state(SpecialPauseBackup);
        PauseFrameMode = 0;
    }
}

void DeallocPauseFrame(void)
{
    if (SpecialPauseBackup) {
        free(SpecialPauseBackup);
        SpecialPauseBackup = 0;
    }
}

#define ActualRewindFrames (uint32_t)(RewindFrames * (romispal ? 10 : 12))

void BackupCVFrame(void)
{
    uint8_t* RewindBufferPos = StateBackup + LatestRewindPos * rewind_state_size;

    if (MovieProcessing == MOVIE_PLAYBACK) {
        zmv_rewind_save(LatestRewindPos, true);
    } else if (MovieProcessing == MOVIE_RECORD) {
        zmv_rewind_save(LatestRewindPos, false);
    }
    copy_state_data(RewindBufferPos, memcpyinc, csm_save_rewind);

    if (RewindPosPassed) {
        EarliestRewindPos = (EarliestRewindPos + 1) % AllocatedRewindStates;
        RewindPosPassed = false;
    }

    LatestRewindPos = (LatestRewindPos + 1) % AllocatedRewindStates;

    if (LatestRewindPos == EarliestRewindPos) {
        RewindPosPassed = true;
    }

    RewindTimer = ActualRewindFrames;
    DblRewTimer += (DblRewTimer) ? 0 : ActualRewindFrames;
    //  printf("New backup slot: #%u, timer %u, check %u\n", LatestRewindPos, RewindTimer, DblRewTimer);
}

void RestoreCVFrame(void)
{
    uint8_t* RewindBufferPos;

    if (LatestRewindPos != ((EarliestRewindPos + 1) % AllocatedRewindStates)) {
        if (DblRewTimer > ActualRewindFrames) {
            if (LatestRewindPos == 1 || AllocatedRewindStates == 1) {
                LatestRewindPos = AllocatedRewindStates - 1;
            } else {
                LatestRewindPos = (LatestRewindPos) ? LatestRewindPos - 2 : AllocatedRewindStates - 2;
            }
        } else {
            LatestRewindPos = (LatestRewindPos) ? LatestRewindPos - 1 : AllocatedRewindStates - 1;
        }
    } else {
        LatestRewindPos = EarliestRewindPos;
    }

    RewindBufferPos = StateBackup + LatestRewindPos * rewind_state_size;
    // printf("Restoring from #%u, earliest: #%u\n", LatestRewindPos, EarliestRewindPos);

    if (MovieProcessing == MOVIE_RECORD) {
        zmv_rewind_load(LatestRewindPos, false);
    } else {
        if (MovieProcessing == MOVIE_PLAYBACK) {
            zmv_rewind_load(LatestRewindPos, true);
        }

        if (PauseRewind || EMUPause) {
            PauseFrameMode = EMUPause = true;
        }
    }

    load_rewind_state(RewindBufferPos);

    LatestRewindPos = (LatestRewindPos + 1) % AllocatedRewindStates;
    RewindTimer = ActualRewindFrames;
    DblRewTimer = 2 * ActualRewindFrames;
}

void SetupRewindBuffer(void)
{
    // For special rewind case to help out pauses
    DeallocPauseFrame();
    SpecialPauseBackup = malloc(rewind_state_size);

    // For standard rewinds
    if (StateBackup) {
        free(StateBackup);
    }
    for (; RewindStates; RewindStates--) {
        StateBackup = 0;
        StateBackup = (uint8_t*)malloc(rewind_state_size * RewindStates);
        if (StateBackup) {
            break;
        }
    }
    AllocatedRewindStates = RewindStates;
}

void DeallocRewindBuffer(void)
{
    if (StateBackup) {
        free(StateBackup);
        StateBackup = 0;
    }
}

static size_t state_size;

static void state_size_tally(uint8_t** dest, void* src, size_t len)
{
    state_size += len;
}

/* FNV-1a over the same blocks the rewind snapshot saves, which is exactly the
   state one frame of emulation may depend on. Netplay lives or dies on two
   builds agreeing here, so it is worth being able to ask them. */
static uint64_t state_hash_acc;

static int state_hash_blocks;
static unsigned state_hash_index;

static void state_hash_tally(uint8_t** dest, void* src, size_t len)
{
    uint8_t const* p = (uint8_t const*)src;
    uint64_t block = 0xCBF29CE484222325ull;
    size_t i;

    (void)dest;
    for (i = 0; i < len; i++) {
        state_hash_acc = (state_hash_acc ^ p[i]) * 0x100000001B3ull;
        block = (block ^ p[i]) * 0x100000001B3ull;
    }
    if (state_hash_blocks) {
        size_t const n = len <= 256 ? len : 16;
        size_t j;

        printf("BLOCK %3u len=%-8zu hash=%016llx  ", state_hash_index, len,
            (unsigned long long)block);
        for (j = 0; j < n; j++) {
            printf("%02x", p[j]);
        }
        printf("\n");
    }
    state_hash_index++;
}

#ifdef ZSNES_DEBUG_HOOKS
/* ZSNES_STATE_HASH=N: print the guest state hash at emulated frame N and stop.
   Counted on the vblank NMI, which is emulation's own clock. */
unsigned zsnes_emulated_frame; /* NMIs since reset; emulation's own clock */

void zst_state_hash_tick(void)
{
    static int at = -2;
    unsigned const frame = zsnes_emulated_frame;

    if (at == -2) {
        char const* const e = getenv("ZSNES_STATE_HASH");

        at = e ? atoi(e) : -1;
    }
    if (at >= 0 && frame == (unsigned)at) {
        printf("STATEHASH frame=%d hash=%016llx\n", at,
            (unsigned long long)zst_state_hash());
        fflush(stdout);
        exit(0);
    }
    zsnes_emulated_frame++;
}
#endif

/* Only what the guest can see. Deliberately not the rewind snapshot: that is
   the emulator's own bookkeeping and carries host pointers, measured varying
   between runs of one binary, so hashing it says nothing. */
uint64_t zst_state_hash(void)
{
    uint8_t* dummy = 0;

    state_hash_acc = 0xCBF29CE484222325ull;
    state_hash_index = 0;
    state_hash_blocks = getenv("ZSNES_STATE_HASH_BLOCKS") != 0;

    state_hash_tally(&dummy, wramdata, 8192 * 16); /* 0 wram */
    state_hash_tally(&dummy, vram, 4096 * 16); /* 1 vram */
    state_hash_tally(&dummy, spcram_run, PHspcsave); /* 2 spc  */
    state_hash_tally(&dummy, &DSPMem, sizeof(DSPMem)); /* 3 dsp */

    /* The 65816's architectural registers. */
    state_hash_tally(&dummy, &xa, 4);
    state_hash_tally(&dummy, &xx, 4);
    state_hash_tally(&dummy, &xy, 4);
    state_hash_tally(&dummy, &xd, 4);
    state_hash_tally(&dummy, &xs, 4);
    state_hash_tally(&dummy, &xdb, 4);
    state_hash_tally(&dummy, &xpb, 4);
    state_hash_tally(&dummy, &xpc, 2);
    state_hash_tally(&dummy, &xp, 1);
    state_hash_tally(&dummy, &xe, 1);

    /* Appended, so the block numbers above keep the meaning older runs
       recorded. The PPU register file is also where OAM and CGRAM live, and it
       is taken through a volatile pointer for the reason copy_snes_data does:
       &sndrot is one byte to __builtin_object_size. OAM and CGRAM then get a
       block each, so a block-by-block comparison says which it was. */
    {
        /* Minus hdmadata: its register-handler pointers are host addresses,
           which made the hash differ between builds of the same emulator. */
        void* volatile ppu = &sndrot;
        uint8_t* const base = (uint8_t*)ppu;
        size_t const upto = (size_t)((uint8_t*)hdmadata - base);
        size_t const live = sizeof(hdmadata);

        state_hash_tally(&dummy, base, upto); /* 14 ppu regs before hdmadata */
        state_hash_tally(&dummy, base + upto + live, PHnum2writeppureg - upto - live); /* 15 after */
    }
    state_hash_tally(&dummy, oamram, 1024); /* 16 oam */
    state_hash_tally(&dummy, cgram, sizeof(cgram)); /* 17 cgram */
    state_hash_tally(&dummy, pcgram, 512); /* 18 pcgram */
    state_hash_tally(&dummy, oamaddr_run, 14 * 4); /* 19 oam pointers */
    state_hash_tally(&dummy, spc700read_run, 10 * 4); /* 20 spc700 regs */
    state_hash_tally(&dummy, opcd_run, 6 * 4); /* 21 opcode state */

    /* Where in the frame the two machines think they are. */
    state_hash_tally(&dummy, &curcyc, 1);
    state_hash_tally(&dummy, &curypos, 2);
    state_hash_tally(&dummy, &cycpl, 1);
    state_hash_tally(&dummy, &cycphb, 1);
    state_hash_tally(&dummy, &intrset, 1);
    state_hash_tally(&dummy, &curnmi, 1);
    state_hash_tally(&dummy, &nmistatus, 4);
    state_hash_tally(&dummy, &joycontren, 4);

    return state_hash_acc;
}

void InitRewindVars(void)
{
    uint8_t almost_useless_array[1]; // An array is needed for copy_state_data to give the correct size
    state_size = 0;
    copy_state_data(almost_useless_array, state_size_tally, csm_save_rewind);
    rewind_state_size = state_size;
#ifdef ZSNES_DEBUG_HOOKS
    if (getenv("ZSNES_STATE_SIZE")) {
        fprintf(stderr, "rewind state: %zu bytes\n", rewind_state_size);
    }
#endif

    SetupRewindBuffer();
    LatestRewindPos = 0;
    EarliestRewindPos = 0;
    RewindPosPassed = false;
    RewindTimer = 1;
    DblRewTimer = 1;
}

void InitRewindVarsForMovie(void)
{
    LatestRewindPos = 0;
    EarliestRewindPos = 0;
    RewindPosPassed = false;
    RewindTimer = 1;
    DblRewTimer = 1;
}

// This is used to preserve system load state between game loads
static uint8_t* BackupSystemBuffer = 0;

void BackupSystemVars(void)
{
    uint8_t* buffer;

    if (!BackupSystemBuffer) {
        state_size = 0;
        copy_snes_data(&buffer, state_size_tally);
        copy_spc_data(&buffer, state_size_tally);
        copy_extra_data(&buffer, state_size_tally);
        BackupSystemBuffer = (uint8_t*)malloc(state_size);
    }

    if (BackupSystemBuffer) {
        buffer = BackupSystemBuffer;
        copy_snes_data(&buffer, memcpyinc);
        copy_spc_data(&buffer, memcpyinc);
        copy_extra_data(&buffer, memcpyinc);
    }
}

void RestoreSystemVars(void)
{
    if (BackupSystemBuffer) {
        uint8_t* buffer = BackupSystemBuffer;
        InitRewindVars();
        copy_snes_data(&buffer, memcpyrinc);
        copy_spc_data(&buffer, memcpyrinc);
        copy_extra_data(&buffer, memcpyrinc);
    }
}

void DeallocSystemVars(void)
{
    if (BackupSystemBuffer) {
        free(BackupSystemBuffer);
        BackupSystemBuffer = 0;
    }
}

enum { SPC_BUFFER_BYTES = 65536 * 4 };
uint32_t Voice0BufPtrSt[8]; /* the cursors as offsets, as the file has them */

void PrepareSaveState(void)
{
    int i;

    spcPCRamSt = (uint32_t)(spcPCRam - SPCRAM);
    initaddrlSt = 0; /* a host pointer nothing reads back */
    spcRamDPSt = (uint32_t)(spcRamDP - SPCRAM);

    /* A cursor outside the buffer (a voice that never played) saves as 0. */
    for (i = 0; i < 8; i++) {
        uintptr_t const base = (uintptr_t)spcBuffera;
        uintptr_t const p = (uintptr_t)Voice0BufPtr[i];

        Voice0BufPtrSt[i] = (uint32_t)(p >= base && p < base + SPC_BUFFER_BYTES
                ? p - base
                : 0);
    }
}

extern uintptr_t SA1Stat;
/* The save-state block carries a dword for each SA-1 pointer; the live ones are
   pointer-wide and live outside it (chips/sa1regs.c). */
extern uint32_t SA1PtrSt, SA1RegPCSSt, CurBWPtrSt, SA1BWPtrSt, SNSBWPtrSt;
extern uint32_t SNSPtrSt, SNSRegPCSSt;

void SaveSA1(void)
{
    SA1Stat &= 0xFFFFFF00;
    SA1PtrSt = (uint32_t)(SA1Ptr - SA1RegPCS);

    if (SA1RegPCS == IRAM) {
        SA1Stat = (SA1Stat & 0xFFFFFF00) + 1;
    }

    if (SA1RegPCS == (uint8_t*)((uintptr_t)IRAM - 0x3000u)) {
        SA1Stat = (SA1Stat & 0xFFFFFF00) + 2;
    }

    SA1RegPCSSt = (uint32_t)(SA1RegPCS - romdata);
    /* The BW-RAM pointers are bank bases inside SA1RAMArea, so they are stored
       against it. 1.51 stored them against romdata, which only ever worked
       because the two allocations kept a fixed distance within one address
       space; on 64-bit that distance does not fit a dword at all. */
    CurBWPtrSt = (uint32_t)(CurBWPtr - SA1RAMArea);
    SA1BWPtrSt = (uint32_t)(SA1BWPtr - SA1RAMArea);
    SNSBWPtrSt = (uint32_t)(SNSBWPtr - SA1RAMArea);
    SNSPtrSt = SNSRegPCS ? (uint32_t)(SNSPtr - SNSRegPCS) : 0; /* offsets, never read back */
    SNSRegPCSSt = SNSRegPCS ? (uint32_t)(SNSRegPCS - romdata) : 0;
}

/* Bank bases run from -0x6000 to the top of the 128K area. Anything else was
   written by 1.51, where the dword held a difference between two unrelated
   allocations; the reset bank is the best that can be made of it. */
static uint8_t* sa1_bwptr(uint32_t const st)
{
    int32_t const off = (int32_t)st;

    if (off < -0x6000 || off > 0x20000) {
        return SA1RAMArea - 0x6000;
    }

    return SA1RAMArea + off;
}

void RestoreSA1(void)
{
    /* Both offsets are signed: the SA-1 bank base is romdata - 0x8000, and the
       PC can sit below its base. A 32-bit build wrapped around to the right
       address; widening unsigned lands 4GB away. */
    SA1RegPCS = romdata + (int32_t)SA1RegPCSSt;
    CurBWPtr = sa1_bwptr(CurBWPtrSt);
    SA1BWPtr = sa1_bwptr(SA1BWPtrSt);
    SNSBWPtr = sa1_bwptr(SNSBWPtrSt);
    /* SNSPtrSt and SNSRegPCSSt are rewritten on the next SA-1 swap-in. */

    if ((SA1Stat & 0xFF) == 1) {
        SA1RegPCS = IRAM;
    }

    if ((SA1Stat & 0xFF) == 2) {
        SA1RegPCS = (uint8_t*)((uintptr_t)IRAM - 0x3000u);
    }

    SA1Ptr = SA1RegPCS + (int32_t)SA1PtrSt;
}

/* RAM, then the IPL ROM the asm data layout puts straight after it. */
enum { SPC_ADDRESS_BYTES = 0x10000 };

void ResetState(void)
{
    int i;

    /* Offsets from a file, so bound them: a state that puts the SPC700 outside
       its own address space would leave these pointing anywhere. */
    spcPCRam = SPCRAM + (spcPCRamSt < SPC_ADDRESS_BYTES ? spcPCRamSt : 0);
    /* initaddrlSt is the same kind of raw pointer, and the exec loop works the
       bank base out from xpb/xpc on entry, so there is nothing to restore. */
    spcRamDP = SPCRAM + (spcRamDPSt < SPC_ADDRESS_BYTES ? spcRamDPSt : 0);

    for (i = 0; i < 8; i++) {
        uint32_t const off = Voice0BufPtrSt[i];

        Voice0BufPtr[i] = (s2*)((uintptr_t)spcBuffera
            + (off < SPC_BUFFER_BYTES ? off : 0));
    }
}

/* SfxRomBuffer and SfxLastRamAdr are host pointers, so they are pointer-wide.
   The save-state block still carries the dword the file format expects, and
   the two *St slots hold it: an offset from SfxCROM and SfxRAMMem. */
extern uint32_t SfxRomBufferSt, SfxLastRamAdrSt;

static FILE* fhandle;
void CapturePicture(void);

#ifdef ZSNES_DEBUG_HOOKS
/* Set while ZST_ROUNDTRIP is mapping which section a differing byte falls in. */
size_t zst_dbg_off;
int zst_dbg_on;
#endif

#ifdef ZSNES_DEBUG_HOOKS
void zst_mark(char const* label);
void zst_mark(char const* const label)
{
    if (zst_dbg_on)
        fprintf(stderr, "ZST section %-16s ends at %zu\n", label, zst_dbg_off);
}
#endif

/* Which ZSNES wrote a state. 1.51 and ZSNES2 both head their files "V143",
   so only the length separates them: ZSNES2's PPU register run is longer. */
enum zst_origin { ZST_UNKNOWN,
    ZST_ZSNES2,
    ZST_ZSNES2_WIDE, /* the 64-bit 2.3.0/2.3.1 releases */
    ZST_151,
    ZST_V06 };

static size_t zst_body_size(enum zst_origin o);

/* The magic strings live in saveload.h, the one registry of format identity;
   these keep sizeof() working for the body-length arithmetic below. V143
   described its DSP1 section by a memory layout no compiler guarantees, which
   is why V144 exists; both older formats still load. */
#define zst_header_old SL_HDR_V06
#define zst_header_143 SL_HDR_V143
#define zst_header_cur SL_HDR_V144

void calculate_state_sizes(void)
{
    state_size = 0;
    copy_state_data(0, state_size_tally, csm_save_zst_new);
    cur_zst_size = state_size + sizeof(zst_header_cur) - 1;

    state_size = 0;
    copy_state_data(0, state_size_tally, csm_load_zst_143);
    v143_zst_size = state_size + sizeof(zst_header_143) - 1;

    state_size = 0;
    copy_state_data(0, state_size_tally, csm_load_zst_old);
    old_zst_size = state_size + sizeof(zst_header_old) - 1;
#ifdef ZSNES_DEBUG_HOOKS
    /* The four lengths zst_classify picks between, which is all it has to go
       on: two that match would make it load a state as the wrong format. */
    if (getenv("ZSNES_STATE_SIZE")) {
        fprintf(stderr, "ZST BODIES cur=%zu wide=%zu v143=%zu old=%zu thumb=%zu\n",
            zst_body_size(ZST_ZSNES2), zst_body_size(ZST_ZSNES2_WIDE),
            zst_body_size(ZST_151), zst_body_size(ZST_V06),
            sizeof(PrevPicture));
    }
#endif
}

uint32_t current_zst = 0;
uint32_t newest_zst = 0;
time_t newestfiledate;

char* zst_name(void)
{
    static char buffer[7];
    if ((MovieProcessing == MOVIE_PLAYBACK) || (MovieProcessing == MOVIE_RECORD)) {
        sprintf(buffer, "%.2d.zst", (unsigned int)current_zst);
        return (buffer);
    }
    strcpy(buffer, "zst");
    if (current_zst) {
        buffer[2] = (current_zst % 10) + '0';
        if (current_zst > 9) {
            buffer[1] = (current_zst / 10) + '0';
        }
    }
    setextension(ZStateName, buffer);
    return (ZStateName);
}

void zst_determine_newest(void)
{
    struct stat filestat;
    char* zst_path;

    if (MovieInProgress()) {
        mzt_chdir_up();
        zst_path = ZMoviePath;
    } else {
        zst_path = ZSStatePath;
    }

    if (!stat_dir(zst_path, zst_name(), &filestat) && filestat.st_mtime > newestfiledate) {
        newestfiledate = filestat.st_mtime;
        newest_zst = current_zst;
    }
    if (MovieInProgress()) {
        mzt_chdir_down();
    }
}

void zst_init(void)
{
    newestfiledate = 0;

    if (LatestSave) {
        for (current_zst = 0; current_zst < 100; current_zst++) {
            zst_determine_newest();
        }
        current_zst = newest_zst;
        zst_name();
    }
}

int zst_exists(void)
{
    int ret;
    char* zst_path;

    if (MovieInProgress()) {
        mzt_chdir_up();
        zst_path = ZMoviePath;
    } else {
        zst_path = ZSStatePath;
    }

    ret = access_dir(zst_path, zst_name(), F_OK) ? 0 : 1;
    if (MovieInProgress()) {
        mzt_chdir_down();
    }

    return (ret);
}

static bool zst_save_compressed(FILE* fp)
{
    size_t data_size = cur_zst_size - (sizeof(zst_header_cur) - 1);
    uint8_t* buffer = 0;

    bool worked = false;

    if ((buffer = (uint8_t*)malloc(data_size))) {
        unsigned long compressed_size = compressBound(data_size);
        uint8_t* compressed_buffer = 0;

        if ((compressed_buffer = (uint8_t*)malloc(compressed_size))) {
            copy_state_data(buffer, memcpyinc, csm_save_zst_new);
            if (compress2(compressed_buffer, &compressed_size, buffer, data_size, Z_BEST_COMPRESSION) == Z_OK) {
                fwrite3(compressed_size, fp);
                fwrite(compressed_buffer, 1, compressed_size, fp);
                worked = true;
            }
            free(compressed_buffer);
        }
        free(buffer);
    }

    if (!worked) // Compression failed for whatever reason
    {
        fwrite3(cur_zst_size | 0x00800000, fp); // Uncompressed ZST will never break 8MB
    }

    return (worked);
}

/* Which coprocessors this cartridge uses, in the bit order zst_format_check
   sweeps. Stamped into a V2 state and checked on load, so a state from another
   game - whose body happens to be the same length - is refused rather than
   restored over this one. */
static u4 zst_feature_mask(void)
{
    return (u4)((DSP1Enable ? 1u : 0u)
        | (C4Enable ? 2u : 0u)
        | (SFXEnable ? 4u : 0u)
        | (SA1Enable ? 8u : 0u)
        | (SPC7110Enable ? 16u : 0u)
        | (SETAEnable ? 32u : 0u)
        | (DSP4Enable ? 64u : 0u)
        | (MSUEnable ? 128u : 0u));
}

/* Write a standalone V2 (.zst) state: the self-describing envelope, then the
   body, then an optional thumbnail. The body is buffered first so its length
   and CRC can head the file. */
static bool zst_write_v2(FILE* fp, bool thumbnail)
{
    size_t const body_len = cur_zst_size - (sizeof(zst_header_cur) - 1);
    uint8_t* const buffer = (uint8_t*)malloc(body_len ? body_len : 1);
    bool ok = false;

    if (buffer) {
        copy_state_data(buffer, memcpyinc, csm_save_zst_new);
        if (sl_v2_write_header(fp, zst_feature_mask(), (u4)body_len, sl_crc32(buffer, body_len))
            && fwrite(buffer, 1, body_len, fp) == body_len) {
            ok = true;
            if (thumbnail) {
                CapturePicture();
                fwrite(PrevPicture, 1, sizeof(PrevPicture), fp);
            }
        }
        free(buffer);
    }
    return ok;
}

void zst_save(FILE* fp, bool Thumbnail, bool Compress)
{
    PrepareOffset();
    PrepareSaveState();
    unpackfunct();

    if (SFXEnable) {
        SfxRomBufferSt = (uint32_t)(SfxRomBuffer - SfxCROM);
        SfxLastRamAdrSt = (uint32_t)(SfxLastRamAdr - SfxRAMMem);
    }

    if (SA1Enable) {
        SaveSA1(); // Convert SA-1 stuff to standard, non displacement format
    }

    if (!Compress || !zst_save_compressed(fp)) // If we don't want compressed or compression failed
    {
        zst_write_v2(fp, Thumbnail);
    }

    if (SA1Enable) {
        RestoreSA1(); // Convert back SA-1 stuff
    }

    ResetOffset();
    ResetState();
}

/* Concatenate the varargs (terminated by a 0) into buffer, at most buffer_len
   bytes and always null terminated. Returns the length needed; <= buffer_len
   means it all fit. */
static size_t string_merge(char* buffer, size_t buffer_len, ...)
{
    char* s;
    size_t copied = 0, needed = 0;

    va_list ap;
    va_start(ap, buffer_len);

    if (buffer && buffer_len) {
        *buffer = 0;
    }

    while ((s = va_arg(ap, char*))) {
        needed += strlen(s);
        if (buffer && (copied + 1 < buffer_len)) {
            strncpy(buffer + copied, s, buffer_len - copied);
            buffer[buffer_len - 1] = 0;
            copied += strlen(buffer + copied);
        }
    }

    va_end(ap);
    return (needed + 1);
}

static char txtmsg[30];

void set_state_message(char const* prefix, char const* suffix)
{
    char num[3];
    sprintf(num, "%d", (unsigned int)current_zst);
    /* The terminator is fetched with va_arg(ap, char*), so pass a pointer:
       a plain 0 is an int and reading it back as a pointer is undefined. */
    string_merge(txtmsg, sizeof(txtmsg), prefix,
        isextension(ZStateName, "zss") ? "AUTO" : num, suffix, (char*)NULL);

    Msgptr = txtmsg;
    MessageOn = MsgCount;
}

void statesaver(void)
{
    if (MovieProcessing == MOVIE_RECORD) {
        //'Auto increment savestate slot' code
        current_zst += AutoIncSaveSlot;
        current_zst %= 100;

        if (mzt_save(current_zst, !!cbitmode, false)) {
            set_state_message("RR STATE ", " SAVED.");
        } else {
            current_zst += 100 - AutoIncSaveSlot;
            current_zst %= 100;
        }
        return;
    }

    if ((MovieProcessing == MOVIE_PLAYBACK) || (MovieProcessing == MOVIE_DUMPING_NEW)) {
        //'Auto increment savestate slot' code
        current_zst += AutoIncSaveSlot;
        current_zst %= 100;

        if (mzt_save(current_zst, !!cbitmode, true)) {
            set_state_message("RR STATE ", " SAVED.");
        } else {
            current_zst += 100 - AutoIncSaveSlot;
            current_zst %= 100;
        }
        return;
    }

    clim();

    //'Auto increment savestate slot' code
    if (!isextension(ZStateName, "zss")) {
        current_zst += (char)AutoIncSaveSlot;
        current_zst %= 100;
        zst_name();
    }

    if ((fhandle = fopen_dir(ZSStatePath, ZStateName, "wb"))) {
        zst_save(fhandle, !!cbitmode, false);
        fclose(fhandle);

        // Display message onscreen, 'STATE XX SAVED.'
        set_state_message("STATE ", " SAVED.");
    } else {
        // Display message onscreen, 'UNABLE TO SAVE.'
        Msgptr = "UNABLE TO SAVE.";
        MessageOn = MsgCount;

        if (!isextension(ZStateName, "zss")) {
            current_zst += 100 - (char)AutoIncSaveSlot;
            current_zst %= 100;
            zst_name();
        }
    }

    stim();
}

extern uint32_t SfxPBR, SfxROMBR, SfxRAMBR, SfxSCBR;
extern uint8_t ioportval;
extern u1 nexthdma;

static void read_save_state_data(uint8_t** dest, void* data, size_t len)
{
    load_save_size += fread(data, 1, len, fhandle);
}

static bool zst_load_compressed(FILE* fp, size_t compressed_size)
{
    unsigned long data_size = cur_zst_size - (sizeof(zst_header_cur) - 1);
    uint8_t* buffer = 0;
    bool worked = false;

    if ((buffer = (uint8_t*)malloc(data_size))) {
        uint8_t* compressed_buffer = 0;

        if ((compressed_buffer = (uint8_t*)malloc(compressed_size))) {
            IGNORE_RESULT(fread(compressed_buffer, 1, compressed_size, fp));
            if (uncompress(buffer, &data_size, compressed_buffer, compressed_size) == Z_OK) {
                copy_state_data(buffer, memcpyrinc, csm_load_zst_new);
                worked = true;
            }
            free(compressed_buffer);
        }
        free(buffer);
    }
    return (worked);
}

/* Length of the body a given origin writes for this cartridge. */
static size_t zst_body_size(enum zst_origin o)
{
    size_t const hdr = sizeof(zst_header_cur) - 1;
    switch (o) {
    case ZST_ZSNES2:
        return cur_zst_size - hdr;
    case ZST_ZSNES2_WIDE:
        return cur_zst_size - hdr + ZST_WIDE_EXTRA;
    case ZST_151:
        /* v143_zst_size is tallied at this build's layout. Only the PPU register
           file differs on disk: 1.51 wrote ZST_151_PPUREG (3019) of it, and its
           hdmadata is data rather than host pointers, so the tally's
           HDMA_SAVED_BYTES already accounts for the width. The SPC and DSP blocks
           are byte-identical on disk (Voice0BufPtr is stored as a dword offset in
           both), so they need no adjustment. */
        return v143_zst_size - hdr
            - (PHnum2writeppureg - ZST_151_PPUREG) + (sizeof(hdmadata) - HDMA_SAVED_BYTES);
    case ZST_V06:
        return old_zst_size - (sizeof(zst_header_old) - 1);
    default:
        return 0;
    }
}

/* The loader has only a length to tell the formats apart, so two of them
   coming out the same for some cartridge would load a save as the wrong
   format. Sweep the seven chips and every SRAM size and check no pair meets,
   thumbnail included. Returns the number of cartridges that would. */
int zst_format_check(void)
{
    static enum zst_origin const order[] = { ZST_ZSNES2, ZST_ZSNES2_WIDE, ZST_151, ZST_V06 };
    u1 const chips_were[7] = { DSP1Enable, (u1)C4Enable, (u1)SFXEnable,
        (u1)SA1Enable, (u1)SPC7110Enable, (u1)SETAEnable, (u1)DSP4Enable };
    u1 const msu_was = (u1)MSUEnable;
    uint32_t const ramsize_was = ramsize;
    size_t const sizes_were[3] = { cur_zst_size, v143_zst_size, old_zst_size };
    unsigned mask;
    int clashes = 0;

    /* Every shape's own length, to answer the second question below. */
    static size_t shape[256 * 8];
    size_t shapes = 0;

    for (mask = 0; mask < 256u; mask++) {
        unsigned kb;

        DSP1Enable = (mask & 1) != 0;
        C4Enable = (mask & 2) != 0;
        SFXEnable = (mask & 4) != 0;
        SA1Enable = (mask & 8) != 0;
        SPC7110Enable = (mask & 16) != 0;
        SETAEnable = (mask & 32) != 0;
        DSP4Enable = (mask & 64) != 0;
        MSUEnable = (mask & 128) != 0;

        for (kb = 0; kb <= 1024u; kb = kb ? kb * 2u : 16u) {
            size_t i;
            size_t j;

            ramsize = kb * 128u;
            calculate_state_sizes();
            shape[shapes++] = cur_zst_size;
            for (i = 0; i < sizeof(order) / sizeof(*order); i++) {
                for (j = 0; j < i; j++) {
                    size_t const a = zst_body_size(order[i]);
                    size_t const b = zst_body_size(order[j]);

                    if (a == b || a == b + sizeof(PrevPicture)
                        || b == a + sizeof(PrevPicture)) {
                        printf("SELFTEST: FAIL state lengths %u and %u meet at "
                               "chips %02x sram %uK (%zu vs %zu)\n",
                            (unsigned)order[i], (unsigned)order[j], mask, kb, a, b);
                        clashes++;
                    }
                }
            }
        }
    }

    /* And whether one cartridge's own state is the length this build expects
       a 64-bit 2.3.0 state of another to be. Such a file would be read at the
       wrong pointer width: every field after the HDMA block shifts, and the
       restored program counter then points anywhere. */
    {
        size_t i;
        size_t j;

        for (i = 0; i < shapes; i++) {
            for (j = 0; j < shapes; j++) {
                if (shape[i] == shape[j] + ZST_WIDE_EXTRA) {
                    printf("SELFTEST: FAIL a %zu-byte state is also a wide "
                           "%zu-byte one\n",
                        shape[i], shape[j]);
                    clashes++;
                    i = shapes; /* one report is enough */
                    break;
                }
            }
        }
    }

    DSP1Enable = chips_were[0];
    C4Enable = chips_were[1] != 0;
    SFXEnable = chips_were[2] != 0;
    SA1Enable = chips_were[3] != 0;
    SPC7110Enable = chips_were[4] != 0;
    SETAEnable = chips_were[5] != 0;
    DSP4Enable = chips_were[6] != 0;
    MSUEnable = msu_was != 0;
    ramsize = ramsize_was;
    cur_zst_size = sizes_were[0];
    v143_zst_size = sizes_were[1];
    old_zst_size = sizes_were[2];
    return clashes;
}

/* Guess the origin from the header and the file length, allowing for the
   thumbnail some versions append. Only a state at offset 0 is a file we can
   measure; a movie chapter sits partway through a .zmv. */
static enum zst_origin zst_classify(FILE* fp, size_t zst_version, long* extra)
{
    static enum zst_origin const order[] = { ZST_ZSNES2, ZST_ZSNES2_WIDE, ZST_151, ZST_V06 };
    long const pos = ftell(fp);
    long size;
    size_t i;

    *extra = 0;
    if (zst_version == 60) {
        return (ZST_V06);
    }
    /* V144: ours, at either pointer width. V143: ours or 1.51's. */
    if (!cur_zst_size || pos != 0 || fseek(fp, 0, SEEK_END)) {
        return (ZST_ZSNES2);
    }
    size = ftell(fp);
    if (fseek(fp, pos, SEEK_SET) || size < 0) {
        return (ZST_ZSNES2);
    }
    size -= (long)(sizeof(zst_header_cur) - 1);

    for (i = 0; i < sizeof(order) / sizeof(*order); i++) {
        long const want = (long)zst_body_size(order[i]);
        if (size == want || size == want + (long)sizeof(PrevPicture)) {
            *extra = size - want;
            return (order[i]);
        }
    }
    return (ZST_UNKNOWN);
}

bool zst_load(FILE* fp, size_t Compressed)
{
    size_t zst_version = 0;

    if (Compressed) {
        if (!zst_load_compressed(fp, Compressed)) {
            return false;
        }
    } else if (sl_detect(fp) == SL_FMT_V2) {
        /* Self-describing standalone state: the envelope tells us the body's
           length and a CRC over it, and the feature mask that it belongs to
           this cartridge. A wrong length, wrong game, or corrupt body is
           refused here rather than restored into random memory. */
        sl_v2_header h;
        size_t const expect = cur_zst_size - (sizeof(zst_header_cur) - 1);
        uint8_t* buffer;

        if (!sl_v2_read_header(fp, &h)) {
            return false;
        }
        if (h.body_len != expect || h.feature_mask != zst_feature_mask()) {
            return false;
        }
        if (!(buffer = (uint8_t*)malloc(h.body_len ? h.body_len : 1))) {
            return false;
        }
        if (fread(buffer, 1, h.body_len, fp) != h.body_len
            || sl_crc32(buffer, h.body_len) != h.body_crc32) {
            free(buffer);
            return false;
        }
        copy_state_data(buffer, memcpyrinc, csm_load_zst_new);
        free(buffer);
        zst_version = SL_V2_VERSION;
        Totalbyteloaded += h.body_len;
    } else {
        char zst_header_check[sizeof(zst_header_cur) - 1];
        enum zst_origin origin;
        long extra;

        Totalbyteloaded += fread(zst_header_check, 1, sizeof(zst_header_check), fp);

        zst_version = (size_t)sl_legacy_version(zst_header_check);

        if (!zst_version) {
            return false;
        } // Unrecognised header; pre v0.60 saves are no longer loaded

        if (fseek(fp, -(long)sizeof(zst_header_check), SEEK_CUR) == 0) {
            origin = zst_classify(fp, zst_version, &extra);
            IGNORE_RESULT(fseek(fp, (long)sizeof(zst_header_check), SEEK_CUR));
        } else {
            origin = (zst_version == 60) ? ZST_V06 : ZST_ZSNES2;
            extra = 0;
        }
        if (origin == ZST_UNKNOWN) {
            return false;
        }

        /* 1.51/1.43 (V143 from ZSNES itself): its PPU register block is
           translated by zst_151_regmap, and its SPC/DSP blocks share this build's
           layout bar Voice0BufPtr, which the shared path already converts. */
        zst_ppureg_run = (origin == ZST_151) ? ZST_151_PPUREG : 0;
        zst_dspsave_run = (origin == ZST_151) ? ZST_151_DSPSAVE : 0;
        zst_wide_ptrs = (origin == ZST_ZSNES2_WIDE);

        load_save_size = 0;
        fhandle = fp; // Set global file handle
        copy_state_data(0, read_save_state_data,
            (zst_version == 144)       ? csm_load_zst_new
                : (zst_version == 143) ? csm_load_zst_143
                                       : csm_load_zst_old);
        zst_ppureg_run = zst_dspsave_run = 0;
        zst_wide_ptrs = 0;
        Totalbyteloaded += load_save_size;
    }

    if (SFXEnable) {
        SfxCPB = SfxMemTable[(SfxPBR & 0xFF)];
        SfxCROM = SfxMemTable[(SfxROMBR & 0xFF)];
        SfxRAMMem = (uintptr_t)sfxramdata + ((SfxRAMBR & 0xFF) << 16);
        SfxRomBuffer = SfxCROM + SfxRomBufferSt;
        SfxLastRamAdr = SfxRAMMem + SfxLastRamAdrSt;
        SCBRrel = sfxramdata + (SfxSCBR << 10);
    }

    if (SA1Enable) {
        RestoreSA1(); // Convert back SA-1 stuff
        SA1UpdateDPageC();
    }

    if (SDD1Enable) {
        UpdateBanksSDD1();
    }

    // Clear cache check if state loaded
    ClearCacheCheck();

    if (zst_version < 143) // Set new vars which old states did not have
    {
        prevoamptr = 0xFF;
        ioportval = 0xFF;
        spcnumread = 0;
    }

    if (MovieProcessing != MOVIE_RECORD) {
        nexthdma = 0;
    }

    nmiprevaddrl = (zreg)-1; /* restart the NMI-idle window */
    nmiprevaddrh = 0;
    nmirept = 0;

    repackfunct();
    initpitch();
    ResetOffset();
    ResetState();
    /* curexecstate rides in the extra block from V143 on, and its low byte is
       not always what procexecloop would derive: the execution loop clears
       bit 0 while it is parked. Only the older format needs it filled in -
       and a state carrying anything but the four values the loop knows, which
       is a file that is not the state it says it is. */
    if (zst_version < 143 || curexecstate > 3) {
        procexecloop();
    }

    return true;
}

#ifdef ZSNES_DEBUG_HOOKS
/* ZST_ROUNDTRIP=N: at frame N save, load, save, load, save, and compare the
   last two files. Both are taken after a load, since the loader resets a few
   fields on purpose (nexthdma). Reports to stderr and <tmpdir>/zsnes_zst.txt. */
void zst_roundtrip_check(void);

/* Build <tmpdir>/<name> into buf. Fixed /tmp paths collide between users on a
   shared machine, so honour TMPDIR the way the rest of the world does. */
static char const* zst_tmp_path(char* buf, size_t len, char const* name)
{
    char const* dir = getenv("TMPDIR");

    if (!dir || !*dir) {
        dir = "/tmp";
    }
    snprintf(buf, len, "%s/%s", dir, name);
    return buf;
}

void zst_roundtrip_check(void)
{
    char pabuf[PATH_SIZE], pbbuf[PATH_SIZE], rbuf[PATH_SIZE];
    char const* const pa = zst_tmp_path(pabuf, sizeof pabuf, "zsnes_zst_a.zst");
    char const* const pb = zst_tmp_path(pbbuf, sizeof pbbuf, "zsnes_zst_b.zst");
    char const* const pr = zst_tmp_path(rbuf, sizeof rbuf, "zsnes_zst.txt");
    FILE* f;
    long na = 0, nb = 0;
    int ok = 0, loaded = 0;

    if (getenv("ZST_LOADONLY")) {
        /* Compatibility check: load a state written by another build and
           report whether it was accepted. */
        FILE* g = fopen(pa, "rb");
        long fsz = 0;
        int got;
        char const* fit;
        if (g) {
            fseek(g, 0, SEEK_END);
            fsz = ftell(g);
            rewind(g);
        }
        got = g && zst_load(g, 0);
        if (g)
            fclose(g);
        /* Accepting a state only means the header matched. The size says
           whether the body was read the way it was written: every section is
           a fixed length for a given cartridge, so a layout this build
           describes wrongly cannot come out at the right total. */
        long const hdrlen = (long)(sizeof(zst_header_cur) - 1);
        long const v143body = (long)zst_body_size(ZST_151) + hdrlen;

        fit = (fsz == (long)(cur_zst_size + SL_V2_DESC_LEN))                       ? "V2"
            : (fsz == (long)(cur_zst_size + SL_V2_DESC_LEN + sizeof(PrevPicture))) ? "V2+thumb"
            : (fsz == (long)cur_zst_size)                                          ? "V144"
            : (fsz == (long)cur_zst_size + ZST_WIDE_EXTRA)                         ? "V144-WIDE"
            : (fsz == v143body)                                                    ? "V143"
            : (fsz == v143body + (long)sizeof(PrevPicture))                        ? "V143+thumb"
            : (fsz == (long)old_zst_size)                                          ? "V0.6"
                                                                                   : "NO-MATCH";
        {
            char msg[192];
            snprintf(msg, sizeof(msg),
                "LOADONLY %s size=%ld fits=%s (V144=%zu V143=%zu V0.6=%zu)\n",
                got ? "ACCEPTED" : "REJECTED", fsz, fit,
                cur_zst_size, v143_zst_size, old_zst_size);
            fputs(msg, stderr);
            FILE* r = fopen(pr, "wb");
            if (r) {
                fputs(msg, r);
                fclose(r);
            }
        }
        return;
    }
    if ((f = fopen(pb, "wb")) != NULL) { /* get into a loaded state first */
        zst_save(f, false, false);
        fclose(f);
    }
    if ((f = fopen(pb, "rb")) != NULL) {
        loaded = zst_load(f, 0);
        fclose(f);
    }
    zst_dbg_on = 1;
    zst_dbg_off = 0;
    if (loaded && (f = fopen(pa, "wb")) != NULL) {
        zst_save(f, false, false);
        na = ftell(f);
        fclose(f);
    }
    zst_dbg_on = 0;
    if (loaded && (f = fopen(pa, "rb")) != NULL) {
        loaded = zst_load(f, 0);
        fclose(f);
    }
    if (loaded && (f = fopen(pb, "wb")) != NULL) {
        zst_save(f, false, false);
        nb = ftell(f);
        fclose(f);
    }
    if (loaded && na > 0 && na == nb) {
        FILE* a = fopen(pa, "rb");
        FILE* b = fopen(pb, "rb");
        ok = a && b;
        if (ok) {
            long i;
            for (i = 0; i < na; i++)
                if (fgetc(a) != fgetc(b)) {
                    ok = 0;
                    fprintf(stderr, "ZST ROUNDTRIP: first difference at byte %ld\n", i);
                    break;
                }
        }
        if (a)
            fclose(a);
        if (b)
            fclose(b);
    }
    {
        FILE* r = fopen(pr, "wb");
        char const* verdict = !loaded ? "FAIL (load rejected the state)"
            : na != nb                ? "FAIL (sizes differ)"
            : ok                      ? "PASS"
                                      : "FAIL (contents differ)";
        fprintf(stderr, "ZST ROUNDTRIP: %s (%ld vs %ld bytes)\n", verdict, na, nb);
        if (r) {
            fprintf(r, "%s %ld %ld\n", verdict, na, nb);
            fclose(r);
        }
    }
}
#endif

// Wrapper for above
bool zst_compressed_loader(FILE* fp)
{
    size_t data_size = fread3(fp);
    return ((data_size & 0x00800000) ? zst_load(fp, 0) : zst_load(fp, data_size));
}

#define PH65816regsize 36
void zst_sram_load(FILE* fp)
{
    fseek(fp, sizeof(zst_header_cur) - 1 + PH65816regsize + 199635, SEEK_CUR);
    if (spcon) {
        fseek(fp, PHspcsave + PHdspsave + sizeof(DSPMem), SEEK_CUR);
    }
    if (C4Enable) {
        fseek(fp, 8192, SEEK_CUR);
    }
    if (SFXEnable) {
        fseek(fp, PHnum2writesfxreg + 131072, SEEK_CUR);
    }
    if (SA1Enable) {
        fseek(fp, PHnum2writesa1reg, SEEK_CUR);
        IGNORE_RESULT(fread(SA1RAMArea, 1, 131072, fp)); // SA-1 sram
        fseek(fp, 15, SEEK_CUR);
    }
    if (DSP1Enable) {
        fseek(fp, 2874, SEEK_CUR);
    }
    if (SETAEnable) {
        IGNORE_RESULT(fread(setaramdata, 1, 4096, fp));
    } // SETA sram
    if (SPC7110Enable) {
        fseek(fp, PHnum2writespc7110reg + 6, SEEK_CUR);
    }
    if (DSP4Enable) {
        fseek(fp, 1294, SEEK_CUR);
    }
    if (MSUEnable) {
        fseek(fp, 6, SEEK_CUR);
    }
    fseek(fp, 220, SEEK_CUR);
    if (ramsize) {
        IGNORE_RESULT(fread(sram, 1, ramsize, fp));
    } // normal sram
}

void zst_sram_load_compressed(FILE* fp)
{
    size_t compressed_size = fread3(fp);

    if (compressed_size & 0x00800000) {
        zst_sram_load(fp);
    } else {
        unsigned long data_size = cur_zst_size - (sizeof(zst_header_cur) - 1);
        uint8_t* buffer = 0;

        if ((buffer = (uint8_t*)malloc(data_size))) {
            uint8_t* compressed_buffer = 0;
            if ((compressed_buffer = (uint8_t*)malloc(compressed_size))) {
                IGNORE_RESULT(fread(compressed_buffer, 1, compressed_size, fp));
                if (uncompress(buffer, &data_size, compressed_buffer, compressed_size) == Z_OK) {
                    uint8_t* data = buffer + PH65816regsize + 199635;
                    if (spcon) {
                        data += PHspcsave + PHdspsave + sizeof(DSPMem);
                    }
                    if (C4Enable) {
                        data += 8192;
                    }
                    if (SFXEnable) {
                        data += PHnum2writesfxreg + 131072;
                    }
                    if (SA1Enable) {
                        data += PHnum2writesa1reg;
                        memcpyrinc(&data, SA1RAMArea, 131072); // SA-1 sram
                        data += 15;
                    }
                    if (DSP1Enable) {
                        data += 2874;
                    }
                    if (SETAEnable) {
                        memcpyrinc(&data, setaramdata, 4096);
                    } // SETA sram
                    if (SPC7110Enable) {
                        data += PHnum2writespc7110reg + 6;
                    }
                    if (DSP4Enable) {
                        data += 1294;
                    }
                    if (MSUEnable) {
                        data += 6;
                    }
                    data += 220;
                    if (ramsize) {
                        memcpyrinc(&data, sram, ramsize);
                    } // normal sram
                }
                free(compressed_buffer);
            }
            free(buffer);
        }
    }
}

void stateloader(char* statename, bool keycheck, bool xfercheck)
{
    if (keycheck) {
        pressed[1] = 0;
        pressed[KeyLoadState] = 2;
        multchange = 1;
        MessageOn = MsgCount;
    }

    if (MZTForceRTR == RTR_REPLAY_TO_RECORD && (MovieProcessing == MOVIE_PLAYBACK)) {
        MovieRecord();
    } else if (MZTForceRTR == RTR_RECORD_TO_REPLAY && (MovieProcessing == MOVIE_RECORD)) {
        MovieStop();
        MoviePlay();
    }

    switch (MovieProcessing) {
    case MOVIE_PLAYBACK:
        if (mzt_load(current_zst, true)) {
            Msgptr = "CHAPTER LOADED.";
            MessageOn = MsgCount;
        } else {
            set_state_message("UNABLE TO LOAD STATE ", ".");
        }
        return;
    case MOVIE_RECORD:
        if (mzt_load(current_zst, false)) {
            set_state_message("RR STATE ", " LOADED.");

            if (PauseLoad || EMUPause) {
                PauseFrameMode = EMUPause = true;
            }
        } else {
            set_state_message("UNABLE TO LOAD STATE ", ".");
        }
        return;
    case MOVIE_OLD_PLAY: {
        size_t fname_len = strlen(statename);
        setextension(statename, "zmv");
        if (isdigit(CMovieExt)) {
            statename[fname_len - 1] = CMovieExt;
        }
    }
    case MOVIE_ENDING_DUMPING:
    case MOVIE_DUMPING_NEW:
    case MOVIE_DUMPING_OLD:
        return;
        break;
    }

    clim();

    if (!isextension(ZStateName, "zss")) {
        zst_name();
    }

    // Actual state loading code
    if ((fhandle = fopen_dir(ZSStatePath, statename, "rb"))) {
        if (xfercheck) {
            Totalbyteloaded = 0;
        }

        if (zst_load(fhandle, 0)) {
            set_state_message("STATE ", " LOADED."); // 'STATE XX LOADED.'

            if (PauseLoad || EMUPause) {
                PauseFrameMode = EMUPause = true;
            }
        } else {
            set_state_message("STATE ", " TOO OLD."); // 'STATE X TOO OLD.' - I don't think this is always accurate -Nach
        }
        fclose(fhandle);
    } else {
        set_state_message("UNABLE TO LOAD STATE ", "."); // 'UNABLE TO LOAD STATE XX.'
    }

    memset(&Voice0Disable, 1, sizeof(Voice0Disable));

    stim();
}

void debugloadstate(void)
{
    stateloader(ZStateName, 0, 0);
}

void loadstate(void)
{
    stateloader(ZStateName, 1, 0);
}

void loadstate2(void)
{
    stateloader(ZStateName, 0, 1);
}

void LoadSecondState(void)
{
    setextension(ZStateName, "zss");
    loadstate2();
    zst_name();
}

void SaveSecondState(void)
{
    setextension(ZStateName, "zss");
    statesaver();
    zst_name();
}

extern uint8_t CHIPBATT, *sram2;
void SaveCombFile(void);

// Sram saving
void SaveSramData(void)
{
    if (*ZSaveName && (!SRAMSave5Sec || sramb4save)) {
        FILE* fp = 0;
        uint8_t special = 0;
        uint8_t* data_to_save;

        setextension(ZSaveName, "srm");

        if (ramsize && !sramsavedis) {
            if (SFXEnable) {
                data_to_save = (uint8_t*)sfxramdata;
                special = 1;
            } else if (SA1Enable) {
                data_to_save = (uint8_t*)SA1RAMArea;
                special = 1;
            } else if (SETAEnable) {
                data_to_save = (uint8_t*)setaramdata;
                special = 1;
            } else {
                data_to_save = sram;
            }

            if (!special || CHIPBATT) {
                clim();
                if (!nosaveSRAM && (fp = fopen_dir(ZSramPath, ZSaveName, "wb"))) {
                    fwrite(data_to_save, 1, ramsize, fp);
                    fclose(fp);
                }
                if (!nosaveSRAM && *ZSaveST2Name && (fp = fopen_dir(ZSramPath, ZSaveST2Name, "wb"))) {
                    fwrite(sram2, 1, ramsize, fp);
                    fclose(fp);
                }
                stim();
            }
        }
        sramb4save = 0;
    }
    SaveCombFile();
}

extern bool SramExists;
void OpenSramFile(void)
{
    FILE* fp;

    setextension(ZSaveName, "srm");
    if ((fp = fopen_dir(ZSramPath, ZSaveName, "rb"))) {
        IGNORE_RESULT(fread(sram, 1, ramsize, fp));
        fclose(fp);

        SramExists = true;

        if (*ZSaveST2Name && (fp = fopen_dir(ZSramPath, ZSaveST2Name, "rb"))) {
            IGNORE_RESULT(fread(sram2, 1, ramsize, fp));
            fclose(fp);
        }
    } else {
        SramExists = false;
    }
}

/*
SPC File Format - Invented by _Demo_ & zsKnight
Cleaned up by Nach

00000h-00020h - File Header : SNES-SPC700 Sound File Data v0.00 (33 bytes)
00021h-00023h - 0x1a,0x1a,0x1a (3 bytes)
00024h        - 10 (1 byte)
00025h        - PC Register value (1 Word)
00027h        - A Register Value (1 byte)
00028h        - X Register Value (1 byte)
00029h        - Y Register Value (1 byte)
0002Ah        - Status Flags Value (1 byte)
0002Bh        - Stack Register Value (1 byte)
0002Ch-0002Dh - Reserved (2 bytes)
0002Eh-0004Dh - SubTitle/Song Name (32 bytes)
0004Eh-0006Dh - Title of Game (32 bytes)
0006Eh-0007Dh - Name of Dumper (16 bytes)
0007Eh-0009Dh - Comments (32 bytes)
0009Eh-000A1h - Date the SPC was Dumped (4 bytes)
000A2h-000A8h - Reserved (7 bytes)
000A9h-000ACh - Length of SPC in seconds (4 bytes)
000ADh-000AFh - Fade out length in milliseconds (3 bytes)
000B0h-000CFh - Author of Song (32 bytes)
000D0h        - Default Channel Disables (0 = enable, 1 = disable) (1 byte)
000D1h        - Emulator used to dump .spc file (1 byte)
                (0 = UNKNOWN, 1 = ZSNES, 2 = SNES9X)
                (Note : Contact the authors if you're an snes emu author with
                 an .spc capture in order to assign you a number)
000D2h-000FFh - Reserved (46 bytes)
00100h-100FFh - SPCRam (64 KB)
10100h-101FFh - DSPRam (256 bytes)
*/

extern uint8_t spcextraram[64];
extern uint32_t infoloc;

char spcsaved[16];
void savespcdata(void)
{
    size_t fname_len;
    unsigned int i = 0;

    setextension(ZSaveName, "spc");
    fname_len = strlen(ZSaveName);

    while (i < 100) {
        if (i) {
            sprintf(ZSaveName - 1 + fname_len - ((i < 10) ? 0 : 1), "%d", i);
        }
        if (access_dir(ZSpcPath, ZSaveName, F_OK)) {
            break;
        }
        i++;
    }
    if (i < 100) {
        FILE* fp = fopen_dir(ZSpcPath, ZSaveName, "wb");
        if (fp) {
            uint8_t ssdatst[256];
            time_t t = time(0);
            struct tm* lt = localtime(&t);

            // Assemble N/Z flags into P
            spcP &= 0xFD;
            if (!spcNZ) {
                spcP |= 2;
            }
            spcP &= 0x7F;
            if (spcNZ & 0x80) {
                spcP |= 0x80;
            }

            strcpy((char*)ssdatst, "SNES-SPC700 Sound File Data v0.30"); // 00000h - File Header : SNES-SPC700 Sound File Data v0.00
            ssdatst[0x21] = ssdatst[0x22] = ssdatst[0x23] = 0x1a; // 00021h - 0x1a,0x1a,0x1a
            ssdatst[0x24] = 10; // 00024h - 10
            *(uint16_t*)(ssdatst + 0x25) = spcPCRam - SPCRAM; // 00025h - PC Register value (1 Word)
            ssdatst[0x27] = spcA; // 00027h - A Register Value (1 byte)
            ssdatst[0x28] = spcX; // 00028h - X Register Value (1 byte)
            ssdatst[0x29] = spcY; // 00029h - Y Register Value (1 byte)
            ssdatst[0x2A] = spcP; // 0002Ah - Status Flags Value (1 byte)
            ssdatst[0x2B] = spcS; // 0002Bh - Stack Register Value (1 byte)

            ssdatst[0x2C] = 0; // 0002Ch - Reserved
            ssdatst[0x2D] = 0; // 0002Dh - Reserved

            PrepareSaveState();

            memset(ssdatst + 0x2E, 0, 32); // 0002Eh-0004Dh - SubTitle/Song Name
            memset(ssdatst + 0x4E, 0, 32); // 0004Eh-0006Dh - Title of Game
            memcpy(ssdatst + 0x4E, ((uint8_t*)romdata) + infoloc, 21);
            memset(ssdatst + 0x6E, 0, 16); // 0006Eh-0007Dh - Name of Dumper
            memset(ssdatst + 0x7E, 0, 32); // 0007Eh-0009Dh - Comments

            // 0009Eh-000A1h - Date the SPC was Dumped
            ssdatst[0x9E] = lt->tm_mday;
            ssdatst[0x9F] = lt->tm_mon + 1;
            ssdatst[0xA0] = (lt->tm_year + 1900) & 0xFF;
            ssdatst[0xA1] = ((lt->tm_year + 1900) >> 8) & 0xFF;

            memset(ssdatst + 0xA2, 0, 7); // 000A2h-000A8h - Reserved
            memset(ssdatst + 0xA9, 0, 4); // 000A9h-000ACh - Length of SPC in seconds
            memset(ssdatst + 0xAD, 0, 3); // 000ADh-000AFh - Fade out time in milliseconds
            memset(ssdatst + 0xB0, 0, 32); // 000B0h-000CFh - Author of Song

            // Set Channel Disables
            ssdatst[0xD0] = 0; // 000D0h - Default Channel Disables (0 = enable, 1 = disable)
            if (Voice0Disable[0]) {
                ssdatst[0xD0] |= BIT(0);
            }
            if (Voice0Disable[1]) {
                ssdatst[0xD0] |= BIT(1);
            }
            if (Voice0Disable[2]) {
                ssdatst[0xD0] |= BIT(2);
            }
            if (Voice0Disable[3]) {
                ssdatst[0xD0] |= BIT(3);
            }
            if (Voice0Disable[4]) {
                ssdatst[0xD0] |= BIT(4);
            }
            if (Voice0Disable[5]) {
                ssdatst[0xD0] |= BIT(5);
            }
            if (Voice0Disable[6]) {
                ssdatst[0xD0] |= BIT(6);
            }
            if (Voice0Disable[7]) {
                ssdatst[0xD0] |= BIT(7);
            }

            ssdatst[0xD1] = 1; // 000D1h - Emulator used to dump .spc file
            memset(ssdatst + 0xD2, 0, 46); // 000D2h-000FFh - Reserved

            fwrite(ssdatst, 1, sizeof(ssdatst), fp);
            fwrite(SPCRAM, 1, 65536, fp); // 00100h-100FFh - SPCRam
            fwrite(DSPMem, 1, 192, fp); // 10100h-101FFh - DSPRam
            fwrite(spcextraram, 1, 64, fp); // Seems DSPRam is split in two, but I don't get what's going on here
            fclose(fp);

            ResetState();

            sprintf(spcsaved, "%s FILE SAVED.", ZSaveName + fname_len - 3);
        }
    }
}

void SaveGameSpecificInput(void)
{
    if (!*ZSaveName) {
        psr_cfg_run(write_input_vars, ZCfgPath, "zinput.cfg");
    }

    if (GameSpecificInput && *ZSaveName) {
        setextension(ZSaveName, "inp");
        psr_cfg_run(write_input_vars, ZInpPath, ZSaveName);
    }
}

void LoadGameSpecificInput(void)
{
    if (GameSpecificInput && *ZSaveName) {
        psr_cfg_run(read_input_vars, ZCfgPath, "zinput.cfg");

        setextension(ZSaveName, "inp");
        psr_cfg_run(read_input_vars, ZInpPath, ZSaveName);
        ClampKeyBindings();
    }
}
