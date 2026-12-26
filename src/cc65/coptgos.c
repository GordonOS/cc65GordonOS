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

/* common */
#include "xmalloc.h"

/* cc65 */
#include "codeent.h"
#include "codeinfo.h"
#include "codeseg.h"
#include "coptgos.h"
#include "reginfo.h"
#include "opcodes.h"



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

    /* Stack +=/-= helpers leave Y at the high-byte offset */
    } else if (strcmp (Name, "addeqysp") == 0 ||
               strcmp (Name, "subeqysp") == 0) {
        if (RegValIsKnown (In->RegY)) {
            Out->RegY = (In->RegY + 1) & 0xFF;
        }
    } else if (strcmp (Name, "addeq0sp") == 0 ||
               strcmp (Name, "subeq0sp") == 0) {
        Out->RegY = 1;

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

    /* GordonOS local helpers */
    } else if (strcmp (Name, "zero2sp") == 0) {
        Out->RegA = 0;
        Out->RegY = 1;
    } else if (strcmp (Name, "inceqysp") == 0) {
        if (RegValIsKnown (In->RegY)) {
            Out->RegY = (In->RegY + 1) & 0xFF;
        }
    } else if (strcmp (Name, "inceq0sp") == 0) {
        Out->RegY = 1;
    }
}





/*****************************************************************************/
/*                         Local initialisation helpers                      */
/*****************************************************************************/



static void GosReplaceCall (CodeSeg* S, unsigned Start, unsigned Count,
                            const char* Name)
/* Replace Count entries starting at Start with a jsr to Name, moving any
** labels on the first entry to the new call.
*/
{
    CodeEntry* E = CS_GetEntry (S, Start);
    CodeEntry* X = NewCodeEntry (OP65_JSR, AM65_ABS, Name, 0, E->LI);
    CS_MoveLabels (S, E, X);
    CS_InsertEntry (S, X, Start);
    CS_DelEntries (S, Start + 1, Count);
}



unsigned OptGosLocalHelpers (CodeSeg* S)
/* Replace repeated local initialisation idioms with the two small GordonOS
** helpers added for Step 16:
**
**   ldy #$00; tya; sta (c_sp),y; iny; sta (c_sp),y  ->  jsr zero2sp
**   ldx #$00; lda #$01; jsr addeqysp                ->  jsr inceqysp
**   ldx #$00; lda #$01; jsr addeq0sp                ->  jsr inceq0sp
**
** The helpers cost 8 and 9 bytes respectively, so only replace when a
** function has enough sites to make the call sequence smaller: at least two
** zero2sp sites, or at least three += 1 sites. This keeps single-site tasks
** from growing.
*/
{
    typedef struct { unsigned Start; unsigned Count; const char* Name; } Match;
    unsigned Changes = 0;
    unsigned Count = CS_GetEntryCount (S);
    Match* M;
    unsigned NM = 0;
    unsigned NZero = 0;
    unsigned NInc = 0;
    unsigned I;

    if (Count < 4) {
        return 0;
    }
    M = xmalloc (Count * sizeof (Match));

    for (I = 0; I < Count; ++I) {
        CodeEntry* E0 = CS_GetEntry (S, I);
        if (I + 4 < Count) {
            CodeEntry* E1 = CS_GetEntry (S, I + 1);
            CodeEntry* E2 = CS_GetEntry (S, I + 2);
            CodeEntry* E3 = CS_GetEntry (S, I + 3);
            CodeEntry* E4 = CS_GetEntry (S, I + 4);
            if (E0->OPC == OP65_LDY && E0->AM == AM65_IMM &&
                CE_IsKnownImm (E0, 0) && E1->OPC == OP65_TYA &&
                E2->OPC == OP65_STA && E2->AM == AM65_ZP_INDY &&
                E2->Arg != 0 && strcmp (E2->Arg, "c_sp") == 0 &&
                E3->OPC == OP65_INY && E4->OPC == OP65_STA &&
                E4->AM == AM65_ZP_INDY && E4->Arg != 0 &&
                strcmp (E4->Arg, "c_sp") == 0 &&
                !CE_HasLabel (E1) && !CE_HasLabel (E2) &&
                !CE_HasLabel (E3) && !CE_HasLabel (E4)) {
                M[NM].Start = I;
                M[NM].Count = 5;
                M[NM].Name = "zero2sp";
                ++NM;
                ++NZero;
                I += 4;
                continue;
            }
        }
        if (I + 2 < Count) {
            CodeEntry* E1 = CS_GetEntry (S, I + 1);
            CodeEntry* E2 = CS_GetEntry (S, I + 2);
            if (E0->OPC == OP65_LDX && E0->AM == AM65_IMM &&
                CE_IsKnownImm (E0, 0) && E1->OPC == OP65_LDA &&
                E1->AM == AM65_IMM && CE_IsKnownImm (E1, 1) &&
                !CE_HasLabel (E1) && !CE_HasLabel (E2) &&
                E2->OPC == OP65_JSR) {
                if (CE_IsCallTo (E2, "addeqysp") ||
                    CE_IsCallTo (E2, "addeq0sp")) {
                    M[NM].Start = I;
                    M[NM].Count = 3;
                    M[NM].Name = CE_IsCallTo (E2, "addeqysp") ?
                                 "inceqysp" : "inceq0sp";
                    ++NM;
                    ++NInc;
                    I += 2;
                    continue;
                }
            }
        }
    }

    /* Apply matches in reverse order so earlier indices stay valid. Only
    ** use a helper group when its savings exceed the helper's code size
    ** (zero2sp: 2 sites, +1 helpers: 3 sites). */
    for (I = NM; I-- > 0; ) {
        if (strcmp (M[I].Name, "zero2sp") == 0) {
            if (NZero < 2) {
                continue;
            }
        } else if (NInc < 3) {
            continue;
        }
        GosReplaceCall (S, M[I].Start, M[I].Count, M[I].Name);
        ++Changes;
    }

    xfree (M);
    return Changes;
}



/*****************************************************************************/
/*                       Immediate pointer stack stores                      */
/*****************************************************************************/



static int GosPtrArgSym (const CodeEntry* E, int Hi, char* Buf, size_t Size)
/* Extract the symbol name from `<(name)` (Hi=0) or `>(name)` (Hi=1). */
{
    const char* Arg = E->Arg;
    size_t Len;
    if (E->OPC != OP65_LDA || E->AM != AM65_IMM || Arg == 0) {
        return 0;
    }
    if (Hi) {
        if (strncmp (Arg, ">(", 2) != 0) {
            return 0;
        }
    } else {
        if (strncmp (Arg, "<(", 2) != 0) {
            return 0;
        }
    }
    Len = strlen (Arg);
    if (Len < 4 || Arg[Len - 1] != ')' || Len - 2 > Size) {
        return 0;
    }
    Len -= 3;
    memcpy (Buf, Arg + 2, Len);
    Buf[Len] = '\0';
    return 1;
}



unsigned OptGosPointerStore (CodeSeg* S)
/* Shorten a stack slot initialised with an immediate pointer:
**
**   lda #<(sym); ldy #off; sta (c_sp),y; iny; lda #>(sym); sta (c_sp),y
** to
**   lda #<(sym); ldx #>(sym); ldy #off; jsr staxysp
**
** The replacement leaves A as the low byte, X as the high byte and Y as
** off+1 (staxysp), while the original leaves A as the high byte, X unchanged
** and N/Z from the high byte. Only apply it when A, X and N/Z from the
** original sequence are not used afterwards.
*/
{
    unsigned Count = CS_GetEntryCount (S);
    unsigned* Idx;
    unsigned N = 0;
    unsigned I;
    unsigned Changes = 0;

    if (Count < 6) {
        return 0;
    }
    Idx = xmalloc (Count * sizeof (unsigned));
    for (I = 0; I + 5 < Count; ++I) {
        CodeEntry* E0 = CS_GetEntry (S, I);
        CodeEntry* E1 = CS_GetEntry (S, I + 1);
        CodeEntry* E2 = CS_GetEntry (S, I + 2);
        CodeEntry* E3 = CS_GetEntry (S, I + 3);
        CodeEntry* E4 = CS_GetEntry (S, I + 4);
        CodeEntry* E5 = CS_GetEntry (S, I + 5);
        char SymLo[64];
        char SymHi[64];
        if (E1->OPC != OP65_LDY || E1->AM != AM65_IMM ||
            E2->OPC != OP65_STA || E2->AM != AM65_ZP_INDY ||
            E2->Arg == 0 || strcmp (E2->Arg, "c_sp") != 0 ||
            E3->OPC != OP65_INY ||
            E5->OPC != OP65_STA || E5->AM != AM65_ZP_INDY ||
            E5->Arg == 0 || strcmp (E5->Arg, "c_sp") != 0) {
            continue;
        }
        if (CE_HasLabel (E1) || CE_HasLabel (E2) || CE_HasLabel (E3) ||
            CE_HasLabel (E4) || CE_HasLabel (E5)) {
            continue;
        }
        if (!GosPtrArgSym (E0, 0, SymLo, sizeof (SymLo)) ||
            !GosPtrArgSym (E4, 1, SymHi, sizeof (SymHi)) ||
            strcmp (SymLo, SymHi) != 0) {
            continue;
        }
        /* The original sequence's final A, X and N/Z flags must be dead. */
        if (RegAUsed (S, I + 6) || RegXUsed (S, I + 6) ||
            LoadFlagsUsed (S, I + 6)) {
            continue;
        }
        Idx[N++] = I;
        I += 5;
    }

    for (I = N; I-- > 0; ) {
        unsigned Start = Idx[I];
        CodeEntry* E0 = CS_GetEntry (S, Start);
        CodeEntry* E1 = CS_GetEntry (S, Start + 1);
        CodeEntry* E4 = CS_GetEntry (S, Start + 4);
        CodeEntry* N0 = NewCodeEntry (OP65_LDA, AM65_IMM, E0->Arg, 0, E0->LI);
        CodeEntry* N1 = NewCodeEntry (OP65_LDX, AM65_IMM, E4->Arg, 0, E4->LI);
        CodeEntry* N2 = NewCodeEntry (OP65_LDY, AM65_IMM, E1->Arg, 0, E1->LI);
        CodeEntry* N3 = NewCodeEntry (OP65_JSR, AM65_ABS, "staxysp", 0, E0->LI);
        CS_MoveLabels (S, E0, N0);
        CS_DelEntries (S, Start, 6);
        CS_InsertEntry (S, N3, Start);
        CS_InsertEntry (S, N2, Start);
        CS_InsertEntry (S, N1, Start);
        CS_InsertEntry (S, N0, Start);
        ++Changes;
    }

    xfree (Idx);
    return Changes;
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
    if (strcmp (Arg, "push0") == 0 ||
        strcmp (Arg, "pushax") == 0 || strcmp (Arg, "pusha0") == 0 ||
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



static unsigned GosFramePushRegs (const char* Arg)
/* Registers whose value at body entry can differ depending on whether the
** prologue push helper ran. pusha/pushax preserve A and X but leave Y=0;
** pusha0 also clears X; constant/word pushes set more registers. Returning
** the conservative set lets OptGosFrameOpt refuse when the body reads one
** of those incoming values (for example `tya` introduced by the peephole
** from the push's Y=0 side effect).
*/
{
    if (strcmp (Arg, "pusha") == 0 || strcmp (Arg, "pushax") == 0) {
        return REG_Y;
    }
    if (strcmp (Arg, "pusha0") == 0) {
        return REG_X | REG_Y;
    }
    if (strcmp (Arg, "pushaFF") == 0) {
        return REG_X | REG_Y;
    }
    if (strcmp (Arg, "push0") == 0 ||
        (strlen (Arg) == 5 && strncmp (Arg, "push", 4) == 0 &&
         Arg[4] >= '1' && Arg[4] <= '7')) {
        return REG_A | REG_X | REG_Y;
    }
    if (strlen (Arg) == 6 && strncmp (Arg, "pushc", 5) == 0 &&
        Arg[5] >= '0' && Arg[5] <= '2') {
        return REG_A | REG_Y;
    }
    return REG_A | REG_X | REG_Y;
}



static int GosIsStackHelper (const char* Arg)
/* True for runtime helpers that read or write the C software stack. */
{
    static const char* const Prefix[] = {
        "push", "pop", "incsp", "decsp", "ldax", "ldeax", "stax", "steax",
        "addeq", "subeq", "lea", "addysp", "subysp", "ldai", "ldau",
        "ldptr1", "tos", "swapstk", "callax", "staxspidx", "staspidx",
        "inceq", "zero2sp"
    };
    unsigned I;
    for (I = 0; I < sizeof (Prefix) / sizeof (Prefix[0]); ++I) {
        if (strncmp (Arg, Prefix[I], strlen (Prefix[I])) == 0) {
            return 1;
        }
    }
    return 0;
}







unsigned OptGosDeadBlocks (CodeSeg* S)
/* Remove entries that are not reachable from the function entry following
** branches, jumps and fallthrough. Labels on removed entries are dropped by
** CS_DelEntry; unreachable blocks can appear after branch folding. */
{
    unsigned Count = CS_GetEntryCount (S);
    unsigned char* Seen;
    unsigned* Todo;
    unsigned SP = 0;
    unsigned I;
    unsigned Changes = 0;

    if (Count == 0) {
        return 0;
    }
    Seen = xmalloc (Count * sizeof (*Seen));
    Todo = xmalloc (Count * sizeof (*Todo));
    memset (Seen, 0, Count * sizeof (*Seen));
    Seen[0] = 1;
    Todo[SP++] = 0;
    while (SP > 0) {
        CodeEntry* E;
        I = Todo[--SP];
        E = CS_GetEntry (S, I);
        if ((E->Info & OF_RET) != 0) {
            continue;
        }
        if ((E->Info & OF_BRA) != 0) {
            if (E->JumpTo != 0 && E->JumpTo->Owner != 0) {
                unsigned T = CS_GetEntryIndex (S, E->JumpTo->Owner);
                if (T < Count && !Seen[T]) {
                    Seen[T] = 1;
                    Todo[SP++] = T;
                }
            }
        }
        if (!(E->Info & OF_DEAD) && I + 1 < Count && !Seen[I + 1]) {
            Seen[I + 1] = 1;
            Todo[SP++] = I + 1;
        }
    }
    for (I = Count; I-- > 0; ) {
        if (!Seen[I]) {
            CS_DelEntry (S, I);
            ++Changes;
        }
    }
    xfree (Todo);
    xfree (Seen);
    if (Changes) {
        CS_GenRegInfo (S);
    }
    return Changes;
}



unsigned OptGosTailReturn (CodeSeg* S)
/* Tail-return cleanup for a function whose body uses no stack-push helpers:
**   jsr target
**   jmp incspN
** becomes
**   ldy #N; jsr addysp; jmp target
** so the target returns directly to the caller. Targets with stack
** arguments always require a push helper in the body, so those functions
** are skipped conservatively.
*/
{
    unsigned Count = CS_GetEntryCount (S);
    unsigned PrologueEnd = 0;
    unsigned PrologueBytes = 0;
    unsigned I;
    unsigned Changes = 0;

    if (Count < 2) {
        return 0;
    }
    while (PrologueEnd < Count) {
        CodeEntry* E = CS_GetEntry (S, PrologueEnd);
        int Size;
        if (E->OPC == OP65_JSR && E->Arg != 0 &&
            (Size = GosFramePushSize (E->Arg)) != 0) {
            PrologueBytes += (unsigned) Size;
            ++PrologueEnd;
        } else {
            break;
        }
    }
    for (I = PrologueEnd; I < Count; ++I) {
        CodeEntry* E = CS_GetEntry (S, I);
        if (E->OPC == OP65_JSR && E->Arg != 0 &&
            (strncmp (E->Arg, "push", 4) == 0 ||
             strncmp (E->Arg, "decsp", 5) == 0 ||
             strncmp (E->Arg, "subysp", 6) == 0 ||
             strncmp (E->Arg, "addysp", 6) == 0 ||
             strncmp (E->Arg, "incsp", 5) == 0)) {
            return 0;
        }
    }

    /* Walk backwards so replacements do not invalidate earlier indices. */
    for (I = Count; I-- > 1; ) {
        CodeEntry* E = CS_GetEntry (S, I - 1);
        CodeEntry* N = CS_GetEntry (S, I);
        unsigned NBytes;
        char Arg[8];
        if (E->OPC != OP65_JSR || E->Arg == 0 || E->Arg[0] != '_' ||
            N->OPC != OP65_JMP || CE_HasLabel (N) || N->Arg == 0 ||
            sscanf (N->Arg, "incsp%u", &NBytes) != 1 ||
            NBytes == 0 || NBytes > 255 ||
            NBytes != PrologueBytes) {
            continue;
        }
        sprintf (Arg, "$%02X", NBytes);
        CodeEntry* X0 = NewCodeEntry (OP65_LDY, AM65_IMM, Arg, 0, E->LI);
        CodeEntry* X1 = NewCodeEntry (OP65_JSR, AM65_ABS, "addysp", 0, E->LI);
        CodeEntry* X2 = NewCodeEntry (OP65_JMP, AM65_ABS, E->Arg,
                                      E->JumpTo, E->LI);
        CS_MoveLabels (S, E, X0);
        CS_InsertEntry (S, X2, I - 1);
        CS_InsertEntry (S, X1, I - 1);
        CS_InsertEntry (S, X0, I - 1);
        CS_DelEntries (S, I + 2, 2);
        ++Changes;
    }
    if (Changes) {
        CS_GenRegInfo (S);
    }
    return Changes;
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

    /* Removing the pushes changes any incoming register values the pushes
    ** produce (notably Y=0 from pusha/pushax). If the body reads such a
    ** value, either preserve it explicitly (only Y=0 from pusha/pushax is
    ** cheap: one `ldy #0` replaces the whole prologue) or refuse. Incoming
    ** flags are never reconstructed. */
    int NeedY0 = 0;
    {
        unsigned Changed = 0;
        unsigned K;
        for (K = 0; K < PushCount; ++K) {
            Changed |= GosFramePushRegs (CS_GetEntry (S, K)->Arg);
        }
        if (LoadFlagsUsed (S, PushCount)) {
            return 0;
        }
        if ((GetRegInfo (S, PushCount, Changed) & Changed) != 0) {
            if (Changed != REG_Y || CE_HasLabel (CS_GetEntry (S, PushCount))) {
                return 0;
            }
            for (K = 0; K < PushCount; ++K) {
                const char* Arg = CS_GetEntry (S, K)->Arg;
                if (strcmp (Arg, "pusha") != 0 &&
                    strcmp (Arg, "pushax") != 0) {
                    return 0;
                }
            }
            NeedY0 = 1;
        }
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
    if (NeedY0) {
        CodeEntry* Y0 = NewCodeEntry (OP65_LDY, AM65_IMM, "$00", 0,
                                      CS_GetEntry (S, 0)->LI);
        CS_InsertEntry (S, Y0, 0);
    }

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

        /* Conservative basic-block dataflow for stack-local stores:
        **
        ** 1. sta (c_sp),y; ...; lda (c_sp),y  (same offset, A untouched,
        **    no other stack access/call/branch/store between) -> the load
        **    resolves to the value already in A (or ora #$00 for flags).
        ** 2. sta (c_sp),y; ...; sta (c_sp),y  (same offset, no read of the
        **    slot between, no call/branch) -> the first store is dead.
        **
        ** The scan stops at labels, branches, calls and any other stack
        ** access, so branch joins/flags escaping the block are never
        ** affected. Stack slots are accessed only through known Y offsets.
        */
        if (E0->OPC == OP65_STA && E0->AM == AM65_ZP_INDY &&
            E0->Arg != 0 && strcmp (E0->Arg, "c_sp") == 0 &&
            E0->RI != 0 && RegValIsKnown (E0->RI->In.RegY)) {
            int Off = E0->RI->In.RegY;
            unsigned J = I + 1;
            unsigned Count = CS_GetEntryCount (S);
            while (J < Count) {
                CodeEntry* E = CS_GetEntry (S, J);
                if (CE_HasLabel (E) || (E->Info & (OF_BRA | OF_RET)) ||
                    E->OPC == OP65_JSR) {
                    break;
                }
                /* A store to the same stack slot before any read makes the
                ** original store dead (the store does not change A/flags). */
                if (E->OPC == OP65_STA && E->AM == AM65_ZP_INDY &&
                    E->Arg != 0 && strcmp (E->Arg, "c_sp") == 0 &&
                    E->RI != 0 && RegValIsKnown (E->RI->In.RegY)) {
                    if (E->RI->In.RegY == Off && !CE_HasLabel (E0)) {
                        CS_DelEntry (S, I);
                        ++Changes;
                        CS_GenRegInfo (S);
                        I = 0;
                        continue;
                    }
                    ++J;
                    continue;
                }
                if ((E->Use | E->Chg) & (SLV_TOP | SLV_IND | REG_SP)) {
                    break;
                }
                if (E->OPC == OP65_LDA && E->AM == AM65_ZP_INDY &&
                    E->Arg != 0 && strcmp (E->Arg, "c_sp") == 0 &&
                    E->RI != 0 && RegValIsKnown (E->RI->In.RegY) &&
                    E->RI->In.RegY == Off) {
                    /* The load is redundant: A still holds the stored byte
                    ** if nothing between changed A. */
                    if (!LoadFlagsUsed (S, J + 1)) {
                        CS_DelEntry (S, J);
                    } else {
                        CodeEntry* X = NewCodeEntry (OP65_ORA, AM65_IMM,
                                                     "$00", 0, E->LI);
                        CS_InsertEntry (S, X, J);
                        CS_DelEntry (S, J + 1);
                    }
                    ++Changes;
                    CS_GenRegInfo (S);
                    I = 0;
                    continue;
                }
                if (E->Chg & REG_A) {
                    break;
                }
                if (E->Info & OF_STORE) {
                    break;
                }
                ++J;
            }
        }

        /* The same store/load forwarding for zero-page temporaries. */
        if (E0->OPC == OP65_STA && E0->AM == AM65_ZP &&
            E0->Arg != 0) {
            unsigned J = I + 1;
            unsigned Count = CS_GetEntryCount (S);
            while (J < Count) {
                CodeEntry* E = CS_GetEntry (S, J);
                if (CE_HasLabel (E) || (E->Info & (OF_BRA | OF_RET)) ||
                    E->OPC == OP65_JSR) {
                    break;
                }
                if (E->OPC == OP65_LDA && E->AM == AM65_ZP &&
                    E->Arg != 0 && strcmp (E->Arg, E0->Arg) == 0) {
                    if (!LoadFlagsUsed (S, J + 1)) {
                        CS_DelEntry (S, J);
                    } else {
                        CodeEntry* X = NewCodeEntry (OP65_ORA, AM65_IMM,
                                                     "$00", 0, E->LI);
                        CS_InsertEntry (S, X, J);
                        CS_DelEntry (S, J + 1);
                    }
                    ++Changes;
                    CS_GenRegInfo (S);
                    I = 0;
                    continue;
                }
                if ((E->Use | E->Chg) & (SLV_TOP | SLV_IND | REG_SP)) {
                    break;
                }
                if (E->Chg & REG_A) {
                    break;
                }
                if (E->Info & OF_STORE) {
                    break;
                }
                ++J;
            }
        }

        /* Branch folding from the CFG-aware register/flag tracking. RegInfo
        ** merges predecessors at labels, so a branch whose Z/N/C/V flags are
        ** known identically on every path can be folded across block joins.
        */
        if (E0->OPC != OP65_INVALID && (E0->Info & OF_CBRA) != 0 &&
            E0->JumpTo != 0 && E0->RI != 0) {
            unsigned short PF = E0->RI->In.PFlags;
            int ZKnown = PStatesAreKnown (PF, PSTATE_Z);
            int ZVal = ZKnown ? PStatesAreSet (PF, PSTATE_Z) : 0;
            int NKnown = PStatesAreKnown (PF, PSTATE_N);
            int NVal = NKnown ? PStatesAreSet (PF, PSTATE_N) : 0;
            int CKnown = PStatesAreKnown (PF, PSTATE_C);
            int CVal = CKnown ? PStatesAreSet (PF, PSTATE_C) : 0;
            int VKnown = PStatesAreKnown (PF, PSTATE_V);
            int VVal = VKnown ? PStatesAreSet (PF, PSTATE_V) : 0;
            if (ZKnown || NKnown || CKnown || VKnown) {
                bc_t BC = GetBranchCond (E0->OPC);
                int Known = 1;
                int Taken = 0;
                switch (BC) {
                    case BC_EQ: if (ZKnown) Taken = ZVal; else Known = 0; break;
                    case BC_NE: if (ZKnown) Taken = !ZVal; else Known = 0; break;
                    case BC_MI: if (NKnown) Taken = NVal; else Known = 0; break;
                    case BC_PL: if (NKnown) Taken = !NVal; else Known = 0; break;
                    case BC_CC: if (CKnown) Taken = !CVal; else Known = 0; break;
                    case BC_CS: if (CKnown) Taken = CVal; else Known = 0; break;
                    case BC_VC: if (VKnown) Taken = !VVal; else Known = 0; break;
                    case BC_VS: if (VKnown) Taken = VVal; else Known = 0; break;
                    default: Known = 0; break;
                }
                if (Known) {
                    if (Taken) {
                        CE_ReplaceOPC (E0, OP65_JMP);
                    } else {
                        CS_DelEntry (S, I);
                    }
                    ++Changes;
                    CS_GenRegInfo (S);
                    I = 0;
                    continue;
                }
            }
        }

        /* Branch folding when the tested flags are known from a preceding
        ** instruction. The source may be separated by instructions that
        ** preserve C/Z/N/V (stores, transfers), but not by labels, calls,
        ** branches or other flag-changing instructions. */
        if (E1 != 0 && (E1->Info & OF_CBRA) != 0 && E1->JumpTo != 0 &&
            !CE_HasLabel (E1)) {
            unsigned J = I + 1;
            while (J > 0) {
                CodeEntry* Src;
                int ZKnown = 0, ZVal = 0;
                int NKnown = 0, NVal = 0;
                int CKnown = 0, CVal = 0;
                int VKnown = 0, VVal = 0;
                --J;
                Src = CS_GetEntry (S, J);
                if (Src->OPC == OP65_CLC) {
                    CKnown = 1; CVal = 0;
                } else if (Src->OPC == OP65_SEC) {
                    CKnown = 1; CVal = 1;
                } else if (Src->OPC == OP65_CLV) {
                    VKnown = 1; VVal = 0;
                } else if ((Src->OPC == OP65_LDA || Src->OPC == OP65_LDX ||
                            Src->OPC == OP65_LDY) &&
                           Src->AM == AM65_IMM && CE_IsConstImm (Src)) {
                    unsigned V = (unsigned) Src->Num & 0xFF;
                    ZKnown = 1; ZVal = (V == 0);
                    NKnown = 1; NVal = (V & 0x80) != 0;
                } else if ((Src->OPC == OP65_CMP || Src->OPC == OP65_CPX ||
                            Src->OPC == OP65_CPY) &&
                           Src->AM == AM65_IMM && CE_IsConstImm (Src) &&
                           Src->RI != 0 && !CE_HasLabel (Src)) {
                    int Reg = -1;
                    if (Src->OPC == OP65_CMP &&
                        RegValIsKnown (Src->RI->In.RegA)) {
                        Reg = Src->RI->In.RegA;
                    } else if (Src->OPC == OP65_CPX &&
                               RegValIsKnown (Src->RI->In.RegX)) {
                        Reg = Src->RI->In.RegX;
                    } else if (Src->OPC == OP65_CPY &&
                               RegValIsKnown (Src->RI->In.RegY)) {
                        Reg = Src->RI->In.RegY;
                    }
                    if (Reg >= 0) {
                        unsigned Imm = (unsigned) Src->Num & 0xFF;
                        unsigned R = ((unsigned) Reg - Imm) & 0xFF;
                        ZKnown = 1; ZVal = (R == 0);
                        NKnown = 1; NVal = (R & 0x80) != 0;
                        CKnown = 1; CVal = ((unsigned) Reg >= Imm);
                    }
                }
                if (ZKnown || NKnown || CKnown || VKnown) {
                    bc_t BC = GetBranchCond (E1->OPC);
                    int Known = 1;
                    int Taken = 0;
                    switch (BC) {
                        case BC_EQ: if (ZKnown) Taken = ZVal; else Known = 0; break;
                        case BC_NE: if (ZKnown) Taken = !ZVal; else Known = 0; break;
                        case BC_MI: if (NKnown) Taken = NVal; else Known = 0; break;
                        case BC_PL: if (NKnown) Taken = !NVal; else Known = 0; break;
                        case BC_CC: if (CKnown) Taken = !CVal; else Known = 0; break;
                        case BC_CS: if (CKnown) Taken = CVal; else Known = 0; break;
                        case BC_VC: if (VKnown) Taken = !VVal; else Known = 0; break;
                        case BC_VS: if (VKnown) Taken = VVal; else Known = 0; break;
                        default: Known = 0; break;
                    }
                    if (Known) {
                        if (Taken) {
                            CE_ReplaceOPC (E1, OP65_JMP);
                        } else {
                            CS_DelEntry (S, I + 1);
                        }
                        ++Changes;
                        CS_GenRegInfo (S);
                        I = 0;
                        goto NextPeepholeIter;
                    }
                }
                if ((Src->Info & (OF_BRA | OF_RET)) != 0 ||
                    Src->OPC == OP65_JSR ||
                    (Src->Chg & PSTATE_CZVN) != 0 ||
                    CE_HasLabel (Src)) {
                    break;
                }
            }
        }

        /* ldx #0; lda #imm; jsr pushax -> lda #imm; jsr pusha0.  The
        ** pusha0 entry sets X=0 inside the same helper object, so the site
        ** loses a two-byte LDX and keeps the same registers/flags contract. */
        if (I + 2 < CS_GetEntryCount (S) && E0->OPC == OP65_LDX &&
            E0->AM == AM65_IMM && CE_IsKnownImm (E0, 0) && E1 != 0 &&
            !CE_HasLabel (E1) && E1->OPC == OP65_LDA && E1->AM == AM65_IMM &&
            CE_IsConstImm (E1)) {
            CodeEntry* E2 = CS_GetEntry (S, I + 2);
            if (E2->OPC == OP65_JSR && E2->Arg != 0 &&
                strcmp (E2->Arg, "pushax") == 0 &&
                !CE_HasLabel (E2)) {
                /* Only when no other path enters at the pushax: pusha0
                ** forces X=0, while other predecessors may supply X. */
                CodeEntry* X = NewCodeEntry (OP65_LDA, AM65_IMM, E1->Arg,
                                             0, E1->LI);
                CS_MoveLabels (S, E0, X);
                CS_InsertEntry (S, X, I);
                CS_DelEntries (S, I + 1, 2);
                CE_SetArg (CS_GetEntry (S, I + 1), "pusha0");
                ++Changes;
                CS_GenRegInfo (S);
                I = 0;
                continue;
            }
        }

        /* A zero (or canonical) offset load immediately before a stack helper
        ** can use the fixed-offset entry instead.  Both entries live in the
        ** same runtime object, so this removes the two-byte LDY at the site
        ** without adding any library code or cycles. */
        if (E1 != 0 && E0->OPC == OP65_LDY && E0->AM == AM65_IMM &&
            CE_IsConstImm (E0) && E1->OPC == OP65_JSR && E1->Arg != 0) {
            const char* NewName = 0;
            if (CE_IsKnownImm (E0, 0)) {
                if (strcmp (E1->Arg, "addeqysp") == 0) {
                    NewName = "addeq0sp";
                } else if (strcmp (E1->Arg, "subeqysp") == 0) {
                    NewName = "subeq0sp";
                } else if (strcmp (E1->Arg, "staxysp") == 0) {
                    NewName = "stax0sp";
                }
            } else if (CE_IsKnownImm (E0, 1) &&
                       strcmp (E1->Arg, "ldaxysp") == 0) {
                NewName = "ldax0sp";
            } else if (CE_IsKnownImm (E0, 3) &&
                       strcmp (E1->Arg, "pushwysp") == 0) {
                NewName = "pushw0sp";
            }
            if (NewName != 0) {
                CS_MoveLabels (S, E0, E1);
                CE_SetArg (E1, NewName);
                CS_DelEntry (S, I);
                ++Changes;
                CS_GenRegInfo (S);
                I = 0;
                continue;
            }
        }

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

NextPeepholeIter:
        ++I;
    }

    return Changes;
}
