/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_TIME_H
#define SXR_SYS_TIME_H
#include <sys/types.h>
struct timeval { time_t tv_sec; suseconds_t tv_usec; };
int gettimeofday(struct timeval *tv, void *tz);
#endif
