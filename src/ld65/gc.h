/*****************************************************************************/
/*                                                                           */
/*                                   gc.h                                    */
/*                                                                           */
/*               GordonOS fork: per-routine segment garbage collection       */
/*                                                                           */
/*****************************************************************************/

#ifndef GC_H
#define GC_H



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



void GCAddRoot (const char* Name);
/* Add an exported symbol name as an explicit GC root (repeatable). */

void GCRun (void);
/* Remove routines/segments not reachable from the startup/fixed roots.
** Used for the gos target when the assembler placed each routine in its own
** qualified segment (BASE__routine). */



/* End of gc.h */

#endif
