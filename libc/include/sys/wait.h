/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_WAIT_H
#define SXR_SYS_WAIT_H
#include <sys/types.h>
#define WNOHANG 1
#define WIFEXITED(s) (((s) & 0177) == 0)
#define WEXITSTATUS(s) (((s) >> 8) & 0xff)
#define WIFSIGNALED(s) (((s) & 0177) != 0177 && ((s) & 0177) != 0)
#define WTERMSIG(s) ((s) & 0177)
pid_t waitpid(pid_t pid, int *status, int options);
#endif
