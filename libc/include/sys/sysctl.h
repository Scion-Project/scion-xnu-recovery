/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_SYSCTL_H
#define SXR_SYS_SYSCTL_H
#include <stddef.h>
int sysctl(int *name, unsigned namelen, void *old, size_t *oldlen, const void *new_, size_t newlen);
#define CTL_NET 4
#define NET_RT_IFLIST 3
int sysctlbyname(const char *name, void *old, size_t *oldlen, const void *new_, size_t newlen);
#endif
