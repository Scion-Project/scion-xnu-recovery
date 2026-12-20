/* SPDX-License-Identifier: MIT-0 */
/*
 * The hashes and ciphers the recovery needs, written from the public specifications:
 * SHA-256 and SHA-1 (FIPS 180-4), HMAC (RFC 2104), PBKDF2 (RFC 8018), AES-128 (FIPS 197) and
 * the AES key wrap (RFC 3394). No other implementation's code was used. Portable C, no
 * allocation, no I/O: the same file runs on the phone and in the host tests.
 */
#ifndef SXR_CRYPTO_H
#define SXR_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#define SHA256_LEN 32
#define SHA1_LEN 20

struct sha256 {
	uint32_t h[8];
	uint64_t bytes;
	uint8_t buf[64];
	unsigned fill;
};
void sha256_init(struct sha256 *s);
void sha256_update(struct sha256 *s, const void *data, size_t len);
void sha256_final(struct sha256 *s, uint8_t out[SHA256_LEN]);
void sha256(const void *data, size_t len, uint8_t out[SHA256_LEN]);

struct sha1 {
	uint32_t h[5];
	uint64_t bytes;
	uint8_t buf[64];
	unsigned fill;
};
void sha1_init(struct sha1 *s);
void sha1_update(struct sha1 *s, const void *data, size_t len);
void sha1_final(struct sha1 *s, uint8_t out[SHA1_LEN]);

/* HMAC over a list of (pointer, length) pieces, so callers need not concatenate */
struct piece {
	const void *p;
	size_t n;
};
void hmac_sha1_v(const uint8_t *key, size_t klen, const struct piece *v, unsigned nv, uint8_t out[SHA1_LEN]);
void hmac_sha1(const uint8_t *key, size_t klen, const void *msg, size_t mlen, uint8_t out[SHA1_LEN]);
void hmac_sha256(const uint8_t *key, size_t klen, const void *msg, size_t mlen, uint8_t out[SHA256_LEN]);

/* PBKDF2 with HMAC-SHA1 (the WPA2 passphrase to PMK: 4096 rounds, 32 bytes) */
void pbkdf2_sha1(const uint8_t *pw, size_t pwlen, const uint8_t *salt, size_t slen, unsigned rounds,
    uint8_t *out, size_t outlen);

struct aes128 {
	uint8_t rk[176];
};
void aes128_init(struct aes128 *a, const uint8_t key[16]);
void aes128_encrypt(const struct aes128 *a, const uint8_t in[16], uint8_t out[16]);
void aes128_decrypt(const struct aes128 *a, const uint8_t in[16], uint8_t out[16]);
/* RFC 3394 unwrap: in is n+8 bytes (n a multiple of 8, >= 16); 0 and out filled, or -1 (integrity check failed) */
int aes_key_unwrap(const uint8_t kek[16], const uint8_t *in, size_t inlen, uint8_t *out);
/* RFC 3394 wrap (the tests' access point needs it): out is inlen + 8 bytes */
void aes_key_wrap(const uint8_t kek[16], const uint8_t *in, size_t inlen, uint8_t *out);

void hex_encode(const uint8_t *in, size_t n, char *out);       /* out: 2n + 1 bytes, lower case */
int hex_decode(const char *in, uint8_t *out, size_t n);        /* exactly 2n hex digits: 0, else -1 */
int ct_equal(const void *a, const void *b, size_t n);          /* 1 when equal; time independent of the contents */

#endif
