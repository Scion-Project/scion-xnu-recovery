/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_ERRNO_H
#define SXR_ERRNO_H
extern int errno;
#define EPERM 1
#define ENOENT 2
#define EINTR 4
#define EIO 5
#define ENXIO 6
#define E2BIG 7
#define EBADF 9
#define ECHILD 10
#define ENOMEM 12
#define EACCES 13
#define EFAULT 14
#define EBUSY 16
#define EEXIST 17
#define EXDEV 18
#define ENODEV 19
#define EINVAL 22
#define EMFILE 24
#define ENOSPC 28
#define ERANGE 34
#define EAGAIN 35
#define EINPROGRESS 36
#define ETIMEDOUT 60
#define ECONNREFUSED 61
#define ENOTSUP 45
#define EOPNOTSUPP 102
#define EHOSTUNREACH 65
#endif
