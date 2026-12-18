#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MacDnsState MacDnsState;
typedef struct MacDns {
    MacDnsState* state;
} MacDns;

enum {
    kDnsTimeoutSeconds = 120,
    kDnsUnavailable = -1,
    kDnsTimeout = -2,
    kDnsBadName = -23041,
    kDnsNoServer = -23044,
    kDnsNotFound = -23045
};

int mac_dns_is_name(const char* name);
short mac_dns_start(MacDns* query, const char* name);
/* 0 pending, 1 resolved (MacTCP network order), negative on failure. */
short mac_dns_poll(MacDns* query, unsigned long* address);
void mac_dns_cancel(MacDns* query);

#ifdef __cplusplus
}
#endif
