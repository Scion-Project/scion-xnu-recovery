/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_UNISTD_H
#define SXR_UNISTD_H
#include <sys/types.h>
ssize_t read(int fd, void *b, size_t n);
ssize_t write(int fd, const void *b, size_t n);
ssize_t pread(int fd, void *b, size_t n, off_t off);
ssize_t pwrite(int fd, const void *b, size_t n, off_t off);
off_t lseek(int fd, off_t off, int whence);
int close(int fd);
int dup2(int a, int b);
int fsync(int fd);
void sync(void);
int unlink(const char *p);
int access(const char *p, int mode);
pid_t fork(void);
int pipe(int fds[2]);
pid_t getpid(void);
pid_t setsid(void);
int execve(const char *p, char *const argv[], char *const envp[]);
void _exit(int code) __attribute__((noreturn));
int usleep(unsigned us);
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define F_OK 0
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#endif
