#pragma once

/* Obfuscated string accessors (implemented in obfuscation.cpp) */
#ifdef __cplusplus
extern "C" {
#endif

const char *obf_ipify_host(void);
const char *obf_duckdns_host(void);
const char *obf_duckdns_update_fmt(void);

#ifdef __cplusplus
}
#endif
