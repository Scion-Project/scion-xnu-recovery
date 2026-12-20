/* SPDX-License-Identifier: MIT-0 */
/*
 * What flash/ may write, decided from the kernel's table and the node a write would open (see flash.h). No I/O here.
 *
 * Each check is numbered with SXR_CHECK(n). In the recovery and in the normal tests SXR_BREAK is 0 and every check runs.
 * tests/mutants.sh builds the tests once per check with SXR_BREAK=n, which removes check n alone, and requires the
 * tests to fail: a check that can be removed without a test noticing is a check nobody has shown to work.
 */
#include "flash.h"

#include <string.h>

#include "../common/mutate.h"

/* The write list. Nothing else is ever opened for writing. */
static const char *const write_list[] = { "BOOT", "USERDATA" };

/*
 * Never written, whatever the request and whatever a name resolves to: the phone's identity and calibration (EFS,
 * SEC_EFS, CPEFS), the modem (RADIO, CP_DEBUG), the boot chain and its settings (SBOOT, CM, PARAM, UP_PARAM, BOTA0,
 * BOTA1), the keys and the secure world's storage (KEYSTORAGE, TIMA, RPMB, STEADY, PERSISTENT), the factory's records
 * (NAD_REFER, DQMDBG), and this recovery itself (RECOVERY).
 */
static const char *const never_list[] = {
	"EFS", "SEC_EFS", "CPEFS", "RADIO", "CP_DEBUG", "NAD_REFER", "BOTA0", "BOTA1", "SBOOT", "CM", "PARAM",
	"UP_PARAM", "KEYSTORAGE", "TIMA", "RPMB", "STEADY", "PERSISTENT", "DQMDBG", "RECOVERY",
};

/* A Galaxy S9's table has these under their own names; a table without them is not one we know. */
static const char *const required[] = { "EFS", "RADIO" };

struct bounds {
	const char *name;
	uint64_t lo, hi;        /* bytes */
};
static const struct bounds sizes[] = {
	{ "BOOT", 4ull << 20, 256ull << 20 },
	{ "USERDATA", 8ull << 30, 512ull << 30 },
};

static int upper_eq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a;
		if (x != *b) {
			return 0;
		}
	}
	return *a == 0 && *b == 0;
}

int flash_name_writable(const char *name)
{
	for (size_t i = 0; i < sizeof(write_list) / sizeof(write_list[0]); i++) {
		if (strcmp(name, write_list[i]) == 0) {
			return 1;
		}
	}
	return 0;
}

int flash_name_never(const char *name)
{
	for (size_t i = 0; i < sizeof(never_list) / sizeof(never_list[0]); i++) {
		if (upper_eq(name, never_list[i])) {
			return 1;
		}
	}
	for (const char *p = name; *p; p++) {         /* "efs" anywhere, any case: SEC_EFS, CPEFS, efs_backup ... */
		if ((p[0] == 'E' || p[0] == 'e') && (p[1] == 'F' || p[1] == 'f') && (p[2] == 'S' || p[2] == 's')) {
			return 1;
		}
	}
	return 0;
}

/*
 * The name check with the write list given, so that a test can hand it a write list somebody got wrong (one with EFS on
 * it) and see the never list still win: the never list is not only a comment beside a short write list.
 */
int flash_name_allowed(const char *const *wl, size_t nwl, const char *name, const char **why)
{
	int listed = 0;
	for (size_t i = 0; i < nwl; i++) {
		listed |= strcmp(name, wl[i]) == 0;
	}
	if (SXR_CHECK(1) && !listed) {
		*why = "only BOOT and USERDATA are ever written";
		return 0;
	}
	if (SXR_CHECK(2) && flash_name_never(name)) {
		*why = "the name is on the never-write list";
		return 0;
	}
	return 1;
}

static uint64_t part_bytes(const struct part *p)
{
	if (p->block_size == 0 || p->blocks > UINT64_MAX / p->block_size) {
		return 0;
	}
	return p->blocks * p->block_size;
}

/* [a, a + an) and [b, b + bn) share a block; byte ranges, so different block sizes compare correctly */
static int overlap(const struct part *a, const struct part *b)
{
	uint64_t as = a->first_block * a->block_size, ae = as + part_bytes(a);
	uint64_t bs = b->first_block * b->block_size, be = bs + part_bytes(b);
	if (a->unit != b->unit) {
		return 0;
	}
	if (ae < as || be < bs) {
		return 1;       /* a range that wraps is treated as touching everything */
	}
	return as < be && bs < ae;
}

enum flash_err flash_check(const struct part *t, unsigned n, const char *name, uint64_t node_dev,
    const struct part **out, const char **why)
{
	const struct part *p = NULL;

	*out = NULL;
	if (!flash_name_allowed(write_list, sizeof(write_list) / sizeof(write_list[0]), name, why)) {
		return FLASH_NOT_WRITABLE;
	}
	for (size_t r = 0; r < sizeof(required) / sizeof(required[0]); r++) {
		int found = 0;
		for (unsigned i = 0; i < n; i++) {
			found |= strcmp(t[i].name, required[r]) == 0;
		}
		if (SXR_CHECK(3) && !found) {
			*why = "the table has no EFS or RADIO: it is not a Galaxy S9's table";
			return FLASH_TABLE;
		}
	}
	for (unsigned i = 0; i < n; i++) {
		if (strcmp(t[i].name, name) != 0) {
			continue;
		}
		if (SXR_CHECK(4) && p) {
			*why = "the table has the name twice";
			return FLASH_NO_PART;
		}
		p = &t[i];
	}
	if (!p) {
		*why = "the table has no partition of that name";
		return FLASH_NO_PART;
	}
	if (SXR_CHECK(5) && node_dev != p->dev) {
		*why = "the node for the name is another device than the table's entry: the link is bent";
		return FLASH_BENT;
	}
	for (unsigned i = 0; i < n; i++) {
		if (&t[i] != p && t[i].dev == p->dev && SXR_CHECK(6)) {
			*why = flash_name_never(t[i].name) ? "the device is also a never-written partition's (EFS, RADIO ...)"
			    : "another name in the table is the same device";
			return FLASH_BENT;
		}
	}
	for (unsigned i = 0; i < n; i++) {
		if (&t[i] != p && flash_name_never(t[i].name) && overlap(p, &t[i]) && SXR_CHECK(7)) {
			*why = "the partition shares blocks with a never-written one";
			return FLASH_OVERLAP;
		}
	}
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		uint64_t b = part_bytes(p);
		if (strcmp(sizes[i].name, name) == 0 && SXR_CHECK(8) && (b < sizes[i].lo || b > sizes[i].hi)) {
			*why = "the partition's size is not one a Galaxy S9 has for that name";
			return FLASH_SIZE;
		}
	}
	*out = p;
	return FLASH_OK;
}

const char *flash_strerror(enum flash_err e)
{
	switch (e) {
	case FLASH_OK: return "done";
	case FLASH_NOT_WRITABLE: return "refused: not a partition the recovery writes";
	case FLASH_TABLE: return "refused: the partition table is not a Galaxy S9's";
	case FLASH_NO_PART: return "refused: no such partition";
	case FLASH_BENT: return "refused: the name does not lead to its own partition";
	case FLASH_OVERLAP: return "refused: overlaps a protected partition";
	case FLASH_SIZE: return "refused: wrong size";
	case FLASH_ALIGN: return "refused: not whole blocks";
	case FLASH_HASH: return "refused: the image does not match its sha256 (nothing written)";
	case FLASH_IO: return "input/output error";
	case FLASH_READBACK: return "WRITTEN BUT READ BACK DIFFERENT: do not reboot";
	case FLASH_BUSY: return "refused: another write is running";
	}
	return "?";
}
