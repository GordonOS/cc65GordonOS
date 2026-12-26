/*****************************************************************************/
/*                                                                           */
/*                                 coptgos.h                                 */
/*                                                                           */
/*                 GordonOS fork: target-specific peepholes                  */
/*                                                                           */
/* This file is part of the GordonOS fork of cc65 (see NOTICE).              */
/* It is an altered source version and is licensed under the zlib licence    */
/* of the original cc65 distribution.                                        */
/*                                                                           */
/*****************************************************************************/



#ifndef COPTGOS_H
#define COPTGOS_H



/* cc65 */
#include "reginfo.h"



struct CodeEntry;
struct CodeSeg;



unsigned OptGosPeephole (struct CodeSeg* S);
/* GordonOS fork: remove redundant instructions left after the size passes:
** dead flag-only `ora #$00`, and `ldx/ldy #imm; txa/tya` where the source
** register is dead afterwards.
*/

unsigned OptGosLocalHelpers (struct CodeSeg* S);
/* GordonOS fork: replace repeated zero2sp/inceq idioms with the local
** runtime helpers when a function has enough sites to make calls smaller.
*/

unsigned OptGosPointerStore (struct CodeSeg* S);
/* GordonOS fork: shorten immediate pointer stores to the stack into
** lda/ldx/ldy + jsr staxysp when the replaced sequence's results are unused.
*/

unsigned OptGosFrameOpt (struct CodeSeg* S);
/* GordonOS fork: remove an unused parameter prologue and its matching
** `jmp incspN` / turn the exit into `rts` or the remaining argument pop.
*/

unsigned OptGosDeadBlocks (struct CodeSeg* S);
/* GordonOS fork: remove basic blocks unreachable from the function entry
** (after branch folding or other CFG changes).
*/

unsigned OptGosTailReturn (struct CodeSeg* S);
/* GordonOS fork: turn `jsr target; jmp incspN` at a function exit into a
** tail jump after popping the frame with addysp, when no other body push
** helper exists (so the target cannot need stack arguments).
*/

void GosKnownCallOutputs (const struct CodeEntry* E,
                          RegContents* Out,
                          const RegContents* In);
/* GordonOS fork: record register values that the GordonOS stack helpers
** leave behind (for example Y = 0 after pusha/pushax). Only called when
** GosPeephole is enabled.
*/



/* End of coptgos.h */

#endif
