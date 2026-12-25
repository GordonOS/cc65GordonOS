/*****************************************************************************/
/*                                                                           */
/*                                 coptgos.c                                 */
/*                                                                           */
/*                 GordonOS fork: target-specific peepholes                  */
/*                                                                           */
/* This file is part of the GordonOS fork of cc65 (see NOTICE).              */
/* It is an altered source version and is licensed under the zlib licence    */
/* of the original cc65 distribution.                                        */
/*                                                                           */
/*****************************************************************************/



#include <stdio.h>
#include <string.h>

/* cc65 */
#include "codeent.h"
#include "codeinfo.h"
#include "codeseg.h"
#include "coptgos.h"
#include "reginfo.h"



/*****************************************************************************/
/*                       Known stack helper call results                     */
/*****************************************************************************/



void GosKnownCallOutputs (const CodeEntry* E, RegContents* Out, const RegContents* In)
/* Record register values that the GordonOS runtime stack helpers leave
** behind. The generic code info in codeinfo.c only says which registers are
** changed, not what is known about the new values. Knowing these values lets
** the optimizer drop redundant immediate loads after helper calls.
*/
{
    const char* Name = E->Arg;

    /* Functions that leave Y = 0 and preserve A/X */
    if (strcmp (Name, "pusha") == 0 || strcmp (Name, "pushax") == 0) {
        Out->RegY = 0;
    } else if (strcmp (Name, "pushaFF") == 0) {
        Out->RegY = 0;
        Out->RegX = 0xFF;

    /* Integer constant pushes: A = value, X = 0, Y = 0 */
    } else if (strcmp (Name, "push0") == 0) {
        Out->RegA = 0;
        Out->RegX = 0;
        Out->RegY = 0;
    } else if (strlen (Name) == 5 && strncmp (Name, "push", 4) == 0 &&
               Name[4] >= '1' && Name[4] <= '7') {
        Out->RegA = Name[4] - '0';
        Out->RegX = 0;
        Out->RegY = 0;

    /* Char constant pushes: A = value, Y = 0, X preserved */
    } else if (strlen (Name) == 6 && strncmp (Name, "pushc", 5) == 0 &&
               Name[5] >= '0' && Name[5] <= '2') {
        Out->RegA = Name[5] - '0';
        Out->RegY = 0;

    /* pusha0 = ldx #0; pushax: X = 0, Y = 0, A preserved */
    } else if (strcmp (Name, "pusha0") == 0) {
        Out->RegX = 0;
        Out->RegY = 0;

    /* pushw loads A/X itself and ends in pushax: Y = 0 */
    } else if (strcmp (Name, "pushw") == 0) {
        Out->RegY = 0;

    /* pushwysp/pushw0sp end with iny: Y = 1 */
    } else if (strcmp (Name, "pushwysp") == 0 || strcmp (Name, "pushw0sp") == 0) {
        Out->RegY = 1;

    /* Word/quad loads from the C stack: Y = old Y - 1 / old Y - 3 */
    } else if (strcmp (Name, "ldax0sp") == 0) {
        Out->RegY = 0;
    } else if (strcmp (Name, "ldaxysp") == 0) {
        if (RegValIsKnown (In->RegY)) {
            Out->RegY = (In->RegY - 1) & 0xFF;
        }
    } else if (strcmp (Name, "ldeax0sp") == 0) {
        Out->RegY = 0;
    } else if (strcmp (Name, "ldeaxysp") == 0) {
        if (RegValIsKnown (In->RegY)) {
            Out->RegY = (In->RegY - 3) & 0xFF;
        }

    /* Word/quad stores to the C stack: Y = old Y + 1, A/X preserved */
    } else if (strcmp (Name, "stax0sp") == 0) {
        Out->RegY = 1;
    } else if (strcmp (Name, "staxysp") == 0) {
        if (RegValIsKnown (In->RegY)) {
            Out->RegY = (In->RegY + 1) & 0xFF;
        }

    /* staspidx saves and restores A/X/Y around the indirect store */
    } else if (strcmp (Name, "staspidx") == 0) {
        Out->RegA = In->RegA;
        Out->RegX = In->RegX;
        Out->RegY = In->RegY;

    /* incsp2 preserves Y; incsp3..8 load Y = N and preserve it */
    } else if (strcmp (Name, "incsp2") == 0) {
        Out->RegY = In->RegY;
    } else if (strlen (Name) == 6 && strncmp (Name, "incsp", 5) == 0 &&
               Name[5] >= '3' && Name[5] <= '8') {
        Out->RegY = Name[5] - '0';

    /* subysp uses Y as input and leaves it unchanged */
    } else if (strcmp (Name, "subysp") == 0) {
        Out->RegY = In->RegY;
    }
}





/*****************************************************************************/
/*                       Unused parameter frame removal                      */
/*****************************************************************************/



static int GosFramePushSize (const char* Arg)
/* Return the number of bytes pushed by a prologue push helper, or 0. */
{
    if (strcmp (Arg, "pusha") == 0 ||
        (strlen (Arg) == 6 && strncmp (Arg, "pushc", 5) == 0 &&
         Arg[5] >= '0' && Arg[5] <= '2')) {
        return 1;
    }
    if (strcmp (Arg, "pushax") == 0 || strcmp (Arg, "pusha0") == 0 ||
        strcmp (Arg, "pushaFF") == 0 ||
        strcmp (Arg, "pushw") == 0 || strcmp (Arg, "pushwysp") == 0 ||
        strcmp (Arg, "pushw0sp") == 0 ||
        (strlen (Arg) == 5 && strncmp (Arg, "push", 4) == 0 &&
         Arg[4] >= '0' && Arg[4] <= '7')) {
        return 2;
    }
    if (strcmp (Arg, "pusheax") == 0 || strcmp (Arg, "pushl0") == 0 ||
        strcmp (Arg, "push0ax") == 0) {
        return 4;
    }
    return 0;
}



static int GosIsStackHelper (const char* Arg)
/* True for runtime helpers that read or write the C software stack. */
{
    static const char* const Prefix[] = {
        "push", "pop", "incsp", "decsp", "ldax", "ldeax", "stax", "steax",
        "addeq", "subeq", "lea", "addysp", "subysp", "ldai", "ldau",
        "ldptr1", "tos", "swapstk", "callax", "staxspidx", "staspidx"
    };
    unsigned I;
    for (I = 0; I < sizeof (Prefix) / sizeof (Prefix[0]); ++I) {
        if (strncmp (Arg, Prefix[I], strlen (Prefix[I])) == 0) {
            return 1;
        }
    }
    return 0;
}



unsigned OptGosFrameOpt (CodeSeg* S)
/* For a function whose body never touches the C stack, an entry sequence of
** parameter pushes followed by `jmp incspN` only reserves and then drops an
** unused frame (and pops any caller-pushed arguments). Remove the unused
** pushes and reduce the exit to `jmp incsp(N - pushed)` or `rts` when it
** becomes zero. This is the wrapper/ignored-argument return sequence left
** after other passes.
*/
{
    unsigned PushCount = 0;
    unsigned PushBytes = 0;
    unsigned ExitCount = 0;
    unsigned ExitBytes = 0;
    unsigned I;
    unsigned Count;

    if (S->Func == 0) {
        return 0;
    }

    Count = CS_GetEntryCount (S);
    I = 0;
    while (I < Count) {
        CodeEntry* E = CS_GetEntry (S, I);
        int Size;
        if (E->OPC != OP65_JSR || (Size = GosFramePushSize (E->Arg)) == 0) {
            break;
        }
        if (CE_HasLabel (E)) {
            return 0;
        }
        PushBytes += (unsigned) Size;
        ++PushCount;
        ++I;
    }
    if (PushCount == 0) {
        return 0;
    }

    for (; I < Count; ++I) {
        CodeEntry* E = CS_GetEntry (S, I);
        if (E->Arg != 0 && strstr (E->Arg, "c_sp") != 0) {
            return 0;
        }
        if (E->OPC == OP65_RTS || E->OPC == OP65_RTI) {
            return 0;
        }
        if (E->OPC == OP65_JMP) {
            unsigned N;
            if (sscanf (E->Arg, "incsp%u", &N) != 1 || N < 1 || N > 8) {
                return 0;
            }
            if (ExitCount == 0) {
                ExitBytes = N;
            } else if (ExitBytes != N) {
                return 0;
            }
            ++ExitCount;
            continue;
        }
        if (E->OPC == OP65_JSR && GosIsStackHelper (E->Arg)) {
            return 0;
        }
    }

    if (ExitCount == 0 || ExitBytes < PushBytes ||
        ExitBytes - PushBytes > 8) {
        return 0;
    }

    /* Remove the unused prologue pushes, then rewrite every exit. */
    CS_DelEntries (S, 0, PushCount);

    Count = CS_GetEntryCount (S);
    I = 0;
    while (I < Count) {
        CodeEntry* E = CS_GetEntry (S, I);
        if (E->OPC == OP65_JMP && strncmp (E->Arg, "incsp", 5) == 0) {
            unsigned Rem = ExitBytes - PushBytes;
            CodeEntry* X;
            if (Rem == 0) {
                X = NewCodeEntry (OP65_RTS, AM65_IMP, 0, 0, E->LI);
            } else {
                char Arg[16];
                strcpy (Arg, "incsp");
                Arg[5] = (char) ('0' + Rem);
                Arg[6] = 0;
                X = NewCodeEntry (OP65_JMP, AM65_ABS, Arg, 0, E->LI);
            }
            CS_MoveLabels (S, E, X);
            CS_InsertEntry (S, X, I);
            CS_DelEntry (S, I + 1);
        }
        ++I;
    }

    return PushCount + ExitCount;
}



/*****************************************************************************/
/*                             Peephole pass                                 */
/*****************************************************************************/



unsigned OptGosPeephole (CodeSeg* S)
/* Remove a few conservative redundancies left after the code size passes:
**
**   ora #$00           -> (removed)   when N/Z from A are not used
**   sta X; lda X       -> (removed)   when N/Z from A are not used
**   sta X; lda X; ...  -> sta X; ora #$00 ... when flags are used
**   ldx #imm; txa      -> lda #imm    when X is dead after the pair
**   ldy #imm; tya      -> lda #imm    when Y is dead after the pair
**
** Register info is regenerated after each change, and the scan restarts, so
** the liveness checks always see the current code.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {
        CodeEntry* E0 = CS_GetEntry (S, I);
        CodeEntry* E1 = (I + 1 < CS_GetEntryCount (S)) ? CS_GetEntry (S, I + 1) : 0;

        /* Remove an `ora #$00` whose N/Z flags are not used before they are
        ** overwritten again. A and all other flags are unchanged by it.
        */
        if (E0->OPC == OP65_ORA && E0->AM == AM65_IMM && CE_IsKnownImm (E0, 0) &&
            !CE_HasLabel (E0) &&
            !LoadFlagsUsed (S, I + 1)) {
            CS_DelEntry (S, I);
            ++Changes;
            CS_GenRegInfo (S);
            I = 0;
            continue;
        }

        /* A store immediately followed by a load from the same location:
        ** the register already contains the stored value. Remove the load
        ** when its flags are not used, or replace it with `ora #$00` when
        ** the N/Z flags from the value are needed.
        */
        if (E0->OPC == OP65_STA && E1 != 0 && !CE_HasLabel (E1) &&
            E1->OPC == OP65_LDA && E0->AM == E1->AM &&
            E0->Arg != 0 && E1->Arg != 0 && strcmp (E0->Arg, E1->Arg) == 0) {
            if (!LoadFlagsUsed (S, I + 2)) {
                CS_DelEntry (S, I + 1);
            } else {
                CodeEntry* X = NewCodeEntry (OP65_ORA, AM65_IMM, "$00", 0, E1->LI);
                CS_InsertEntry (S, X, I + 1);
                CS_DelEntry (S, I + 2);
            }
            ++Changes;
            CS_GenRegInfo (S);
            I = 0;
            continue;
        }

        if (E1 != 0 && !CE_HasLabel (E1)) {
            /* ldx #imm; txa -> lda #imm when X is dead after the pair. Both
            ** set A and N/Z to the immediate; the replacement keeps the old
            ** X value, which is allowed because X is not used.
            */
            if (E0->OPC == OP65_LDX && E0->AM == AM65_IMM &&
                CE_IsConstImm (E0) && E1->OPC == OP65_TXA &&
                !RegXUsed (S, I + 2)) {
                CE_ReplaceOPC (E0, OP65_LDA);
                CS_DelEntry (S, I + 1);
                ++Changes;
                CS_GenRegInfo (S);
                I = 0;
                continue;
            }

            /* ldy #imm; tya -> lda #imm when Y is dead after the pair. */
            if (E0->OPC == OP65_LDY && E0->AM == AM65_IMM &&
                CE_IsConstImm (E0) && E1->OPC == OP65_TYA &&
                !RegYUsed (S, I + 2)) {
                CE_ReplaceOPC (E0, OP65_LDA);
                CS_DelEntry (S, I + 1);
                ++Changes;
                CS_GenRegInfo (S);
                I = 0;
                continue;
            }
        }

        ++I;
    }

    return Changes;
}
