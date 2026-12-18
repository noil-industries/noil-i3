/*
 * vim:ts=4:sw=4:expandtab
 *
 * i3 - an improved tiling window manager
 * © 2009 Michael Stapelberg and contributors (see also: LICENSE)
 *
 */
#include "libi3.h"

#include <string.h>

bool is_debug_build(void) {
    return strcmp(NOIL_I3_BUILD, NOIL_I3_VERSION) != 0;
}
