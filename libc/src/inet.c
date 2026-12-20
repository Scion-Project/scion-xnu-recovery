/* SPDX-License-Identifier: MIT-0 */
#include <arpa/inet.h>

int inet_pton4(const char *s, uint32_t *be)
{
	unsigned v = 0, part = 0, n = 0, dig = 0;
	for (;; s++) {
		if (*s >= '0' && *s <= '9') {
			part = part * 10 + (unsigned)(*s - '0');
			if (part > 255 || ++dig > 3) return -1;
		} else if (*s == '.' || *s == 0) {
			if (!dig || n == 4) return -1;
			v = v << 8 | part;
			n++;
			part = dig = 0;
			if (!*s) break;
		} else {
			return -1;
		}
	}
	if (n != 4) return -1;
	*be = __builtin_bswap32(v);
	return 0;
}
