/* SPDX-License-Identifier: MIT-0 */
/* struct stat as XNU's stat64 call fills it (the 64-bit inode layout). */
#ifndef SXR_SYS_STAT_H
#define SXR_SYS_STAT_H
#include <sys/types.h>
struct sxr_timespec { long tv_sec; long tv_nsec; };
struct stat {
	dev_t st_dev;
	mode_t st_mode;
	uint16_t st_nlink;
	ino_t st_ino;
	uid_t st_uid;
	gid_t st_gid;
	dev_t st_rdev;
	struct sxr_timespec st_atimespec, st_mtimespec, st_ctimespec, st_birthtimespec;
	off_t st_size;
	int64_t st_blocks;
	int32_t st_blksize;
	uint32_t st_flags;
	uint32_t st_gen;
	int32_t st_lspare;
	int64_t st_qspare[2];
};
#define S_IFMT 0170000
#define S_IFCHR 0020000
#define S_IFDIR 0040000
#define S_IFBLK 0060000
#define S_IFREG 0100000
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m) (((m) & S_IFMT) == S_IFBLK)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
int stat(const char *p, struct stat *st);
int fstat(int fd, struct stat *st);
int mkdir(const char *p, mode_t mode);
int mknod(const char *p, mode_t mode, dev_t dev);
#endif
