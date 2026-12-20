/* SPDX-License-Identifier: MIT-0 */
/*
 * Every safety check in the recovery is written `if (SXR_CHECK(n) && <the check fails>) refuse;`. In the recovery
 * and in the normal test builds SXR_BREAK is 0, so SXR_CHECK(n) is 1 and every check runs. tests/mutants.sh builds
 * the tests once per check with -DSXR_BREAK=n, which removes check n alone, and requires the tests to fail: a check
 * that the tests do not miss when it is gone is not being tested. Numbers: flash 1-19, wpa 20-39, manifest and
 * channel 40-59, usb 60-79.
 */
#ifndef SXR_MUTATE_H
#define SXR_MUTATE_H
#ifndef SXR_BREAK
#define SXR_BREAK 0
#endif
#define SXR_CHECK(n) (SXR_BREAK != (n))
#endif
