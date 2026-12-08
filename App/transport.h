#ifndef NODE_TRANSPORT_H
#define NODE_TRANSPORT_H
#include "modbus.h"
void transport_init(void);
void transport_poll(uint16_t regs[REG_COUNT]);
void transport_gap_timeout_irq(void);
#endif
