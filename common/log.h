/* SPDX-License-Identifier: MIT-0 */
/* The recovery's log: a ring of lines for the Logs page and the USB LOG request, also written to the console. */
#ifndef SXR_LOG_H
#define SXR_LOG_H
#include <stddef.h>
enum { LOG_INFO, LOG_OK, LOG_WARN, LOG_ERROR };
#define LOG_LINES 128
#define LOG_LINE 120
struct log_line { unsigned seq; long t_ms; int level; char text[LOG_LINE]; };

void log_set_sink(void (*sink)(const char *line, size_t n));   /* the console */
void log_set_clock(long (*ms)(void));
void logf_(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define log_info(...) logf_(LOG_INFO, __VA_ARGS__)
#define log_ok(...) logf_(LOG_OK, __VA_ARGS__)
#define log_warn(...) logf_(LOG_WARN, __VA_ARGS__)
#define log_error(...) logf_(LOG_ERROR, __VA_ARGS__)
/* lines with seq > after, oldest first; returns how many */
int log_since(unsigned after, struct log_line *out, int max);
/* the whole ring as text, "[   12.345] text\n" per line, into a static buffer */
const char *log_text(void);
#endif
