/*
 * Rewind bookkeeping, from cpu/execute.asm. Both routines run inside the 65816
 * execute loop with the core's register ABI live - esi the PC pointer, edi the
 * opcode table, ebp the SPC program counter, edx the cycle/flag word - and
 * they *restore* those registers, because a rewind resumes from the ones the
 * saved frame was taken with. Hence the register file is handed over as a
 * block and written in place, the same seam SA1Swap uses.
 */
#include "c_rewind.h"
#include "../types.h"
#include "c_memory.h" /* UpdateDPage */
#include "execute.h" /* pressed */

extern u1 SPCRAM[];
extern opfn* tableA[256];

/* Order of the dwords pushad leaves on the stack, lowest address first. */
enum { R_EDI,
    R_ESI,
    R_EBP,
    R_ESP,
    R_EBX,
    R_EDX,
    R_ECX,
    R_EAX };

extern u4 KeyRewind; /* scancode of the rewind key, 0 when unbound */
extern u1 AllocatedRewindStates;
extern u1 PauseFrameMode;

/* Defined alongside the thunks in cpu/execute.asm; the pause-frame path there
 * writes them too, so they stay in the assembly's .data. */
extern u4 tempedx, tempesi, tempedi, tempebp;
extern u4 RewindTimer, DblRewTimer;

void BackupCVFrame(void);
void RestoreCVFrame(void);
void BackupPauseFrame(void);

/* The slots are four bytes and a pointer is not, so the three pointers travel
   as offsets: the 65816's PC from its bank base, the opcode table from the
   first one, and the SPC700's PC from its RAM. */
void SaveCoreRegisters(zreg const* const r)
{
    tempedx = r[R_EDX];
    tempesi = (u4)(r[R_ESI] - (zreg)(uintptr_t)initaddrl);
    tempedi = (u4)(r[R_EDI] - (zreg)(uintptr_t)tableA);
    tempebp = (u4)(r[R_EBP] - (zreg)(uintptr_t)SPCRAM);
}

void LoadCoreRegisters(zreg* const r)
{
    r[R_EDX] = tempedx;
    r[R_ESI] = (zreg)(uintptr_t)initaddrl + (zreg)(s4)tempesi;
    r[R_EDI] = (zreg)(uintptr_t)tableA + (zreg)(s4)tempedi;
    r[R_EBP] = (zreg)(uintptr_t)SPCRAM + (tempebp & 0xFFFFu);
}

void ProcessRewindC(zreg* const r)
{
    u4 const key = KeyRewind;
    if (pressed[key] != 1)
        return;
    pressed[key] = 2;

    RestoreCVFrame();

    if (PauseFrameMode == 1)
        BackupPauseFrame();

    UpdateDPage();

    LoadCoreRegisters(r);
}

void UpdateRewindC(zreg* const r)
{
    if (AllocatedRewindStates == 0 || KeyRewind == 0)
        return;

    /* The assembly decrements both counters but branches on the flags from the
     * second one, so only RewindTimer reaching zero triggers a backup. */
    --DblRewTimer;
    if (--RewindTimer == 0) {
        SaveCoreRegisters(r);
        BackupCVFrame();
    }

    ProcessRewindC(r);
    UpdateDPage();
}
