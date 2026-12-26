/*****************************************************************************/
/*                                                                           */
/*                                   gc.c                                    */
/*                                                                           */
/*               GordonOS fork: per-routine segment garbage collection       */
/*                                                                           */
/*  The gos-target assembler places each .proc routine (and its local data)  */
/*  in a qualified segment (CODE__foo, BSS__foo, ...). This pass marks the   */
/*  segments reachable from the startup/fixed roots over symbol references   */
/*  in fragments and deactivates every other segment, so uncalled routines   */
/*  are not laid out or written to the output.                               */
/*                                                                           */
/*****************************************************************************/



#include <stdlib.h>
#include <string.h>

/* common */
#include "exprdefs.h"

/* ld65 */
#include "exports.h"
#include "expr.h"
#include "fragment.h"
#include "gc.h"
#include "objdata.h"
#include "segments.h"
#include "spool.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



/* BFS queue of segments to visit */
static Segment** GCQueue = 0;
static unsigned GCQueueHead = 0;
static unsigned GCQueueTail = 0;
static unsigned GCQueueCap = 0;

/* Explicit root symbol names (--gc-root) */
static Collection GCRootNames = STATIC_COLLECTION_INITIALIZER;

/* Recursion guard for export aliases */
#define GC_MAX_DEPTH 64



/*****************************************************************************/
/*                             Helper functions                              */
/*****************************************************************************/



static int GCIsRootName (const char* Name)
/* Unqualified segments (hand-written/startup/data, names without the
** BASE__routine delimiter) are roots; qualified per-routine segments are
** reached only through references from live code/data. */
{
    return strstr (Name, "__") == 0;
}



static void GCMarkSegment (Segment* S)
/* Mark a segment and append it to the work queue if not yet marked. */
{
    if (S == 0 || S->GCMarked) {
        return;
    }
    S->GCMarked = 1;
    if (GCQueueTail == GCQueueCap) {
        unsigned NewCap = GCQueueCap ? GCQueueCap * 2 : 64;
        GCQueue = realloc (GCQueue, NewCap * sizeof (Segment*));
        GCQueueCap = NewCap;
    }
    GCQueue[GCQueueTail++] = S;
}



static void GCMarkExpr (ExprNode* E, unsigned Depth);



static void GCMarkExport (Export* Exp, unsigned Depth)
/* Follow an export's defining expression (if any). */
{
    if (Exp == 0 || Exp->Expr == 0 || Depth > GC_MAX_DEPTH) {
        return;
    }
    GCMarkExpr (Exp->Expr, Depth + 1);
}



static void GCMarkExpr (ExprNode* E, unsigned Depth)
/* Mark segments referenced by an expression tree. */
{
    if (E == 0 || Depth > GC_MAX_DEPTH) {
        return;
    }
    if (EXPR_IS_LEAF (E->Op)) {
        switch (E->Op) {
            case EXPR_SECTION:
                {
                    Section* Sec = GetExprSection (E);
                    if (Sec != 0) {
                        GCMarkSegment (Sec->Seg);
                    }
                }
                break;
            case EXPR_SEGMENT:
                GCMarkSegment (E->V.Seg);
                break;
            case EXPR_SYMBOL:
                {
                    Import* Imp = GetExprImport (E);
                    if (Imp != 0) {
                        GCMarkExport (Imp->Exp, Depth + 1);
                    }
                }
                break;
            default:
                break;
        }
    } else {
        GCMarkExpr (E->Left, Depth + 1);
        GCMarkExpr (E->Right, Depth + 1);
    }
}



static void GCMarkSegmentRefs (Segment* S)
/* Scan all fragments of all sections in S and mark referenced segments. */
{
    unsigned I;
    for (I = 0; I < CollCount (&S->Sections); ++I) {
        Section* Sec = CollAtUnchecked (&S->Sections, I);
        Fragment* F = Sec->FragRoot;
        while (F != 0) {
            if (F->Expr != 0) {
                GCMarkExpr (F->Expr, 0);
            }
            F = F->Next;
        }
    }
}



void GCAddRoot (const char* Name)
/* Add an explicit exported-symbol root name. */
{
    CollAppend (&GCRootNames, xstrdup (Name));
}



void GCRun (void)
/* Run reachability over segments and deactivate dead ones. */
{
    unsigned I;
    unsigned Count = SegmentCount ();

    /* Seed roots. */
    for (I = 0; I < Count; ++I) {
        Segment* S = SegmentByIndex (I);
        if (S != 0 && S->Size != 0 && GCIsRootName (GetString (S->Name))) {
            GCMarkSegment (S);
        }
    }
    for (I = 0; I < CollCount (&GCRootNames); ++I) {
        const char* Name = CollConstAt (&GCRootNames, I);
        Export* Exp = FindExport (GetStringId (Name));
        if (Exp != 0 && Exp->Expr != 0) {
            GCMarkExport (Exp, 0);
        }
    }

    /* Walk the work queue. */
    while (GCQueueHead < GCQueueTail) {
        Segment* S = GCQueue[GCQueueHead++];
        GCMarkSegmentRefs (S);
    }

    /* Deactivate every segment that was not reached. */
    for (I = 0; I < Count; ++I) {
        Segment* S = SegmentByIndex (I);
        if (S != 0 && !S->GCMarked && S->Size != 0) {
            SegmentDeactivate (S);
        }
    }

    while (CollCount (&GCRootNames) > 0) {
        xfree (CollPop (&GCRootNames));
    }
    free (GCQueue);
    GCQueue = 0;
    GCQueueHead = 0;
    GCQueueTail = 0;
    GCQueueCap = 0;
}
