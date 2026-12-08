#ifndef NODE_DHT11_H
#define NODE_DHT11_H
#include "modbus.h"
typedef enum { ENV_WAIT, ENV_OK, ENV_STALE, ENV_MISSING } EnvStatus;
void dht11_init(void);
EnvStatus dht11_poll(uint32_t now, uint16_t regs[REG_COUNT]);
void dht11_timeout_irq(void);
#endif
