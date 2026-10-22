/* Minimal <string.h> for the Zig package, used when the game does not link a
 * libc. The bodies come from compiler_rt (mem*, strlen) and from
 * zig/libc/shim.zig (the rest). */
#ifndef PDA_SHIM_STRING_H
#define PDA_SHIM_STRING_H

#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
void *memchr(const void *p, int c, size_t n);

#endif
