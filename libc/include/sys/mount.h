/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_MOUNT_H
#define SXR_SYS_MOUNT_H
#include <sys/types.h>
#define MNT_RDONLY 0x00000001
#define MNT_NOSUID 0x00000008
#define MNT_NODEV 0x00000010
#define MNT_UPDATE 0x00010000
#define MNT_FORCE 0x00080000
int mount(const char *type, const char *dir, int flags, void *data);
int unmount(const char *dir, int flags);
/* the HFS mount's arguments: the device first (the rest zero: the defaults) */
struct sxr_hfs_args {
	char *fspec;
	uid_t uid;
	gid_t gid;
	mode_t mask;
	uint32_t encoding;
	struct { int minuteswest, dsttime; } tz;
	int flags;
	int journal_tbuffer_size;
	int journal_flags;
	int journal_disable;
};
#endif
