/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_WAIT_H
#define SXR_SYS_WAIT_H
#include <sys/types.h>
#define WNOHANG 1
pid_t waitpid(pid_t pid, int *status, int options);
#endif
