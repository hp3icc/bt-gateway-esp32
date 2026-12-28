/* Red por el puerto Ethernet (W5500). */
#pragma once
#include <stdbool.h>

void net_start(void);
bool net_up(void);                        /* con direccion IP */
void net_status(void);
bool net_internet(void);
const char *net_address(void);
