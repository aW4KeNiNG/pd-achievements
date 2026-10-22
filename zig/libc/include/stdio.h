/* Empty <stdio.h> for the Zig package, used when the game does not link a
 * libc: the package needs no stdio function. There is nothing to provide from
 * compiler_rt or zig/libc/shim.zig either. */
#ifndef PDA_SHIM_STDIO_H
#define PDA_SHIM_STDIO_H

#include <stddef.h>

#endif
