#pragma once
#include <stdint.h>
enum { NET_OK, NET_SERVICE, NET_DNS, NET_CONNECT, NET_TLS, NET_RESPONSE, NET_CANCEL, NET_LIMIT };
int release_get(char url[3072], uint8_t *data, uint32_t capacity, uint32_t *received,
                int download, int (*cancelled)(void));

#define UPDATE_MIRROR "https://raw.githubusercontent.com/PhantaAura/RockMan3DS/main/docs/update.txt"
int network_detail(void);
