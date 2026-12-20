/* SPDX-License-Identifier: MIT-0 */
#include <string.h>
#include <stdint.h>

void *memcpy(void *d, const void *s, size_t n)
{
	uint8_t *a = d;
	const uint8_t *b = s;
	if (((uintptr_t)a | (uintptr_t)b) % 8 == 0) {
		for (; n >= 8; n -= 8, a += 8, b += 8) *(uint64_t *)(void *)a = *(const uint64_t *)(const void *)b;
	}
	while (n--) *a++ = *b++;
	return d;
}

void *memmove(void *d, const void *s, size_t n)
{
	uint8_t *a = d;
	const uint8_t *b = s;
	if (a == b || n == 0) return d;
	if (a < b || a >= b + n) return memcpy(d, s, n);
	while (n--) a[n] = b[n];
	return d;
}

void *memset(void *d, int c, size_t n)
{
	uint8_t *a = d;
	if ((uintptr_t)a % 8 == 0) {
		uint64_t v = 0x0101010101010101ull * (uint8_t)c;
		for (; n >= 8; n -= 8, a += 8) *(uint64_t *)(void *)a = v;
	}
	while (n--) *a++ = (uint8_t)c;
	return d;
}

int memcmp(const void *x, const void *y, size_t n)
{
	const uint8_t *a = x, *b = y;
	for (size_t i = 0; i < n; i++) {
		if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
	}
	return 0;
}

void *memchr(const void *s, int c, size_t n)
{
	const uint8_t *a = s;
	for (size_t i = 0; i < n; i++) {
		if (a[i] == (uint8_t)c) return (void *)(uintptr_t)(a + i);
	}
	return NULL;
}

size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
	}
	return 0;
}

char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) { } return r; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }

char *strchr(const char *s, int c)
{
	for (;; s++) {
		if (*s == (char)c) return (char *)(uintptr_t)s;
		if (!*s) return NULL;
	}
}

char *strrchr(const char *s, int c)
{
	const char *r = NULL;
	for (;; s++) {
		if (*s == (char)c) r = s;
		if (!*s) return (char *)(uintptr_t)r;
	}
}

char *strstr(const char *h, const char *n)
{
	size_t l = strlen(n);
	for (; *h; h++) {
		if (strncmp(h, n, l) == 0) return (char *)(uintptr_t)h;
	}
	return l ? NULL : (char *)(uintptr_t)h;
}

/* clang emits calls to bzero for Darwin targets even with -fno-builtin */
void bzero(void *p, size_t n);
void bzero(void *p, size_t n) { memset(p, 0, n); }
