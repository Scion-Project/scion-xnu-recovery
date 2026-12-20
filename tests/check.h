/* SPDX-License-Identifier: MIT-0 */
/* The host tests' few macros: every failed check is printed and counted; main returns the count. */
#ifndef SXR_CHECK_H
#define SXR_CHECK_H
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static int check_failures, check_count;
#define CHECK(cond) do { check_count++; if (!(cond)) { check_failures++; \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_HEX(buf, n, want) do { char _h[2 * (n) + 1]; hex_encode((const uint8_t *)(buf), (n), _h); check_count++; \
	if (strcmp(_h, (want)) != 0) { check_failures++; printf("FAIL %s:%d: %s\n  got  %s\n  want %s\n", \
	__FILE__, __LINE__, #buf, _h, (want)); } } while (0)
#define CHECK_DONE(name) (printf("%s: %d checks, %d failed\n", (name), check_count, check_failures), check_failures != 0)
#endif
