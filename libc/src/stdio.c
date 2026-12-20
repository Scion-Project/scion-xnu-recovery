/* SPDX-License-Identifier: MIT-0 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

static FILE f_out = { 1 }, f_err = { 2 };
FILE *stdout = &f_out, *stderr = &f_err;

struct out { char *b; size_t n, at; };

static void put(struct out *o, char c)
{
	if (o->at + 1 < o->n) o->b[o->at] = c;
	o->at++;
}

int vsnprintf(char *b, size_t n, const char *f, va_list ap)
{
	struct out o = { b, n, 0 };
	for (; *f; f++) {
		if (*f != '%') { put(&o, *f); continue; }
		f++;
		int left = 0, zero = 0, width = 0, prec = -1, lng = 0;
		for (;; f++) {
			if (*f == '-') left = 1;
			else if (*f == '0') zero = 1;
			else break;
		}
		if (*f == '*') { width = va_arg(ap, int); f++; }
		while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
		if (*f == '.') {
			f++;
			prec = 0;
			if (*f == '*') { prec = va_arg(ap, int); f++; }
			while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0');
		}
		while (*f == 'l' || *f == 'z' || *f == 'h') { if (*f != 'h') lng++; f++; }
		char tmp[24], *s = tmp;
		size_t len = 0;
		int neg = 0;
		switch (*f) {
		case 'd': case 'i': {
			long long v = lng ? va_arg(ap, long long) : va_arg(ap, int);
			unsigned long long u = v < 0 ? (neg = 1, 0ull - (unsigned long long)v) : (unsigned long long)v;
			char *e = tmp + sizeof(tmp);
			do { *--e = (char)('0' + u % 10); u /= 10; } while (u);
			s = e;
			len = (size_t)(tmp + sizeof(tmp) - e);
			break;
		}
		case 'u': case 'x': case 'X': case 'p': {
			unsigned long long u = *f == 'p' ? (unsigned long long)(uintptr_t)va_arg(ap, void *) :
			    lng ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned);
			unsigned base = *f == 'u' ? 10 : 16;
			const char *dig = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
			char *e = tmp + sizeof(tmp);
			do { *--e = dig[u % base]; u /= base; } while (u);
			if (*f == 'p') { *--e = 'x'; *--e = '0'; }
			s = e;
			len = (size_t)(tmp + sizeof(tmp) - e);
			break;
		}
		case 'c': tmp[0] = (char)va_arg(ap, int); len = 1; break;
		case 's': s = va_arg(ap, char *); if (!s) s = "(null)"; len = strlen(s); if (prec >= 0 && (size_t)prec < len) len = (size_t)prec; break;
		case '%': tmp[0] = '%'; len = 1; break;
		default: tmp[0] = '?'; len = 1; break;
		}
		size_t total = len + (size_t)neg;
		if (!left) {
			if (zero && *f != 's') { if (neg) put(&o, '-'); neg = 0; }
			for (size_t i = total; (int)i < width; i++) put(&o, zero && *f != 's' ? '0' : ' ');
		}
		if (neg) put(&o, '-');
		for (size_t i = 0; i < len; i++) put(&o, s[i]);
		if (left) for (size_t i = total; (int)i < width; i++) put(&o, ' ');
	}
	if (n) b[o.at < n ? o.at : n - 1] = 0;
	return (int)o.at;
}

int snprintf(char *b, size_t n, const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	int r = vsnprintf(b, n, f, ap);
	va_end(ap);
	return r;
}

int sprintf(char *b, const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	int r = vsnprintf(b, 1u << 30, f, ap);
	va_end(ap);
	return r;
}

static int vdprintf_(int fd, const char *f, va_list ap)
{
	char b[1024];
	int r = vsnprintf(b, sizeof(b), f, ap);
	write(fd, b, (size_t)r < sizeof(b) ? (size_t)r : sizeof(b) - 1);
	return r;
}

int dprintf(int fd, const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	int r = vdprintf_(fd, f, ap);
	va_end(ap);
	return r;
}

int printf(const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	int r = vdprintf_(1, f, ap);
	va_end(ap);
	return r;
}

int fprintf(FILE *fp, const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	int r = vdprintf_(fp->fd, f, ap);
	va_end(ap);
	return r;
}
