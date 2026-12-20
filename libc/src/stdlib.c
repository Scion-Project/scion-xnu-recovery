/* SPDX-License-Identifier: MIT-0 */
/* malloc: first fit in 16 MiB arenas from mmap; anything from 1 MiB up gets a mapping of its own. */
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

#define ARENA (16u << 20)
#define BIG (1u << 20)
struct blk { size_t size; struct blk *next; int free, big; uint32_t pad; };
static struct blk *head;

static struct blk *arena(void)
{
	void *m = mmap(NULL, ARENA, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
	if (m == MAP_FAILED) return NULL;
	struct blk *b = m;
	b->size = ARENA - sizeof(*b);
	b->free = 1;
	b->big = 0;
	b->next = head;
	head = b;
	return b;
}

void *malloc(size_t n)
{
	n = (n + 15) & ~(size_t)15;
	if (n >= BIG) {
		size_t len = (n + sizeof(struct blk) + 16383) & ~(size_t)16383;
		void *m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
		if (m == MAP_FAILED) return NULL;
		struct blk *b = m;
		b->size = len;
		b->big = 1;
		return b + 1;
	}
	for (int pass = 0; pass < 2; pass++) {
		for (struct blk *b = head; b; b = b->next) {
			if (!b->free || b->size < n) continue;
			if (b->size >= n + sizeof(struct blk) + 64) {
				struct blk *r = (struct blk *)(void *)((uint8_t *)(b + 1) + n);
				r->size = b->size - n - sizeof(struct blk);
				r->free = 1;
				r->big = 0;
				r->next = b->next;
				b->next = r;
				b->size = n;
			}
			b->free = 0;
			return b + 1;
		}
		if (!arena()) return NULL;
	}
	return NULL;
}

void free(void *p)
{
	if (!p) return;
	struct blk *b = (struct blk *)p - 1;
	if (b->big) {
		munmap(b, b->size);
		return;
	}
	b->free = 1;
	/* join with the free blocks after it in the same arena */
	while (b->next && b->next->free && (uint8_t *)(b + 1) + b->size == (uint8_t *)b->next) {
		b->size += sizeof(struct blk) + b->next->size;
		b->next = b->next->next;
	}
}

void *calloc(size_t n, size_t m)
{
	if (m && n > SIZE_MAX / m) return NULL;
	void *p = malloc(n * m);
	if (p) memset(p, 0, n * m);
	return p;
}

void *realloc(void *p, size_t n)
{
	if (!p) return malloc(n);
	struct blk *b = (struct blk *)p - 1;
	size_t have = b->big ? b->size - sizeof(*b) : b->size;
	if (n <= have) return p;
	void *q = malloc(n);
	if (q) { memcpy(q, p, have); free(p); }
	return q;
}

unsigned long long strtoull(const char *s, char **end, int base)
{
	unsigned long long v = 0;
	while (*s == ' ') s++;
	if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { s += 2; base = 16; }
	if (base == 0) base = 10;
	for (;; s++) {
		int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'z' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'Z' ? *s - 'A' + 10 : 99;
		if (d >= base) break;
		v = v * (unsigned)base + (unsigned)d;
	}
	if (end) *end = (char *)(uintptr_t)s;
	return v;
}

long strtol(const char *s, char **end, int base)
{
	while (*s == ' ') s++;
	int neg = *s == '-';
	if (*s == '-' || *s == '+') s++;
	long v = (long)strtoull(s, end, base);
	return neg ? -v : v;
}

int atoi(const char *s) { return (int)strtol(s, NULL, 10); }
int abs(int v) { return v < 0 ? -v : v; }

void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *))
{
	uint8_t *a = base, t;
	for (size_t i = 1; i < n; i++) {
		for (size_t j = i; j > 0 && cmp(a + (j - 1) * size, a + j * size) > 0; j--) {
			for (size_t k = 0; k < size; k++) {
				t = a[(j - 1) * size + k];
				a[(j - 1) * size + k] = a[j * size + k];
				a[j * size + k] = t;
			}
		}
	}
}
