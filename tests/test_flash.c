/* SPDX-License-Identifier: MIT-0 */
/*
 * flash/ against a pretend Galaxy S9 (fakedev.c): every refusal it must make, and that each refusal leaves every
 * partition exactly as it was. tests/mutants.sh builds this once per numbered check in flash/ with that check removed
 * and requires a failure here each time.
 */
#include "../common/crypto.h"
#include "../flash/flash.h"
#include "check.h"
#include "fakedev.h"

#include <stdlib.h>

#define UD_BLOCKS ((8ull << 30) / 4096)          /* the smallest USERDATA the size check believes */

static struct fakedev d;

/* sha256 of every partition: the state a refused request must leave untouched */
static void snapshot(uint8_t out[][32])
{
	for (unsigned i = 0; i < d.n; i++) {
		uint64_t bytes = d.part[i].p.blocks * 4096;
		if (bytes > (2u << 20)) {
			bytes = 2u << 20;           /* USERDATA: its first 2 MiB, where a refused write would land */
		}
		sha256(d.part[i].data, bytes, out[i]);
	}
}

static int unchanged(uint8_t before[][32])
{
	uint8_t now[48][32];
	snapshot(now);
	return memcmp(before, now, 32 * d.n) == 0;
}

static enum flash_err try_boot(const uint8_t *img, size_t len, const uint8_t *sha)
{
	struct flash f;
	enum flash_err e = flash_open(&f, &fakedev_ops, &d, "BOOT");
	if (e == FLASH_OK) {
		e = flash_write_image(&f, img, len, sha);
	}
	flash_close(&f);
	return e;
}

int main(void)
{
	static uint8_t img[1 << 20], sha[32], before[48][32];
	const struct part *p;
	const char *why;
	struct part t[64];
	unsigned n;

	for (size_t i = 0; i < sizeof(img); i++) {
		img[i] = (uint8_t)(i * 7 + 3);
	}
	sha256(img, sizeof(img), sha);

	/* --- the policy alone --- */
	CHECK(flash_name_writable("BOOT") && flash_name_writable("USERDATA"));
	const char *never[] = { "EFS", "SEC_EFS", "CPEFS", "RADIO", "CP_DEBUG", "NAD_REFER", "BOTA0", "BOTA1", "SBOOT", "CM",
		                "PARAM", "UP_PARAM", "KEYSTORAGE", "TIMA", "RPMB", "STEADY", "PERSISTENT", "DQMDBG", "RECOVERY",
		                "efs", "EFS_backup" };
	for (size_t i = 0; i < sizeof(never) / sizeof(never[0]); i++) {
		CHECK(!flash_name_writable(never[i]));
		CHECK(flash_name_never(never[i]));
	}
	CHECK(!flash_name_writable("boot") && !flash_name_writable("BOOT ") && !flash_name_writable("USERDATA2"));
	CHECK(!flash_name_writable("SYSTEM") && !flash_name_writable("VENDOR") && !flash_name_writable(""));
	/* a write list somebody got wrong: the never list still wins */
	{
		static const char *const wrong[] = { "BOOT", "USERDATA", "EFS", "RADIO", "PARAM" };
		CHECK(!flash_name_allowed(wrong, 5, "EFS", &why) && !flash_name_allowed(wrong, 5, "RADIO", &why));
		CHECK(!flash_name_allowed(wrong, 5, "PARAM", &why) && flash_name_allowed(wrong, 5, "BOOT", &why));
		CHECK(!flash_name_allowed(wrong, 5, "SYSTEM", &why));
	}

	fakedev_s9(&d, UD_BLOCKS);
	n = d.n;
	for (unsigned i = 0; i < n; i++) {
		t[i] = d.part[i].p;
	}
	/* every never-listed name is refused by the policy itself, even with a table that has it and a straight node */
	for (size_t i = 0; i < sizeof(never) / sizeof(never[0]); i++) {
		CHECK(flash_check(t, n, never[i], t[2].dev, &p, &why) == FLASH_NOT_WRITABLE && p == NULL);
	}
	CHECK(flash_check(t, n, "SYSTEM", t[20].dev, &p, &why) == FLASH_NOT_WRITABLE);
	CHECK(flash_check(t, n, "BOOT", t[8].dev, &p, &why) == FLASH_OK && p == &t[8]);
	CHECK(flash_check(t, n, "USERDATA", t[24].dev, &p, &why) == FLASH_OK && p == &t[24]);
	/* not an S9's table: no EFS */
	{
		struct part u[64];
		memcpy(u, t, sizeof(t));
		strcpy(u[2].name, "XFS");
		CHECK(flash_check(u, n, "BOOT", u[8].dev, &p, &why) == FLASH_TABLE);
	}
	/* the name twice */
	{
		struct part u[64];
		memcpy(u, t, sizeof(t));
		strcpy(u[20].name, "BOOT");
		CHECK(flash_check(u, n, "BOOT", u[8].dev, &p, &why) == FLASH_NO_PART);
	}
	/* two names on one device: BOOT's entry and EFS's entry say the same device */
	{
		struct part u[64];
		memcpy(u, t, sizeof(t));
		u[2].dev = u[8].dev;
		CHECK(flash_check(u, n, "BOOT", u[8].dev, &p, &why) == FLASH_BENT);
	}
	/* BOOT's blocks overlap EFS's (a table that lies about bounds) */
	{
		struct part u[64];
		memcpy(u, t, sizeof(t));
		u[8].first_block = u[2].first_block + 10;
		CHECK(flash_check(u, n, "BOOT", u[8].dev, &p, &why) == FLASH_OVERLAP);
		u[8].unit = 1;          /* another unit: the same numbers are other blocks */
		CHECK(flash_check(u, n, "BOOT", u[8].dev, &p, &why) == FLASH_OK);
	}
	/* sizes no S9 has */
	{
		struct part u[64];
		memcpy(u, t, sizeof(t));
		u[8].blocks = 256;      /* 1 MiB BOOT */
		CHECK(flash_check(u, n, "BOOT", u[8].dev, &p, &why) == FLASH_SIZE);
		memcpy(u, t, sizeof(t));
		u[24].blocks = 1024;    /* 4 MiB USERDATA */
		CHECK(flash_check(u, n, "USERDATA", u[24].dev, &p, &why) == FLASH_SIZE);
	}

	/* --- through the writer, on the pretend phone --- */
	snapshot(before);
	CHECK(try_boot(img, sizeof(img), sha) == FLASH_OK);
	CHECK(memcmp(fakedev_find(&d, "BOOT")->data, img, sizeof(img)) == 0);
	CHECK(fakedev_find(&d, "EFS")->writes == 0);

	/* a by-name link pointing at EFS's device: refused, nothing written anywhere */
	fakedev_free(&d);
	fakedev_s9(&d, UD_BLOCKS);
	fakedev_bend(&d, "BOOT", "EFS");
	snapshot(before);
	CHECK(try_boot(img, sizeof(img), sha) == FLASH_BENT);
	CHECK(unchanged(before));
	fakedev_free(&d);

	/* USERDATA's link at RADIO's device */
	fakedev_s9(&d, UD_BLOCKS);
	fakedev_bend(&d, "USERDATA", "RADIO");
	snapshot(before);
	{
		struct flash f;
		CHECK(flash_open(&f, &fakedev_ops, &d, "USERDATA") == FLASH_BENT);
		flash_close(&f);
	}
	CHECK(unchanged(before));
	fakedev_free(&d);

	/* asking for EFS by name: refused before the device is even asked */
	fakedev_s9(&d, UD_BLOCKS);
	{
		struct flash f;
		CHECK(flash_open(&f, &fakedev_ops, &d, "EFS") == FLASH_NOT_WRITABLE);
		CHECK(flash_open(&f, &fakedev_ops, &d, "PARAM") == FLASH_NOT_WRITABLE);
		CHECK(flash_open(&f, &fakedev_ops, &d, "RECOVERY") == FLASH_NOT_WRITABLE);
	}

	/* a hash mismatch: refused, nothing written */
	snapshot(before);
	{
		uint8_t bad[32];
		memcpy(bad, sha, 32);
		bad[0] ^= 1;
		CHECK(try_boot(img, sizeof(img), bad) == FLASH_HASH);
		CHECK(unchanged(before));
		CHECK(fakedev_find(&d, "BOOT")->writes == 0);
	}

	/* a write that lands differently: written, and the read-back says so */
	d.corrupt_writes = 1;
	CHECK(try_boot(img, sizeof(img), sha) == FLASH_READBACK);
	d.corrupt_writes = 0;

	/* larger than the partition; not whole blocks */
	{
		struct flash f;
		static uint8_t odd[4096 + 100];
		uint8_t s[32];
		sha256(odd, sizeof(odd), s);
		CHECK(flash_open(&f, &fakedev_ops, &d, "BOOT") == FLASH_OK);
		CHECK(flash_write_at(&f, 0, odd, sizeof(odd), s) == FLASH_ALIGN);
		CHECK(flash_write_at(&f, fakedev_find(&d, "BOOT")->p.blocks * 4096 - 4096, img, 8192, sha) == FLASH_SIZE);
		flash_close(&f);
	}

	/* a boot.img that is not whole blocks: its last block keeps what the device had past the image's end */
	{
		static uint8_t odd[3 * 4096 + 1000];
		uint8_t s[32], bad[32];
		struct fakepart *bp = fakedev_find(&d, "BOOT");
		for (size_t i = 0; i < sizeof(odd); i++) {
			odd[i] = (uint8_t)(i * 13 + 1);
		}
		sha256(odd, sizeof(odd), s);
		memset(bp->data + 3 * 4096, 0xee, 4096);
		CHECK(try_boot(odd, sizeof(odd), s) == FLASH_OK);
		CHECK(memcmp(bp->data, odd, sizeof(odd)) == 0 && bp->data[3 * 4096 + 1000] == 0xee && bp->data[4 * 4096 - 1] == 0xee);
		uint64_t w = bp->writes;
		memcpy(bad, s, 32);
		bad[5] ^= 4;
		CHECK(try_boot(odd, sizeof(odd), bad) == FLASH_HASH && bp->writes == w);
		odd[7] ^= 1;
		sha256(odd, sizeof(odd), s);
		d.corrupt_writes = 1;
		CHECK(try_boot(odd, sizeof(odd), s) == FLASH_READBACK);
		d.corrupt_writes = 0;
	}

	/* one writer at a time */
	{
		struct flash f, g;
		CHECK(flash_open(&f, &fakedev_ops, &d, "BOOT") == FLASH_OK);
		CHECK(flash_open(&g, &fakedev_ops, &d, "USERDATA") == FLASH_BUSY);
		flash_close(&f);
		CHECK(flash_open(&g, &fakedev_ops, &d, "USERDATA") == FLASH_OK);
		flash_close(&g);
		d.lock_held = 1;
		CHECK(try_boot(img, sizeof(img), sha) == FLASH_BUSY);
		d.lock_held = 0;
	}

	/* a USERDATA chunk at 64 MiB, read back */
	{
		struct flash f;
		CHECK(flash_open(&f, &fakedev_ops, &d, "USERDATA") == FLASH_OK);
		CHECK(flash_write_at(&f, 64ull << 20, img, sizeof(img), sha) == FLASH_OK);
		flash_close(&f);
		CHECK(memcmp(fakedev_find(&d, "USERDATA")->data + (64ull << 20), img, sizeof(img)) == 0);
	}

	/* the protected partitions' hashes: every never-listed one the table has, and unchanged by the writes above */
	{
		static char a[8192], b[8192];
		CHECK(flash_protected_hashes(&fakedev_ops, &d, a, sizeof(a)) == FLASH_OK);
		CHECK(strstr(a, "EFS ") == a || strstr(a, "\nEFS ") != NULL);
		CHECK(strstr(a, "RADIO ") != NULL && strstr(a, "BOOT ") == NULL && strstr(a, "USERDATA ") == NULL);
		try_boot(img, sizeof(img), sha);
		CHECK(flash_protected_hashes(&fakedev_ops, &d, b, sizeof(b)) == FLASH_OK);
		CHECK(strcmp(a, b) == 0);
	}
	fakedev_free(&d);
	return CHECK_DONE("flash");
}
