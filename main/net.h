/* Red por el puerto Ethernet (W5500). */
#pragma once
#include <stdbool.h>

struct settings;
void net_start(const struct settings *s);
bool net_up(void);                        /* con direccion IP */
void net_status(void);
bool net_internet(void);
const char *net_address(void);
bool net_cable(void);
