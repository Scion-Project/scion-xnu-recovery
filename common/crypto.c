/* SPDX-License-Identifier: MIT-0 */
/* See crypto.h. Written from FIPS 180-4, RFC 2104, RFC 8018, FIPS 197 and RFC 3394. */
#include "crypto.h"

#include <string.h>

static uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }
static uint32_t rotl(uint32_t x, unsigned n) { return (x << n) | (x >> (32 - n)); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* ---- SHA-256 ---- */
static const uint32_t K256[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static void sha256_block(uint32_t h[8], const uint8_t *p)
{
	uint32_t w[64], a, b, c, d, e, f, g, hh;

	for (int i = 0; i < 16; i++) {
		w[i] = be32(p + 4 * i);
	}
	for (int i = 16; i < 64; i++) {
		uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
		uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
	for (int i = 0; i < 64; i++) {
		uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
		uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
		hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
	}
	h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha256_init(struct sha256 *s)
{
	static const uint32_t iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
		                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	memcpy(s->h, iv, sizeof(iv));
	s->bytes = 0;
	s->fill = 0;
}

void sha256_update(struct sha256 *s, const void *data, size_t len)
{
	const uint8_t *p = data;

	s->bytes += len;
	if (s->fill) {
		while (len && s->fill < 64) {
			s->buf[s->fill++] = *p++;
			len--;
		}
		if (s->fill < 64) {
			return;
		}
		sha256_block(s->h, s->buf);
		s->fill = 0;
	}
	while (len >= 64) {
		sha256_block(s->h, p);
		p += 64;
		len -= 64;
	}
	memcpy(s->buf, p, len);
	s->fill = (unsigned)len;
}

void sha256_final(struct sha256 *s, uint8_t out[SHA256_LEN])
{
	uint64_t bits = s->bytes * 8;
	uint8_t pad = 0x80, z = 0, l[8];

	sha256_update(s, &pad, 1);
	while (s->fill != 56) {
		sha256_update(s, &z, 1);
	}
	for (int i = 0; i < 8; i++) {
		l[i] = (uint8_t)(bits >> (56 - 8 * i));
	}
	sha256_update(s, l, 8);
	for (int i = 0; i < 8; i++) {
		put_be32(out + 4 * i, s->h[i]);
	}
}

void sha256(const void *data, size_t len, uint8_t out[SHA256_LEN])
{
	struct sha256 s;
	sha256_init(&s);
	sha256_update(&s, data, len);
	sha256_final(&s, out);
}

/* ---- SHA-1 ---- */
static void sha1_block(uint32_t h[5], const uint8_t *p)
{
	uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];

	for (int i = 0; i < 16; i++) {
		w[i] = be32(p + 4 * i);
	}
	for (int i = 16; i < 80; i++) {
		w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
	}
	for (int i = 0; i < 80; i++) {
		uint32_t f, k;
		if (i < 20) {
			f = (b & c) | (~b & d); k = 0x5a827999;
		} else if (i < 40) {
			f = b ^ c ^ d; k = 0x6ed9eba1;
		} else if (i < 60) {
			f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc;
		} else {
			f = b ^ c ^ d; k = 0xca62c1d6;
		}
		uint32_t t = rotl(a, 5) + f + e + k + w[i];
		e = d; d = c; c = rotl(b, 30); b = a; a = t;
	}
	h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

void sha1_init(struct sha1 *s)
{
	s->h[0] = 0x67452301; s->h[1] = 0xefcdab89; s->h[2] = 0x98badcfe; s->h[3] = 0x10325476; s->h[4] = 0xc3d2e1f0;
	s->bytes = 0;
	s->fill = 0;
}

void sha1_update(struct sha1 *s, const void *data, size_t len)
{
	const uint8_t *p = data;

	s->bytes += len;
	while (len) {
		size_t take = 64 - s->fill;
		if (take > len) {
			take = len;
		}
		memcpy(s->buf + s->fill, p, take);
		s->fill += (unsigned)take;
		p += take;
		len -= take;
		if (s->fill == 64) {
			sha1_block(s->h, s->buf);
			s->fill = 0;
		}
	}
}

void sha1_final(struct sha1 *s, uint8_t out[SHA1_LEN])
{
	uint64_t bits = s->bytes * 8;
	uint8_t pad = 0x80, z = 0, l[8];

	sha1_update(s, &pad, 1);
	while (s->fill != 56) {
		sha1_update(s, &z, 1);
	}
	for (int i = 0; i < 8; i++) {
		l[i] = (uint8_t)(bits >> (56 - 8 * i));
	}
	sha1_update(s, l, 8);
	for (int i = 0; i < 5; i++) {
		put_be32(out + 4 * i, s->h[i]);
	}
}

/* ---- HMAC ---- */
void hmac_sha1_v(const uint8_t *key, size_t klen, const struct piece *v, unsigned nv, uint8_t out[SHA1_LEN])
{
	uint8_t k[64], pad[64], inner[SHA1_LEN];
	struct sha1 s;

	memset(k, 0, sizeof(k));
	if (klen > 64) {
		sha1_init(&s);
		sha1_update(&s, key, klen);
		sha1_final(&s, k);
	} else {
		memcpy(k, key, klen);
	}
	for (int i = 0; i < 64; i++) {
		pad[i] = k[i] ^ 0x36;
	}
	sha1_init(&s);
	sha1_update(&s, pad, 64);
	for (unsigned i = 0; i < nv; i++) {
		sha1_update(&s, v[i].p, v[i].n);
	}
	sha1_final(&s, inner);
	for (int i = 0; i < 64; i++) {
		pad[i] = k[i] ^ 0x5c;
	}
	sha1_init(&s);
	sha1_update(&s, pad, 64);
	sha1_update(&s, inner, SHA1_LEN);
	sha1_final(&s, out);
}

void hmac_sha1(const uint8_t *key, size_t klen, const void *msg, size_t mlen, uint8_t out[SHA1_LEN])
{
	struct piece p = { msg, mlen };
	hmac_sha1_v(key, klen, &p, 1, out);
}

void hmac_sha256(const uint8_t *key, size_t klen, const void *msg, size_t mlen, uint8_t out[SHA256_LEN])
{
	uint8_t k[64], pad[64], inner[SHA256_LEN];
	struct sha256 s;

	memset(k, 0, sizeof(k));
	if (klen > 64) {
		sha256(key, klen, k);
	} else {
		memcpy(k, key, klen);
	}
	for (int i = 0; i < 64; i++) {
		pad[i] = k[i] ^ 0x36;
	}
	sha256_init(&s);
	sha256_update(&s, pad, 64);
	sha256_update(&s, msg, mlen);
	sha256_final(&s, inner);
	for (int i = 0; i < 64; i++) {
		pad[i] = k[i] ^ 0x5c;
	}
	sha256_init(&s);
	sha256_update(&s, pad, 64);
	sha256_update(&s, inner, SHA256_LEN);
	sha256_final(&s, out);
}

/* ---- PBKDF2-HMAC-SHA1 ---- */
void pbkdf2_sha1(const uint8_t *pw, size_t pwlen, const uint8_t *salt, size_t slen, unsigned rounds,
    uint8_t *out, size_t outlen)
{
	for (uint32_t block = 1; outlen; block++) {
		uint8_t ctr[4], u[SHA1_LEN], t[SHA1_LEN];
		struct piece v[2] = { { salt, slen }, { ctr, 4 } };

		put_be32(ctr, block);
		hmac_sha1_v(pw, pwlen, v, 2, u);
		memcpy(t, u, SHA1_LEN);
		for (unsigned r = 1; r < rounds; r++) {
			hmac_sha1(pw, pwlen, u, SHA1_LEN, u);
			for (int i = 0; i < SHA1_LEN; i++) {
				t[i] ^= u[i];
			}
		}
		size_t take = outlen < SHA1_LEN ? outlen : SHA1_LEN;
		memcpy(out, t, take);
		out += take;
		outlen -= take;
	}
}

/* ---- AES-128 (FIPS 197). The S-boxes are computed once from their definition (inverse in GF(2^8), then the affine map) ---- */
static uint8_t sbox[256], inv_sbox[256];
static int sbox_ready;

static uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }
static uint8_t gmul(uint8_t a, uint8_t b)
{
	uint8_t r = 0;
	while (b) {
		if (b & 1) {
			r ^= a;
		}
		a = xt(a);
		b >>= 1;
	}
	return r;
}

static void make_sbox(void)
{
	for (int i = 0; i < 256; i++) {
		uint8_t inv = 0;
		if (i) {
			for (int j = 1; j < 256; j++) {
				if (gmul((uint8_t)i, (uint8_t)j) == 1) {
					inv = (uint8_t)j;
					break;
				}
			}
		}
		uint8_t s = inv, x = inv;
		for (int r = 0; r < 4; r++) {
			x = (uint8_t)((x << 1) | (x >> 7));
			s ^= x;
		}
		s ^= 0x63;
		sbox[i] = s;
		inv_sbox[s] = (uint8_t)i;
	}
	sbox_ready = 1;
}

void aes128_init(struct aes128 *a, const uint8_t key[16])
{
	uint8_t rcon = 1;

	if (!sbox_ready) {
		make_sbox();
	}
	memcpy(a->rk, key, 16);
	for (int i = 16; i < 176; i += 4) {
		uint8_t t[4];
		memcpy(t, a->rk + i - 4, 4);
		if (i % 16 == 0) {
			uint8_t u = t[0];
			t[0] = (uint8_t)(sbox[t[1]] ^ rcon);
			t[1] = sbox[t[2]];
			t[2] = sbox[t[3]];
			t[3] = sbox[u];
			rcon = xt(rcon);
		}
		for (int j = 0; j < 4; j++) {
			a->rk[i + j] = a->rk[i + j - 16] ^ t[j];
		}
	}
}

static void add_round_key(uint8_t s[16], const uint8_t *rk)
{
	for (int i = 0; i < 16; i++) {
		s[i] ^= rk[i];
	}
}

void aes128_encrypt(const struct aes128 *a, const uint8_t in[16], uint8_t out[16])
{
	uint8_t s[16], t[16];

	memcpy(s, in, 16);
	add_round_key(s, a->rk);
	for (int round = 1; round <= 10; round++) {
		for (int i = 0; i < 16; i++) {
			s[i] = sbox[s[i]];
		}
		for (int c = 0; c < 4; c++) {           /* ShiftRows: column c takes row r from column c + r */
			for (int r = 0; r < 4; r++) {
				t[4 * c + r] = s[4 * ((c + r) % 4) + r];
			}
		}
		if (round != 10) {
			for (int c = 0; c < 4; c++) {
				uint8_t *col = t + 4 * c, a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
				col[0] = (uint8_t)(xt(a0) ^ xt(a1) ^ a1 ^ a2 ^ a3);
				col[1] = (uint8_t)(a0 ^ xt(a1) ^ xt(a2) ^ a2 ^ a3);
				col[2] = (uint8_t)(a0 ^ a1 ^ xt(a2) ^ xt(a3) ^ a3);
				col[3] = (uint8_t)(xt(a0) ^ a0 ^ a1 ^ a2 ^ xt(a3));
			}
		}
		memcpy(s, t, 16);
		add_round_key(s, a->rk + 16 * round);
	}
	memcpy(out, s, 16);
}

void aes128_decrypt(const struct aes128 *a, const uint8_t in[16], uint8_t out[16])
{
	uint8_t s[16], t[16];

	memcpy(s, in, 16);
	add_round_key(s, a->rk + 160);
	for (int round = 9; round >= 0; round--) {
		for (int c = 0; c < 4; c++) {           /* InvShiftRows */
			for (int r = 0; r < 4; r++) {
				t[4 * ((c + r) % 4) + r] = s[4 * c + r];
			}
		}
		for (int i = 0; i < 16; i++) {
			t[i] = inv_sbox[t[i]];
		}
		add_round_key(t, a->rk + 16 * round);
		if (round != 0) {
			for (int c = 0; c < 4; c++) {
				uint8_t *col = t + 4 * c, a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
				col[0] = (uint8_t)(gmul(a0, 14) ^ gmul(a1, 11) ^ gmul(a2, 13) ^ gmul(a3, 9));
				col[1] = (uint8_t)(gmul(a0, 9) ^ gmul(a1, 14) ^ gmul(a2, 11) ^ gmul(a3, 13));
				col[2] = (uint8_t)(gmul(a0, 13) ^ gmul(a1, 9) ^ gmul(a2, 14) ^ gmul(a3, 11));
				col[3] = (uint8_t)(gmul(a0, 11) ^ gmul(a1, 13) ^ gmul(a2, 9) ^ gmul(a3, 14));
			}
		}
		memcpy(s, t, 16);
	}
	memcpy(out, s, 16);
}

/* ---- RFC 3394 ---- */
int aes_key_unwrap(const uint8_t kek[16], const uint8_t *in, size_t inlen, uint8_t *out)
{
	struct aes128 a;
	uint8_t A[8], b[16];
	size_t n;

	if (inlen < 24 || inlen % 8) {
		return -1;
	}
	n = inlen / 8 - 1;
	aes128_init(&a, kek);
	memcpy(A, in, 8);
	memmove(out, in + 8, 8 * n);
	for (int j = 5; j >= 0; j--) {
		for (size_t i = n; i >= 1; i--) {
			uint64_t t = (uint64_t)n * (uint64_t)j + i;
			memcpy(b, A, 8);
			for (int k = 0; k < 8; k++) {
				b[7 - k] ^= (uint8_t)(t >> (8 * k));
			}
			memcpy(b + 8, out + 8 * (i - 1), 8);
			aes128_decrypt(&a, b, b);
			memcpy(A, b, 8);
			memcpy(out + 8 * (i - 1), b + 8, 8);
		}
	}
	for (int k = 0; k < 8; k++) {
		if (A[k] != 0xa6) {
			memset(out, 0, 8 * n);
			return -1;
		}
	}
	return 0;
}

void aes_key_wrap(const uint8_t kek[16], const uint8_t *in, size_t inlen, uint8_t *out)
{
	struct aes128 a;
	uint8_t A[8], b[16];
	size_t n = inlen / 8;

	aes128_init(&a, kek);
	memset(A, 0xa6, 8);
	memmove(out + 8, in, inlen);
	for (int j = 0; j <= 5; j++) {
		for (size_t i = 1; i <= n; i++) {
			uint64_t t = (uint64_t)n * (uint64_t)j + i;
			memcpy(b, A, 8);
			memcpy(b + 8, out + 8 * i, 8);
			aes128_encrypt(&a, b, b);
			memcpy(A, b, 8);
			for (int k = 0; k < 8; k++) {
				A[7 - k] ^= (uint8_t)(t >> (8 * k));
			}
			memcpy(out + 8 * i, b + 8, 8);
		}
	}
	memcpy(out, A, 8);
}

/* ---- helpers ---- */
void hex_encode(const uint8_t *in, size_t n, char *out)
{
	static const char d[] = "0123456789abcdef";
	for (size_t i = 0; i < n; i++) {
		out[2 * i] = d[in[i] >> 4];
		out[2 * i + 1] = d[in[i] & 15];
	}
	out[2 * n] = 0;
}

static int hexval(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

int hex_decode(const char *in, uint8_t *out, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		int h = hexval(in[2 * i]), l = h < 0 ? -1 : hexval(in[2 * i + 1]);
		if (h < 0 || l < 0) {
			return -1;
		}
		out[i] = (uint8_t)(h << 4 | l);
	}
	return hexval(in[2 * n]) >= 0 ? -1 : 0;
}

int ct_equal(const void *a, const void *b, size_t n)
{
	const volatile uint8_t *x = a, *y = b;
	uint8_t d = 0;
	for (size_t i = 0; i < n; i++) {
		d |= x[i] ^ y[i];
	}
	return d == 0;
}
