/* SPDX-License-Identifier: MIT-0 */
/* Formatting only (no FILE streams but the three the recovery prints to): %d %i %u %x %X %c %s %p %%, with
 * l, ll, z, width, '0', '-' and precision. */
#ifndef SXR_STDIO_H
#define SXR_STDIO_H
#include <stddef.h>
#include <stdarg.h>
typedef struct sxr_file { int fd; } FILE;
extern FILE *stdout, *stderr;
int vsnprintf(char *b, size_t n, const char *fmt, va_list ap);
int snprintf(char *b, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int sprintf(char *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int fprintf(FILE *f, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int dprintf(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
