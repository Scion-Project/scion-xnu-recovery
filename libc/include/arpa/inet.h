/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_ARPA_INET_H
#define SXR_ARPA_INET_H
#include <netinet/in.h>
int inet_pton4(const char *s, uint32_t *be);    /* dotted quad to network order: 0, or -1 */
#endif
