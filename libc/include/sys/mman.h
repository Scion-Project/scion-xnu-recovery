/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_MMAN_H
#define SXR_SYS_MMAN_H
#include <sys/types.h>
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_SHARED 0x0001
#define MAP_PRIVATE 0x0002
#define MAP_ANON 0x1000
#define MAP_FAILED ((void *)-1)
void *mmap(void *a, size_t n, int prot, int flags, int fd, off_t off);
int munmap(void *a, size_t n);
#endif
