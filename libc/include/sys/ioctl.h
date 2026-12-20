/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_IOCTL_H
#define SXR_SYS_IOCTL_H
#include <stdint.h>
#define IOC_VOID 0x20000000u
#define IOC_OUT 0x40000000u
#define IOC_IN 0x80000000u
#define IOC_INOUT (IOC_IN | IOC_OUT)
#define _IOC(inout, g, n, len) ((unsigned long)((inout) | (((len) & 0x1fffu) << 16) | ((g) << 8) | (n)))
#define _IO(g, n) _IOC(IOC_VOID, (g), (n), 0)
#define _IOR(g, n, t) _IOC(IOC_OUT, (g), (n), sizeof(t))
#define _IOW(g, n, t) _IOC(IOC_IN, (g), (n), sizeof(t))
#define _IOWR(g, n, t) _IOC(IOC_INOUT, (g), (n), sizeof(t))
#define FIONBIO _IOW('f', 126, int)
int ioctl(int fd, unsigned long req, ...);
#endif
