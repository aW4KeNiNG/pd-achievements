/* Minimal <stdlib.h> for the Zig package, used when the game does not link a
 * libc. The bodies come from zig/libc/shim.zig (compiler_rt provides none of
 * these). */
#ifndef PDA_SHIM_STDLIB_H
#define PDA_SHIM_STDLIB_H

#include <stddef.h>

long strtol(const char *s, char **endptr, int base);
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));

#endif
