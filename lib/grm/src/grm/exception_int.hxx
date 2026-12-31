#ifndef GRM_EXCEPTION_INT_HXX_INCLUDED
#define GRM_EXCEPTION_INT_HXX_INCLUDED

/* ######################### includes ############################################################################### */

#include "error_int.h"


/* ######################### internal interface ##################################################################### */

/* ========================= methods ================================================================================ */

/* ------------------------- exception ------------------------------------------------------------------------------ */

/*!
 * \brief Translate the currently handled exception into a GRM error code.
 *
 * C++ exceptions must never leave a function of the public C interface, because C callers (and the foreign function
 * interfaces of other languages) cannot catch them. Every public function which can run into an exception therefore has
 * a `catch (...)` block which calls this function. It stores the matching error code, which is returned by
 * `grm_get_error_code`, and prints the exception message to stderr.
 *
 * Must only be called from inside a `catch` block.
 *
 * \param[in] function_name The name of the public function, it is part of the printed message.
 * \return The error code which belongs to the exception.
 */
grm_error_t handleException(const char *function_name) noexcept;

#endif /* ifndef GRM_EXCEPTION_INT_HXX_INCLUDED */
