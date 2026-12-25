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
/*                             Peephole pass                                 */
/*****************************************************************************/



unsigned OptGosPeephole (CodeSeg* S)
/* Remove a few conservative redundancies left after the code size passes:
**
**   ora #$00           -> (removed)   when N/Z from A are not used
**   ldx #imm; txa      -> lda #imm    when X is dead after the pair
**   ldy #imm; tya      -> lda #imm    when Y is dead after the pair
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
                continue;
            }

            /* ldy #imm; tya -> lda #imm when Y is dead after the pair. */
            if (E0->OPC == OP65_LDY && E0->AM == AM65_IMM &&
                CE_IsConstImm (E0) && E1->OPC == OP65_TYA &&
                !RegYUsed (S, I + 2)) {
                CE_ReplaceOPC (E0, OP65_LDA);
                CS_DelEntry (S, I + 1);
                ++Changes;
                continue;
            }
        }

        ++I;
    }

    return Changes;
}
