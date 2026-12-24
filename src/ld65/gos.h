/*****************************************************************************/
/*                                                                           */
/*                                   gos.h                                   */
/*                                                                           */
/*                  GordonOS relocatable task binary format                  */
/*                                                                           */
/*               GordonOS fork modification (see NOTICE).                    */
/*                                                                           */
/*****************************************************************************/

#ifndef GOS_H
#define GOS_H



#include "config.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



/* Structure describing the GordonOS binary format */
typedef struct GosDesc GosDesc;



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



GosDesc* NewGosDesc (void);
/* Create a new GordonOS format descriptor */

void FreeGosDesc (GosDesc* D);
/* Free a GordonOS format descriptor */

void GosWriteTarget (GosDesc* D, File* F);
/* Write a GordonOS task/library output file */



/* End of gos.h */

#endif
