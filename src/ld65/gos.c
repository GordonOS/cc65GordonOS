/*****************************************************************************/
/*                                                                           */
/*                                   gos.c                                   */
/*                                                                           */
/*                  GordonOS relocatable task binary format                  */
/*                                                                           */
/*               GordonOS fork modification (see NOTICE).                    */
/*                                                                           */
/*  Emits the 256-byte GordonOS header, the code body, the high-byte fixup   */
/*  table and the $FFFF sentinel in one link. Fixups are derived from the    */
/*  linker expressions: each expression is evaluated at the base layout and  */
/*  at +$100 and +$200 page shifts of the output memory area; a byte that    */
/*  moves by +1 and +2 is a fixup, matching the three-link diff contract.    */
/*                                                                           */
/*****************************************************************************/



#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

/* common */
#include "alignment.h"
#include "check.h"
#include "exprdefs.h"
#include "print.h"
#include "xmalloc.h"

/* ld65 */
#include "config.h"
#include "error.h"
#include "exports.h"
#include "expr.h"
#include "fileio.h"
#include "global.h"
#include "gos.h"
#include "memarea.h"
#include "segments.h"
#include "spool.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



#define GOS_HDR_SIZE        256
#define GOS_HDR_MAGIC       0x4F47      /* "GO" little endian */
#define GOS_HDR_FLAGS       2
#define GOS_HDR_ORIGIN      3
#define GOS_HDR_CODE_SIZE   5
#define GOS_HDR_DATA_SIZE   7
#define GOS_HDR_ZP_BASE     8
#define GOS_HDR_ZP_LEN      9
#define GOS_HDR_LIBMASK     10
#define GOS_HDR_NAME_LEN    13
#define GOS_HDR_ABI         255
#define GOS_NAME_MAX        32
#define GOS_SHIFT           0x100L      /* one pool page */

struct GosDesc {
    unsigned            Undef;          /* Count of undefined externals */
    FILE*               Out;            /* Output file */
    const char*         Filename;       /* Output file name */
    const File*         CfgFile;        /* Config file being written */
    unsigned long*      Fixups;         /* Fixup offsets in the body */
    unsigned long       FixupCount;
    unsigned long       FixupCap;
};



/*****************************************************************************/
/*                             Helper functions                              */
/*****************************************************************************/



static int GosUnresolved (unsigned Name attribute ((unused)), void* D)
/* Called for an unresolved symbol */
{
    ((GosDesc*) D)->Undef++;
    return 0;
}



static int GosGetSym (const char* Name, long* Val)
/* Look up an exported linker symbol; return true when defined */
{
    Export* E = FindExport (GetStringId (Name));
    if (E == 0 || E->Expr == 0) {
        return 0;
    }
    *Val = GetExprVal (E->Expr);
    return 1;
}



static long GosRequireSym (const char* Name)
/* Return a required GordonOS metadata symbol */
{
    long Val;
    if (!GosGetSym (Name, &Val)) {
        Error ("GordonOS format: missing linker symbol `%s'", Name);
    }
    return Val;
}



static long GosOptionalSym (const char* Name, long Default)
/* Return an optional GordonOS metadata symbol */
{
    long Val;
    return GosGetSym (Name, &Val) ? Val : Default;
}



static int GosSegMovable (const Segment* S, const File* F)
/* True when the segment moves with the body page (it lives in the output
** memory area of this file).
*/
{
    return S != 0 && S->MemArea != 0 && S->MemArea->F == F;
}



static long GosExprVal (ExprNode* Expr, long Shift, const File* F)
/* Get an expression value with all addresses in output memory areas shifted
** by Shift pages. Mirrors GetExprVal, adding Shift at movable leaves.
*/
{
    long        Left;
    long        Right;
    long        Val;
    Section*    S;
    Export*     E;
    SegExprDesc D;

    switch (Expr->Op) {

        case EXPR_LITERAL:
            return Expr->V.IVal;

        case EXPR_SYMBOL:
            E = GetExprExport (Expr);
            if (ExportHasMark (E)) {
                CircularRefError (E);
                Val = 0;
            } else {
                MarkExport (E);
                Val = (E->Expr != 0) ? GosExprVal (E->Expr, Shift, F) : 0;
                UnmarkExport (E);
            }
            return Val;

        case EXPR_SECTION:
            S = GetExprSection (Expr);
            Val = (long)(S->Offs + S->Seg->PC);
            if (GosSegMovable (S->Seg, F)) {
                Val += Shift;
            }
            return Val;

        case EXPR_SEGMENT:
            Val = (long)Expr->V.Seg->PC;
            if (GosSegMovable (Expr->V.Seg, F)) {
                Val += Shift;
            }
            return Val;

        case EXPR_MEMAREA:
            Val = (long)Expr->V.Mem->Start;
            if (Expr->V.Mem->F == F) {
                Val += Shift;
            }
            return Val;

        case EXPR_PLUS:
            return GosExprVal (Expr->Left, Shift, F) +
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_MINUS:
            return GosExprVal (Expr->Left, Shift, F) -
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_MUL:
            return GosExprVal (Expr->Left, Shift, F) *
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_DIV:
            Right = GosExprVal (Expr->Right, Shift, F);
            if (Right == 0) {
                Error ("Division by zero");
            }
            return GosExprVal (Expr->Left, Shift, F) / Right;

        case EXPR_MOD:
            Right = GosExprVal (Expr->Right, Shift, F);
            if (Right == 0) {
                Error ("Modulo operation with zero");
            }
            return GosExprVal (Expr->Left, Shift, F) % Right;

        case EXPR_OR:
            return GosExprVal (Expr->Left, Shift, F) |
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_XOR:
            return GosExprVal (Expr->Left, Shift, F) ^
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_AND:
            return GosExprVal (Expr->Left, Shift, F) &
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_SHL:
            return GosExprVal (Expr->Left, Shift, F) <<
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_SHR:
            return GosExprVal (Expr->Left, Shift, F) >>
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_EQ:
            return (GosExprVal (Expr->Left, Shift, F) ==
                    GosExprVal (Expr->Right, Shift, F));

        case EXPR_NE:
            return (GosExprVal (Expr->Left, Shift, F) !=
                    GosExprVal (Expr->Right, Shift, F));

        case EXPR_LT:
            return (GosExprVal (Expr->Left, Shift, F) <
                    GosExprVal (Expr->Right, Shift, F));

        case EXPR_GT:
            return (GosExprVal (Expr->Left, Shift, F) >
                    GosExprVal (Expr->Right, Shift, F));

        case EXPR_LE:
            return (GosExprVal (Expr->Left, Shift, F) <=
                    GosExprVal (Expr->Right, Shift, F));

        case EXPR_GE:
            return (GosExprVal (Expr->Left, Shift, F) >=
                    GosExprVal (Expr->Right, Shift, F));

        case EXPR_BOOLAND:
            return GosExprVal (Expr->Left, Shift, F) &&
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_BOOLOR:
            return GosExprVal (Expr->Left, Shift, F) ||
                   GosExprVal (Expr->Right, Shift, F);

        case EXPR_BOOLXOR:
            return (GosExprVal (Expr->Left, Shift, F) != 0) ^
                   (GosExprVal (Expr->Right, Shift, F) != 0);

        case EXPR_MAX:
            Left  = GosExprVal (Expr->Left, Shift, F);
            Right = GosExprVal (Expr->Right, Shift, F);
            return (Left > Right) ? Left : Right;

        case EXPR_MIN:
            Left  = GosExprVal (Expr->Left, Shift, F);
            Right = GosExprVal (Expr->Right, Shift, F);
            return (Left < Right) ? Left : Right;

        case EXPR_UNARY_MINUS:
            return -GosExprVal (Expr->Left, Shift, F);

        case EXPR_NOT:
            return ~GosExprVal (Expr->Left, Shift, F);

        case EXPR_SWAP:
            Left = GosExprVal (Expr->Left, Shift, F);
            return ((Left >> 8) & 0x00FF) | ((Left << 8) & 0xFF00);

        case EXPR_BOOLNOT:
            return !GosExprVal (Expr->Left, Shift, F);

        case EXPR_BANK:
            GetSegExprVal (Expr->Left, &D);
            if (D.TooComplex) {
                Error ("Argument of .BANK() is too complex");
            }
            if (D.Seg == 0) {
                Error ("Argument of .BANK() isn't a label attached to a segment");
            }
            if (D.Seg->MemArea == 0) {
                Error ("Segment `%s' is referenced by .BANK(),"
                       " but not assigned to a memory area",
                       GetString (D.Seg->Name));
            }
            if (D.Seg->MemArea->BankExpr == 0) {
                Error ("Memory area `%s' is referenced by .BANK(),"
                       " but has no BANK attribute",
                       GetString (D.Seg->MemArea->Name));
            }
            return GetExprVal (D.Seg->MemArea->BankExpr);

        case EXPR_BYTE0:
            return GosExprVal (Expr->Left, Shift, F) & 0xFF;

        case EXPR_BYTE1:
            return (GosExprVal (Expr->Left, Shift, F) >> 8) & 0xFF;

        case EXPR_BYTE2:
            return (GosExprVal (Expr->Left, Shift, F) >> 16) & 0xFF;

        case EXPR_BYTE3:
            return (GosExprVal (Expr->Left, Shift, F) >> 24) & 0xFF;

        case EXPR_WORD0:
            return GosExprVal (Expr->Left, Shift, F) & 0xFFFF;

        case EXPR_WORD1:
            return (GosExprVal (Expr->Left, Shift, F) >> 16) & 0xFFFF;

        case EXPR_FARADDR:
            return GosExprVal (Expr->Left, Shift, F) & 0xFFFFFF;

        case EXPR_DWORD:
            return GosExprVal (Expr->Left, Shift, F) & 0xFFFFFFFF;

        case EXPR_NEARADDR:
            return GosExprVal (Expr->Left, Shift, F) & 0xFFFF;

        default:
            Internal ("Unknown expression Op type: %u", Expr->Op);
            return 0;
    }
}



static void GosAddFixup (GosDesc* D, unsigned long Offs)
/* Record one fixup offset in the body */
{
    if (Offs > 0xFFFFUL) {
        Error ("GordonOS format: fixup offset $%04lX is outside 16 bits", Offs);
    }
    if (D->FixupCount == D->FixupCap) {
        D->FixupCap = D->FixupCap ? D->FixupCap * 2 : 64;
        D->Fixups = xrealloc (D->Fixups, D->FixupCap * sizeof (D->Fixups[0]));
    }
    D->Fixups[D->FixupCount++] = Offs;
}



static unsigned GosWriteExpr (ExprNode* E, int Signed, unsigned Size,
                              unsigned long Offs attribute ((unused)),
                              void* Data)
/* Called from SegWrite for an expression. Writes the base value and records
** every byte that shifts by +1 page (and +2 two pages) as a fixup.
*/
{
    static const unsigned long U_Hi[4] = {
        0x000000FFUL, 0x0000FFFFUL, 0x00FFFFFFUL, 0xFFFFFFFFUL
    };
    static const long S_Hi[4] = {
        0x0000007FL, 0x00007FFFL, 0x007FFFFFL, 0x7FFFFFFFL
    };
    static const long S_Lo[4] = {
        ~0x0000007FL, ~0x00007FFFL, ~0x007FFFFFL, ~0x7FFFFFFFL
    };
    GosDesc* D = (GosDesc*) Data;
    long V0;
    long V1;
    long V2;
    unsigned long Pos;
    unsigned B;

    CHECK (Size >= 1 && Size <= 4);

    V0 = GosExprVal (E, 0, D->CfgFile);
    V1 = GosExprVal (E, GOS_SHIFT, D->CfgFile);
    V2 = GosExprVal (E, GOS_SHIFT * 2, D->CfgFile);

    /* Match SegWriteConstExpr's range check */
    if (Signed) {
        if (V0 > S_Hi[Size-1] || V0 < S_Lo[Size-1]) {
            return SEG_EXPR_RANGE_ERROR;
        }
    } else if (((unsigned long) V0) > U_Hi[Size-1]) {
        return SEG_EXPR_RANGE_ERROR;
    }

    Pos = (unsigned long) ftell (D->Out);
    if (Pos < GOS_HDR_SIZE) {
        Internal ("GordonOS format: expression written before the header");
    }
    Pos -= GOS_HDR_SIZE;

    for (B = 0; B < Size; ++B) {
        unsigned char B0 = (unsigned char) (((unsigned long) V0) >> (8 * B));
        unsigned char B1 = (unsigned char) (((unsigned long) V1) >> (8 * B));
        unsigned char B2 = (unsigned char) (((unsigned long) V2) >> (8 * B));
        unsigned char D1 = (unsigned char) (B1 - B0);
        unsigned char D2 = (unsigned char) (B2 - B0);
        if (D1 == 1) {
            if (D2 != 2) {
                Error ("GordonOS format: byte at $%04lX moves by 1 but not 2 "
                       "pages (%02X/%02X/%02X)", Pos + B, B0, B1, B2);
            }
            GosAddFixup (D, Pos + B);
        } else if (D1 != 0 || D2 != 0) {
            Error ("GordonOS format: byte at $%04lX is not position "
                   "independent (%02X/%02X/%02X)", Pos + B, B0, B1, B2);
        }
    }

    /* Write the base value */
    WriteVal (D->Out, (unsigned long) V0, Size);
    return SEG_EXPR_OK;
}



static void GosWriteMem (GosDesc* D, MemoryArea* M)
/* Write the body bytes of the one output memory area */
{
    unsigned I;
    unsigned long Addr = M->Start;
    unsigned long Written;

    for (I = 0; I < CollCount (&M->SegList); ++I) {

        int DoWrite;
        SegDesc* S = CollAtUnchecked (&M->SegList, I);

        Print (stdout, 1, "    Writing '%s'\n", GetString (S->Name));

        DoWrite = (S->Flags & SF_BSS) == 0      &&
                   S->Load == M                 &&
                   S->Seg->Dumped == 0;

        if (S->Run == M) {
            if (S->Flags & SF_ALIGN) {
                unsigned long NewAddr = AlignAddr (Addr, S->RunAlignment);
                if (DoWrite || (M->Flags & MF_FILL) != 0) {
                    WriteMult (D->Out, M->FillVal, NewAddr - Addr);
                }
                Addr = NewAddr;
            } else if (S->Flags & (SF_OFFSET | SF_START)) {
                unsigned long NewAddr = S->Addr;
                if (S->Flags & SF_OFFSET) {
                    NewAddr += M->Start;
                }
                if (DoWrite || (M->Flags & MF_FILL) != 0) {
                    if (S->Flags & SF_OVERWRITE) {
                        unsigned long FileLength;
                        unsigned long SeekTarget = NewAddr - M->Start + M->FileOffs;
                        fseek (D->Out, 0, SEEK_END);
                        FileLength = (unsigned long) ftell (D->Out);
                        if (SeekTarget > FileLength) {
                            WriteMult (D->Out, M->FillVal, SeekTarget - FileLength);
                        }
                        fseek (D->Out, (long) (NewAddr - M->Start + M->FileOffs),
                               SEEK_SET);
                    } else {
                        WriteMult (D->Out, M->FillVal, NewAddr - Addr);
                    }
                }
                Addr = NewAddr;
            }
        } else if (S->Load == M) {
            if (S->Flags & SF_ALIGN_LOAD) {
                unsigned long NewAddr = AlignAddr (Addr, S->LoadAlignment);
                if (DoWrite || (M->Flags & MF_FILL) != 0) {
                    WriteMult (D->Out, M->FillVal, NewAddr - Addr);
                }
                Addr = NewAddr;
            }
        }

        if (DoWrite) {
            unsigned long P = (unsigned long) ftell (D->Out);
            SegWrite (D->Filename, D->Out, S->Seg, GosWriteExpr, D);
            if ((unsigned long) ftell (D->Out) - P != S->Seg->Size) {
                Internal ("GordonOS format: segment `%s' wrote %lu bytes, "
                          "expected %lu", GetString (S->Name),
                          (unsigned long) ftell (D->Out) - P, S->Seg->Size);
            }
            if (S->Flags & SF_OVERWRITE) {
                fseek (D->Out, 0, SEEK_END);
            }
        } else if (M->Flags & MF_FILL) {
            WriteMult (D->Out, S->Seg->FillVal, S->Seg->Size);
        }

        if (S->Load == M) {
            S->Seg->Dumped = 1;
        }
        Addr += S->Seg->Size;
    }

    Written = (unsigned long) ftell (D->Out) - GOS_HDR_SIZE;
    if ((M->Flags & MF_FILL) != 0 && Written < M->FillLevel) {
        WriteMult (D->Out, M->FillVal, M->FillLevel - Written);
    }
}



static void GosPut16 (unsigned char* Buf, unsigned Offs, unsigned long Val)
/* Write a 16-bit little-endian value into the header */
{
    Buf[Offs]     = (unsigned char) (Val & 0xFF);
    Buf[Offs + 1] = (unsigned char) ((Val >> 8) & 0xFF);
}



/*****************************************************************************/
/*                            Format descriptor                              */
/*****************************************************************************/



GosDesc* NewGosDesc (void)
/* Create a new GordonOS format descriptor */
{
    GosDesc* D = xmalloc (sizeof (GosDesc));
    D->Undef      = 0;
    D->Out        = 0;
    D->Filename   = 0;
    D->CfgFile    = 0;
    D->Fixups     = 0;
    D->FixupCount = 0;
    D->FixupCap   = 0;
    return D;
}



void FreeGosDesc (GosDesc* D)
/* Free a GordonOS format descriptor */
{
    xfree (D->Fixups);
    xfree (D);
}



void GosWriteTarget (GosDesc* D, File* F)
/* Write a GordonOS task or library binary */
{
    unsigned I;
    MemoryArea* M;
    long Flags;
    long DataSize;
    long ZpBase;
    long ZpLen;
    long LibMask;
    long Abi;
    long NameLen;
    unsigned char Name[GOS_NAME_MAX];
    unsigned long Origin;
    unsigned long CodeSize;
    unsigned long FixupOffs;
    unsigned char Hdr[GOS_HDR_SIZE];

    D->CfgFile = F;

    D->Undef = 0;
    CheckUnresolvedImports (GosUnresolved, D);
    if (D->Undef > 0) {
        Error ("%u unresolved external(s) found - cannot create output file",
               D->Undef);
    }

    if (CollCount (&F->MemoryAreas) != 1) {
        Error ("GordonOS format expects exactly one output memory area in the file");
    }
    M = CollAtUnchecked (&F->MemoryAreas, 0);
    if (M->Start < GOS_HDR_SIZE) {
        Error ("GordonOS format: memory area `%s' starts at $%04lX, below the header",
               GetString (M->Name), M->Start);
    }
    Origin = M->Start - GOS_HDR_SIZE;
    if (Origin > 0xFFFFUL) {
        Error ("GordonOS format: origin $%04lX does not fit 16 bits", Origin);
    }

    Flags    = GosRequireSym ("__GOS_HDR_FLAGS__");
    DataSize = GosOptionalSym ("__GOS_HDR_DATA_SIZE__", 0);
    ZpBase   = GosOptionalSym ("__GOS_HDR_ZP_BASE__", 0);
    ZpLen    = GosOptionalSym ("__GOS_HDR_ZP_LEN__", 0);
    LibMask  = GosOptionalSym ("__GOS_HDR_LIBMASK__", 0);
    Abi      = GosRequireSym ("__GOS_HDR_ABI__");
    NameLen  = GosRequireSym ("__GOS_HDR_NAME_LEN__");

    if (NameLen < 0 || NameLen > GOS_NAME_MAX) {
        Error ("GordonOS format: name length %ld is outside 0..%d",
               NameLen, GOS_NAME_MAX);
    }
    if (GOS_HDR_NAME_LEN + 1 + NameLen + 4 > GOS_HDR_ABI) {
        Error ("GordonOS format: header does not fit the 256-byte page");
    }
    for (I = 0; I < (unsigned) NameLen; ++I) {
        char Sym[32];
        long ByteVal;
        sprintf (Sym, "__GOS_HDR_NAME%u__", I);
        ByteVal = GosRequireSym (Sym);
        Name[I] = (unsigned char) (ByteVal & 0xFF);
    }
    if (Flags < 0 || Flags > 0xFF ||
        DataSize < 0 || DataSize > 0xFF ||
        ZpBase < 0 || ZpBase > 0xFF ||
        ZpLen < 0 || ZpLen > 0xFF ||
        LibMask < 0 || LibMask > 0xFFFFFF ||
        Abi < 0 || Abi > 0xFF) {
        Error ("GordonOS format: header metadata value is out of range");
    }

    D->Filename = GetString (F->Name);
    D->Out = fopen (D->Filename, "wb");
    if (D->Out == 0) {
        Error ("Cannot open `%s': %s", D->Filename, strerror (errno));
    }
    Print (stdout, 1, "Opened `%s'...\n", D->Filename);

    /* Reserve the header page; the body follows it at file offset 256 */
    WriteMult (D->Out, 0, GOS_HDR_SIZE);
    D->FixupCount = 0;
    GosWriteMem (D, M);

    CodeSize = (unsigned long) ftell (D->Out) - GOS_HDR_SIZE;
    if (CodeSize > 0xFFFFUL || GOS_HDR_SIZE + CodeSize > 0xFFFFUL) {
        Error ("GordonOS format: code size %lu is too large", CodeSize);
    }
    if (CodeSize != M->FillLevel) {
        Error ("GordonOS format: wrote %lu body bytes, memory area fill level is %lu",
               CodeSize, M->FillLevel);
    }
    FixupOffs = GOS_HDR_SIZE + CodeSize;
    if (D->FixupCount > 0xFFFFUL) {
        Error ("GordonOS format: %lu fixups do not fit the 16-bit count",
               D->FixupCount);
    }
    if (GOS_HDR_SIZE + CodeSize + 2 * D->FixupCount + 2 > 0xFFFFUL) {
        Error ("GordonOS format: fixup offset/size exceeds 16 bits");
    }

    /* Fixup offsets must be strictly increasing within the body */
    for (I = 0; I < D->FixupCount; ++I) {
        if (D->Fixups[I] >= CodeSize) {
            Error ("GordonOS format: fixup offset $%04lX is outside the body",
                   D->Fixups[I]);
        }
        if (I > 0 && D->Fixups[I] <= D->Fixups[I-1]) {
            Error ("GordonOS format: fixup offsets are not increasing");
        }
        Write16 (D->Out, (unsigned) D->Fixups[I]);
    }
    Write16 (D->Out, 0xFFFF);

    /* Build and write the header page */
    memset (Hdr, 0, sizeof (Hdr));
    GosPut16 (Hdr, 0, GOS_HDR_MAGIC);
    Hdr[GOS_HDR_FLAGS]     = (unsigned char) Flags;
    GosPut16 (Hdr, GOS_HDR_ORIGIN, Origin);
    GosPut16 (Hdr, GOS_HDR_CODE_SIZE, CodeSize);
    Hdr[GOS_HDR_DATA_SIZE] = (unsigned char) DataSize;
    Hdr[GOS_HDR_ZP_BASE]   = (unsigned char) ZpBase;
    Hdr[GOS_HDR_ZP_LEN]    = (unsigned char) ZpLen;
    Hdr[GOS_HDR_LIBMASK]      = (unsigned char) (LibMask & 0xFF);
    Hdr[GOS_HDR_LIBMASK + 1]  = (unsigned char) ((LibMask >> 8) & 0xFF);
    Hdr[GOS_HDR_LIBMASK + 2]  = (unsigned char) ((LibMask >> 16) & 0xFF);
    Hdr[GOS_HDR_NAME_LEN]  = (unsigned char) NameLen;
    for (I = 0; I < (unsigned) NameLen; ++I) {
        Hdr[GOS_HDR_NAME_LEN + 1 + I] = Name[I];
    }
    GosPut16 (Hdr, GOS_HDR_NAME_LEN + 1 + NameLen, D->FixupCount);
    GosPut16 (Hdr, GOS_HDR_NAME_LEN + 3 + NameLen, FixupOffs);
    Hdr[GOS_HDR_ABI] = (unsigned char) Abi;

    if (fseek (D->Out, 0, SEEK_SET) != 0) {
        Error ("Cannot seek in `%s': %s", D->Filename, strerror (errno));
    }
    WriteData (D->Out, Hdr, GOS_HDR_SIZE);

    if (fclose (D->Out) != 0) {
        Error ("Cannot write to `%s': %s", D->Filename, strerror (errno));
    }
    F->Size = GOS_HDR_SIZE + CodeSize + 2 * D->FixupCount + 2;

    D->Out      = 0;
    D->Filename = 0;
    D->CfgFile  = 0;
}
