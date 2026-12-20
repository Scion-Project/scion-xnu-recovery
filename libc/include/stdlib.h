/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_STDLIB_H
#define SXR_STDLIB_H
#include <stddef.h>
void *malloc(size_t n);
void *calloc(size_t n, size_t m);
void *realloc(void *p, size_t n);
void free(void *p);
unsigned long long strtoull(const char *s, char **end, int base);
long strtol(const char *s, char **end, int base);
int atoi(const char *s);
int abs(int v);
void exit(int code) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));
#endif
