/* SPDX-License-Identifier: MIT-0 */
#include "manifest.h"
#include "crypto.h"

#include <string.h>

static int key_is(const char *line, size_t klen, const char *key)
{
	return strlen(key) == klen && memcmp(line, key, klen) == 0;
}

static void copy_text(char *dst, size_t cap, const char *src, size_t n)
{
	if (n >= cap) {
		n = cap - 1;
	}
	memcpy(dst, src, n);
	dst[n] = 0;
}

static int hash64(const char *v, size_t n, uint8_t out[32])
{
	char tmp[65];
	if (n != 64) {
		return -1;
	}
	memcpy(tmp, v, 64);
	tmp[64] = 0;
	return hex_decode(tmp, out, 32);
}

int manifest_parse(const char *text, size_t len, struct manifest *m, const char **why)
{
	int seen_boot = 0, seen_root = 0, seen_name = 0;
	size_t pos = 0;

	memset(m, 0, sizeof(*m));
	while (pos < len) {
		size_t end = pos, klen, vlen;
		const char *line = text + pos, *eq, *val;

		while (end < len && text[end] != '\n') {
			end++;
		}
		size_t n = end - pos;
		pos = end + 1;
		if (n && line[n - 1] == '\r') {
			n--;
		}
		if (n > MANIFEST_LINE_MAX) {
			*why = "a MANIFEST line is longer than 1024 bytes";
			return -1;
		}
		if (n == 0 || line[0] == '#') {
			continue;
		}
		eq = memchr(line, '=', n);
		if (!eq) {
			*why = "a MANIFEST line has no '='";
			return -1;
		}
		klen = (size_t)(eq - line);
		val = eq + 1;
		vlen = n - klen - 1;
		if (memchr(line, 0, n)) {
			*why = "the MANIFEST has a NUL byte";
			return -1;
		}
		if (key_is(line, klen, "boot_sha256")) {
			if (seen_boot++) {
				*why = "boot_sha256 is given twice";
				return -1;
			}
			if (hash64(val, vlen, m->boot_sha256)) {
				*why = "boot_sha256 is not 64 hex digits";
				return -1;
			}
		} else if (key_is(line, klen, "root_chunks_sha256")) {
			if (seen_root++) {
				*why = "root_chunks_sha256 is given twice";
				return -1;
			}
			if (vlen >= 4 && memcmp(val, "none", 4) == 0 && (vlen == 4 || val[4] == ' ')) {
				m->has_root = 0;
			} else if (hash64(val, vlen, m->root_chunks_sha256) == 0) {
				m->has_root = 1;
			} else {
				*why = "root_chunks_sha256 is neither 64 hex digits nor none";
				return -1;
			}
		} else if (key_is(line, klen, "name")) {
			if (seen_name++) {
				*why = "name is given twice";
				return -1;
			}
			copy_text(m->name, sizeof(m->name), val, vlen);
		} else if (key_is(line, klen, "sk_commit")) {
			copy_text(m->sk_commit, sizeof(m->sk_commit), val, vlen);
		} else if (key_is(line, klen, "xnu_commit")) {
			copy_text(m->xnu_commit, sizeof(m->xnu_commit), val, vlen);
		} else if (key_is(line, klen, "note")) {
			copy_text(m->note, sizeof(m->note), val, vlen);
		}
		/* other keys (sk_tree, boot_cmdline, promoted ...) are shown by the UI from the text, not decided on */
	}
	if (!seen_boot) {
		*why = "the MANIFEST has no boot_sha256";
		return -1;
	}
	if (!seen_root) {
		*why = "the MANIFEST has no root_chunks_sha256 (write none for a BOOT-only image)";
		return -1;
	}
	if (!seen_name || !m->name[0]) {
		*why = "the MANIFEST has no name";
		return -1;
	}
	return 0;
}

static size_t skip_ws(const char *t, size_t i, size_t len)
{
	while (i < len && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) {
		i++;
	}
	return i;
}

int chunks_parse(const char *t, size_t len, struct chunk_list *c, const char **why)
{
	size_t i = skip_ws(t, 0, len);

	c->count = 0;
	if (i >= len || t[i] != '[') {
		*why = "root.chunks is not a JSON list";
		return -1;
	}
	i = skip_ws(t, i + 1, len);
	if (i < len && t[i] == ']') {
		*why = "root.chunks is empty";
		return -1;
	}
	for (;;) {
		if (i + 66 > len || t[i] != '"' || t[i + 65] != '"') {
			*why = "root.chunks: an entry is not a quoted 64-digit hash";
			return -1;
		}
		if (c->count >= c->capacity) {
			*why = "root.chunks has more chunks than USERDATA can hold";
			return -1;
		}
		if (hash64(t + i + 1, 64, c->sha256[c->count])) {
			*why = "root.chunks: an entry is not hex";
			return -1;
		}
		c->count++;
		i = skip_ws(t, i + 66, len);
		if (i < len && t[i] == ',') {
			i = skip_ws(t, i + 1, len);
			continue;
		}
		if (i < len && t[i] == ']') {
			i = skip_ws(t, i + 1, len);
			if (i != len) {
				*why = "root.chunks has text after the list";
				return -1;
			}
			return 0;
		}
		*why = "root.chunks: expected ',' or ']'";
		return -1;
	}
}

void chunks_identity(const struct chunk_list *c, uint8_t out[32])
{
	struct sha256 s;
	char hex[65];

	sha256_init(&s);
	sha256_update(&s, "[", 1);
	for (uint32_t i = 0; i < c->count; i++) {
		if (i) {
			sha256_update(&s, ", ", 2);
		}
		hex_encode(c->sha256[i], 32, hex);
		sha256_update(&s, "\"", 1);
		sha256_update(&s, hex, 64);
		sha256_update(&s, "\"", 1);
	}
	sha256_update(&s, "]", 1);
	sha256_final(&s, out);
}
