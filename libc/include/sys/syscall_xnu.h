/* SPDX-License-Identifier: MIT-0 */
/* The BSD system call numbers the recovery uses (XNU's bsd/kern/syscalls.master is the reference for the numbers). */
#ifndef SXR_SYSCALL_XNU_H
#define SXR_SYSCALL_XNU_H
#define SYS_exit 1
#define SYS_read 3
#define SYS_write 4
#define SYS_open 5
#define SYS_close 6
#define SYS_wait4 7
#define SYS_unlink 10
#define SYS_mknod 14
#define SYS_getpid 20
#define SYS_recvfrom 29
#define SYS_access 33
#define SYS_sync 36
#define SYS_kill 37
#define SYS_ioctl 54
#define SYS_reboot 55
#define SYS_execve 59
#define SYS_munmap 73
#define SYS_dup2 90
#define SYS_fcntl 92
#define SYS_select 93
#define SYS_fsync 95
#define SYS_socket 97
#define SYS_connect 98
#define SYS_bind 104
#define SYS_setsockopt 105
#define SYS_getsockopt 118
#define SYS_gettimeofday 116
#define SYS_sendto 133
#define SYS_mkdir 136
#define SYS_setsid 147
#define SYS_pread 153
#define SYS_pwrite 154
#define SYS_unmount 159
#define SYS_mount 167
#define SYS_mmap 197
#define SYS_lseek 199
#define SYS_sysctl 202
#define SYS_poll 230
#define SYS_sysctlbyname 274
#define SYS_stat64 338
#define SYS_fstat64 339
long sxr_syscall(long n, long a, long b, long c, long d, long e, long f);
int sxr_fork(void);
long sxr_pipe(int fds[2]);
#endif
