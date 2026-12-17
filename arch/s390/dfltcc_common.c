/* dfltcc_common.c - Runtime control for IBM Z DFLTCC acceleration.
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#ifdef HAVE_SECURE_GETENV
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE
#  endif
#endif

#include "zbuild.h"
#include "dfltcc_common.h"

#include <stdlib.h>
#include <string.h>

int Z_INTERNAL PREFIX(dfltcc_enabled) = DFLTCC_ENABLED;

#ifdef DFLTCC_ENV
static void __attribute__((constructor)) dfltcc_init_env(void) {
    const char *dfltcc_env_value = NULL;
    const char *source_date_epoch = NULL;

#  ifdef HAVE_SECURE_GETENV
    dfltcc_env_value = secure_getenv("DFLTCC");
    source_date_epoch = secure_getenv("SOURCE_DATE_EPOCH");
#  else
    dfltcc_env_value = getenv("DFLTCC");
    source_date_epoch = getenv("SOURCE_DATE_EPOCH");
#  endif

    if (source_date_epoch != NULL)
        PREFIX(dfltcc_enabled) = 0;
    else if (dfltcc_env_value != NULL)
        PREFIX(dfltcc_enabled) = strcmp(dfltcc_env_value, "0") != 0;
    else
        PREFIX(dfltcc_enabled) = DFLTCC_ENABLED;
}
#endif
