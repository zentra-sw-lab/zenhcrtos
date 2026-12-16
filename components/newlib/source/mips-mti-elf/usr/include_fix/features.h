#pragma once

/* Provide a glibc-like <features.h> that delegates to newlib's sys/features.h.
 * This allows shared code to continue including <features.h> regardless of
 * whether it's built on Linux or the RTOS (newlib) toolchain.
 */

#include <sys/features.h>

