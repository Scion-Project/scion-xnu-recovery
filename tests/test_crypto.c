/* SPDX-License-Identifier: MIT-0 */
/* Known-answer tests: FIPS 180-4 examples, RFC 2202/4231 HMAC, FIPS 197 appendix C.1, RFC 3394 4.1, and the
 * IEEE 802.11 PSK (passphrase to PMK) vectors. */
#include "../common/crypto.h"
#include "check.h"

int main(void)
{
	uint8_t out[64];

	sha256("abc", 3, out);
	CHECK_HEX(out, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	sha256("", 0, out);
	CHECK_HEX(out, 32, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	{
		const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
		struct sha256 s;
		sha256_init(&s);
		for (size_t i = 0; i < strlen(m); i++) {
			sha256_update(&s, m + i, 1);    /* byte at a time: the buffering path */
		}
		sha256_final(&s, out);
		CHECK_HEX(out, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	}
	{
		struct sha1 s;
		sha1_init(&s);
		sha1_update(&s, "abc", 3);
		sha1_final(&s, out);
		CHECK_HEX(out, 20, "a9993e364706816aba3e25717850c26c9cd0d89d");
	}
	{
		uint8_t key[20];
		memset(key, 0x0b, 20);
		hmac_sha1(key, 20, "Hi There", 8, out);
		CHECK_HEX(out, 20, "b617318655057264e28bc0b6fb378c8ef146be00");
		hmac_sha256(key, 20, "Hi There", 8, out);
		CHECK_HEX(out, 32, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
	}
	/* IEEE 802.11 (Annex J, "Test vectors for the PSK mapping") */
	pbkdf2_sha1((const uint8_t *)"password", 8, (const uint8_t *)"IEEE", 4, 4096, out, 32);
	CHECK_HEX(out, 32, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
	pbkdf2_sha1((const uint8_t *)"ThisIsAPassword", 15, (const uint8_t *)"ThisIsASSID", 11, 4096, out, 32);
	CHECK_HEX(out, 32, "0dc0d6eb90555ed6419756b9a15ec3e3209b63df707dd508d14581f8982721af");
	{
		uint8_t k[16], p[16], c[16];
		struct aes128 a;
		hex_decode("000102030405060708090a0b0c0d0e0f", k, 16);
		hex_decode("00112233445566778899aabbccddeeff", p, 16);
		aes128_init(&a, k);
		aes128_encrypt(&a, p, c);
		CHECK_HEX(c, 16, "69c4e0d86a7b0430d8cdb78070b4c55a");
		aes128_decrypt(&a, c, c);
		CHECK_HEX(c, 16, "00112233445566778899aabbccddeeff");
	}
	{
		uint8_t kek[16], key[16], wrapped[24], back[16];
		hex_decode("000102030405060708090a0b0c0d0e0f", kek, 16);
		hex_decode("00112233445566778899aabbccddeeff", key, 16);
		aes_key_wrap(kek, key, 16, wrapped);
		CHECK_HEX(wrapped, 24, "1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5");
		CHECK(aes_key_unwrap(kek, wrapped, 24, back) == 0);
		CHECK_HEX(back, 16, "00112233445566778899aabbccddeeff");
		wrapped[5] ^= 1;
		CHECK(aes_key_unwrap(kek, wrapped, 24, back) == -1);   /* a damaged wrap is refused */
	}
	CHECK(hex_decode("az", out, 1) == -1);
	CHECK(hex_decode("abcd", out, 1) == -1);   /* longer than asked for */
	CHECK(ct_equal("abc", "abc", 3) && !ct_equal("abc", "abd", 3));
	return CHECK_DONE("crypto");
}
