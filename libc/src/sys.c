/* SPDX-License-Identifier: MIT-0 */
/* The system call wrappers: -errno from sxr_syscall becomes -1 and errno. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall_xnu.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/wait.h>

int errno;

static long ret(long r)
{
	if (r < 0 && r > -4096) {
		errno = (int)-r;
		return -1;
	}
	return r;
}
#define S0(n) ret(sxr_syscall((n), 0, 0, 0, 0, 0, 0))
#define S1(n, a) ret(sxr_syscall((n), (long)(a), 0, 0, 0, 0, 0))
#define S2(n, a, b) ret(sxr_syscall((n), (long)(a), (long)(b), 0, 0, 0, 0))
#define S3(n, a, b, c) ret(sxr_syscall((n), (long)(a), (long)(b), (long)(c), 0, 0, 0))
#define S4(n, a, b, c, d) ret(sxr_syscall((n), (long)(a), (long)(b), (long)(c), (long)(d), 0, 0))
#define S6(n, a, b, c, d, e, f) ret(sxr_syscall((n), (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f)))

ssize_t read(int fd, void *b, size_t n) { return S3(SYS_read, fd, b, n); }
ssize_t write(int fd, const void *b, size_t n) { return S3(SYS_write, fd, b, n); }
ssize_t pread(int fd, void *b, size_t n, off_t o) { return S4(SYS_pread, fd, b, n, o); }
ssize_t pwrite(int fd, const void *b, size_t n, off_t o) { return S4(SYS_pwrite, fd, b, n, o); }
off_t lseek(int fd, off_t o, int w) { return S3(SYS_lseek, fd, o, w); }
int close(int fd) { return (int)S1(SYS_close, fd); }
int dup2(int a, int b) { return (int)S2(SYS_dup2, a, b); }
int fsync(int fd) { return (int)S1(SYS_fsync, fd); }
void sync(void) { S0(SYS_sync); }
int unlink(const char *p) { return (int)S1(SYS_unlink, p); }
int access(const char *p, int m) { return (int)S2(SYS_access, p, m); }
pid_t getpid(void) { return (pid_t)S0(SYS_getpid); }
pid_t setsid(void) { return (pid_t)S0(SYS_setsid); }
pid_t fork(void) { return (pid_t)ret(sxr_fork()); }
int pipe(int fds[2]) { return (int)ret(sxr_pipe(fds)); }
int execve(const char *p, char *const a[], char *const e[]) { return (int)S3(SYS_execve, p, a, e); }
void _exit(int c) { sxr_syscall(SYS_exit, c, 0, 0, 0, 0, 0); for (;;) { } }
pid_t waitpid(pid_t p, int *st, int o) { return (pid_t)S4(SYS_wait4, p, st, o, 0); }
int stat(const char *p, struct stat *st) { return (int)S2(SYS_stat64, p, st); }
int fstat(int fd, struct stat *st) { return (int)S2(SYS_fstat64, fd, st); }
int mkdir(const char *p, mode_t m) { return (int)S2(SYS_mkdir, p, m); }
int mknod(const char *p, mode_t m, dev_t d) { return (int)S3(SYS_mknod, p, m, d); }
int mount(const char *t, const char *d, int f, void *data) { return (int)S4(SYS_mount, t, d, f, data); }
int unmount(const char *d, int f) { return (int)S2(SYS_unmount, d, f); }
int reboot(int h) { return (int)S2(SYS_reboot, h, 0); }
int poll(struct pollfd *f, unsigned n, int t) { return (int)S3(SYS_poll, f, n, t); }
int socket(int d, int t, int p) { return (int)S3(SYS_socket, d, t, p); }
int connect(int s, const struct sockaddr *a, socklen_t l) { return (int)S3(SYS_connect, s, a, l); }
int bind(int s, const struct sockaddr *a, socklen_t l) { return (int)S3(SYS_bind, s, a, l); }
int setsockopt(int s, int lv, int n, const void *v, socklen_t l) { return (int)S6(SYS_setsockopt, s, lv, n, v, l, 0); }
ssize_t sendto(int s, const void *b, size_t n, int f, const struct sockaddr *a, socklen_t l) { return S6(SYS_sendto, s, b, n, f, a, l); }
int getsockopt(int s, int lv, int n, void *v, socklen_t *l) { return (int)S6(SYS_getsockopt, s, lv, n, v, l, 0); }
ssize_t recvfrom(int s, void *b, size_t n, int f, struct sockaddr *a, socklen_t *l) { return S6(SYS_recvfrom, s, b, n, f, a, l); }
int gettimeofday(struct timeval *tv, void *tz) { return (int)S2(SYS_gettimeofday, tv, tz); }
int munmap(void *a, size_t n) { return (int)S2(SYS_munmap, a, n); }
int sysctl(int *nm, unsigned nl, void *o, size_t *ol, const void *n, size_t sl) { return (int)S6(SYS_sysctl, nm, nl, o, ol, n, sl); }
int sysctlbyname(const char *name, void *o, size_t *ol, const void *n, size_t nl)
{
	size_t len = 0;
	while (name[len]) len++;
	return (int)S6(SYS_sysctlbyname, name, len, o, ol, n, nl);
}

void *mmap(void *a, size_t n, int prot, int flags, int fd, off_t off)
{
	long r = sxr_syscall(SYS_mmap, (long)a, (long)n, prot, flags, fd, (long)off);
	if (r < 0 && r > -4096) {
		errno = (int)-r;
		return MAP_FAILED;
	}
	return (void *)r;
}

int open(const char *p, int flags, ...)
{
	va_list ap;
	va_start(ap, flags);
	int mode = (flags & O_CREAT) ? va_arg(ap, int) : 0;
	va_end(ap);
	return (int)S3(SYS_open, p, flags, mode);
}

int fcntl(int fd, int cmd, ...)
{
	va_list ap;
	va_start(ap, cmd);
	long arg = va_arg(ap, long);
	va_end(ap);
	return (int)S3(SYS_fcntl, fd, cmd, arg);
}

int ioctl(int fd, unsigned long req, ...)
{
	va_list ap;
	va_start(ap, req);
	void *arg = va_arg(ap, void *);
	va_end(ap);
	return (int)S3(SYS_ioctl, fd, req, arg);
}

int usleep(unsigned us)
{
	return poll(NULL, 0, (int)(us / 1000));
}

void exit(int c)
{
	_exit(c);
}

void abort(void)
{
	_exit(134);
}

extern int main(int argc, char **argv, char **envp);
char **environ;
void sxr_start(int argc, char **argv, char **envp);
void sxr_start(int argc, char **argv, char **envp)
{
	environ = envp;
	exit(main(argc, argv, envp));
}
