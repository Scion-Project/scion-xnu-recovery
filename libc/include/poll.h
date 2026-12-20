/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_POLL_H
#define SXR_POLL_H
struct pollfd { int fd; short events, revents; };
#define POLLIN 0x0001
#define POLLOUT 0x0004
#define POLLERR 0x0008
#define POLLHUP 0x0010
int poll(struct pollfd *f, unsigned n, int timeout_ms);
#endif
