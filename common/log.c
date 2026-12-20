/* SPDX-License-Identifier: MIT-0 */
#include "log.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static struct log_line ring[LOG_LINES];
static unsigned next_seq = 1;
static void (*sink)(const char *, size_t);
static long (*clock_ms)(void);

void log_set_sink(void (*s)(const char *, size_t)) { sink = s; }
void log_set_clock(long (*c)(void)) { clock_ms = c; }

void logf_(int level, const char *fmt, ...)
{
	struct log_line *l = &ring[next_seq % LOG_LINES];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(l->text, sizeof(l->text), fmt, ap);
	va_end(ap);
	l->seq = next_seq++;
	l->level = level;
	l->t_ms = clock_ms ? clock_ms() : 0;
	if (sink) {
		static const char *const tag[] = { "", "ok: ", "warning: ", "ERROR: " };
		char line[LOG_LINE + 32];
		int n = snprintf(line, sizeof(line), "sxr: %s%s\n", tag[level & 3], l->text);
		if (n > 0) {
			sink(line, (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1);
		}
	}
}

int log_since(unsigned after, struct log_line *out, int max)
{
	int n = 0;
	unsigned first = next_seq > LOG_LINES ? next_seq - LOG_LINES : 1;
	if (after + 1 > first) {
		first = after + 1;
	}
	for (unsigned s = first; s < next_seq && n < max; s++) {
		out[n++] = ring[s % LOG_LINES];
	}
	return n;
}

const char *log_text(void)
{
	static char buf[LOG_LINES * (LOG_LINE + 16)];
	size_t at = 0;
	unsigned first = next_seq > LOG_LINES ? next_seq - LOG_LINES : 1;
	buf[0] = 0;
	for (unsigned s = first; s < next_seq; s++) {
		const struct log_line *l = &ring[s % LOG_LINES];
		int n = snprintf(buf + at, sizeof(buf) - at, "[%6ld.%03ld] %s\n", l->t_ms / 1000, l->t_ms % 1000, l->text);
		if (n < 0 || (size_t)n >= sizeof(buf) - at) {
			break;
		}
		at += (size_t)n;
	}
	return buf;
}
