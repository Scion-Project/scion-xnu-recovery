/* SPDX-License-Identifier: MIT-0 */
/* The MANIFEST of gate/channel/stage.sh and the root.chunks list: what is accepted, what is refused, and that the chunk
 * list's identity is the same number Python's json.dumps gives (tests/manifest_crossref.py checks the other side). */
#include "../common/crypto.h"
#include "../common/manifest.h"
#include "check.h"

#include <stdlib.h>

static const char good[] =
	"# Scion channel image (gate/channel/stage.sh 2026-12-17T22:40:50Z)\n"
	"name=T32-example\n"
	"boot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\n"
	"root_chunks_sha256=9224085d6f4e035e7a08e239972a844242c409bbbe1883f70dd44d6311af2448\n"
	"sk_commit=2807ec683a19208094cf9c0d5f2800f67f729c15\n"
	"sk_tree=33ffd0fa4707b9667ef133b92dee81af88e1fc43\n"
	"xnu_commit=53218dc5b0ac8ee62f41b44e3c072cf96b43bdf8\n"
	"boot_cmdline=sbgl=0 sweetfb_lh=1702 a=b=c\n"
	"note=train 32\n"
	"promoted=2026-12-18T09:44:43Z from runs/T32b\n";

static int parse(const char *t, struct manifest *m, const char **why)
{
	return manifest_parse(t, strlen(t), m, why);
}

static int bad(const char *t)
{
	struct manifest m;
	const char *why = NULL;
	int r = parse(t, &m, &why);
	return r == -1 && why != NULL;
}

int main(void)
{
	struct manifest m;
	const char *why = "";

	CHECK(parse(good, &m, &why) == 0);
	CHECK(strcmp(m.name, "T32-example") == 0 && m.has_root == 1);
	CHECK_HEX(m.boot_sha256, 32, "e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655");
	CHECK_HEX(m.root_chunks_sha256, 32, "9224085d6f4e035e7a08e239972a844242c409bbbe1883f70dd44d6311af2448");
	CHECK(strcmp(m.sk_commit, "2807ec683a19208094cf9c0d5f2800f67f729c15") == 0);
	CHECK(strcmp(m.note, "train 32") == 0);

	/* BOOT only, as stage.sh writes it */
	CHECK(parse("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\n"
	    "root_chunks_sha256=none (BOOT only; USERDATA as on the phone)\n", &m, &why) == 0 && m.has_root == 0);
	/* CRLF line ends */
	CHECK(parse("name=x\r\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\r\n"
	    "root_chunks_sha256=none\r\n", &m, &why) == 0);

	/* refused */
	CHECK(bad(""));
	CHECK(bad("name=x\nroot_chunks_sha256=none\n"));                              /* no boot hash */
	CHECK(bad("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\n")); /* no root line */
	CHECK(bad("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f87365\nroot_chunks_sha256=none\n"));
	CHECK(bad("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f8736555\nroot_chunks_sha256=none\n"));
	CHECK(bad("name=x\nboot_sha256=g6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\nroot_chunks_sha256=none\n"));
	CHECK(bad("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\n"
	    "boot_sha256=0000000000000000000000000000000000000000000000000000000000000000\nroot_chunks_sha256=none\n"));
	CHECK(bad("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\nroot_chunks_sha256=nonesuch\n"));
	CHECK(bad("name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\nroot_chunks_sha256=\n"));
	CHECK(bad("boot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\nroot_chunks_sha256=none\n")); /* no name */
	CHECK(bad("name=x\nthis line has no equals\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\nroot_chunks_sha256=none\n"));
	{
		char *big = malloc(3000);
		memset(big, 'a', 3000);
		memcpy(big, "note=", 5);
		big[2999] = 0;
		CHECK(bad(big));
		free(big);
	}
	{
		char nul[] = "name=x\nboot_sha256=e6aa1a32c8e38393f21e1160be4164584971fbaff707980d4e4fbc634f873655\nroot_chunks_sha256=none\nnote=a\0b\n";
		CHECK(manifest_parse(nul, sizeof(nul) - 1, &m, &why) == -1);
	}

	/* the chunk list: identity of a known list (the value json.dumps gives; tests/manifest_crossref.py) */
	{
		static uint8_t store[16][32];
		struct chunk_list c = { 0, store, 16 };
		const char *list = "[\"0000000000000000000000000000000000000000000000000000000000000000\", "
		    "\"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\"]";
		uint8_t id[32];
		CHECK(chunks_parse(list, strlen(list), &c, &why) == 0 && c.count == 2);
		chunks_identity(&c, id);
		sha256(list, strlen(list), store[15]);
		CHECK(memcmp(id, store[15], 32) == 0);           /* canonical text in, the same hash out */
		/* the same list without the spaces is the same list, and the same identity */
		const char *tight = "[\"0000000000000000000000000000000000000000000000000000000000000000\",\n"
		    "\"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\"]\n";
		uint8_t id2[32];
		CHECK(chunks_parse(tight, strlen(tight), &c, &why) == 0);
		chunks_identity(&c, id2);
		CHECK(memcmp(id, id2, 32) == 0);
		CHECK(chunks_parse("[]", 2, &c, &why) == -1);
		CHECK(chunks_parse("[\"00\"]", 6, &c, &why) == -1);
		CHECK(chunks_parse(list, strlen(list) - 1, &c, &why) == -1);    /* no closing bracket */
		struct chunk_list small = { 0, store, 1 };
		CHECK(chunks_parse(list, strlen(list), &small, &why) == -1);    /* more chunks than room */
	}
	return CHECK_DONE("manifest");
}
