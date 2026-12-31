#ifndef GRM_GR_STATE_GUARD_INT_HXX_INCLUDED
#define GRM_GR_STATE_GUARD_INT_HXX_INCLUDED

/* ######################### includes ############################################################################### */

#include "gr.h"


/* ######################### internal interface ##################################################################### */

/* ========================= classes ================================================================================ */

/* ------------------------- gr state guard ------------------------------------------------------------------------- */

/*!
 * \brief Save the GR state and restore it at the end of the scope, even if the scope is left by an exception.
 *
 * GR can only store a small number of states, so a missing `gr_restorestate` call breaks all following plots.
 */
class GrStateGuard
{
public:
  GrStateGuard() { gr_savestate(); }
  ~GrStateGuard() { gr_restorestate(); }
  GrStateGuard(const GrStateGuard &) = delete;
  GrStateGuard &operator=(const GrStateGuard &) = delete;
};

#endif /* ifndef GRM_GR_STATE_GUARD_INT_HXX_INCLUDED */
