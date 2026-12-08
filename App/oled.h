#ifndef NODE_OLED_H
#define NODE_OLED_H
#include "dht11.h"
void oled_init(uint32_t now);
void oled_poll(uint32_t now, const uint16_t regs[REG_COUNT], EnvStatus env);
#endif
