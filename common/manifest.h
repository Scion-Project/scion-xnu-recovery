/* SPDX-License-Identifier: MIT-0 */
/*
 * A channel image's MANIFEST, as scion-kernel's gate/channel/stage.sh writes it: "key=value" lines, '#' comments.
 *
 *   name=T32-...
 *   boot_sha256=<64 hex>                       sha256 of boot.img, the whole file
 *   root_chunks_sha256=<64 hex>                sha256 of the JSON list of root.img's 64 MiB chunk sha256s, exactly as
 *                                              Python's json.dumps(list) prints it: ["<hex>", "<hex>", ...]
 *     or root_chunks_sha256=none (...)         BOOT only: USERDATA is left as it is
 *   sk_commit= sk_tree= xnu_commit= boot_cmdline= note= promoted=    (kept, shown, not checked)
 *
 * The parser is strict where a value is used to decide a write: a hash that is not 64 hex digits, a key given twice, a
 * line longer than MANIFEST_LINE_MAX or a missing boot_sha256 refuses the whole MANIFEST.
 *
 * root.chunks (the recovery's addition; see docs/DESIGN.md "Install protocol") lists the chunk hashes themselves, so
 * each 64 MiB piece is checked before it is written. chunks_parse() reads it; chunks_identity() gives the hash that
 * must equal root_chunks_sha256.
 */
#ifndef SXR_MANIFEST_H
#define SXR_MANIFEST_H

#include <stddef.h>
#include <stdint.h>

#define MANIFEST_LINE_MAX 1024
#define MANIFEST_TEXT_MAX 64
#define ROOT_CHUNK_BYTES (64ull << 20)

struct manifest {
	char name[MANIFEST_TEXT_MAX];
	uint8_t boot_sha256[32];
	int has_root;                   /* 0: root_chunks_sha256=none, BOOT only */
	uint8_t root_chunks_sha256[32];
	char sk_commit[48], xnu_commit[48];
	char note[256];
};

/* 0, or -1 with *why set to a sentence */
int manifest_parse(const char *text, size_t len, struct manifest *m, const char **why);

struct chunk_list {
	uint32_t count;
	uint8_t (*sha256)[32];          /* count entries, caller's storage */
	uint32_t capacity;
};
/* the JSON list ["hex", ...]; 0 or -1 (*why) */
int chunks_parse(const char *text, size_t len, struct chunk_list *c, const char **why);
/* sha256 of the canonical JSON of the list (json.dumps): what root_chunks_sha256 is */
void chunks_identity(const struct chunk_list *c, uint8_t out[32]);

#endif
