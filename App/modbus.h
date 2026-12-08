#ifndef NODE_MODBUS_H
#define NODE_MODBUS_H
#include <stddef.h>
#include <stdint.h>

enum { NODE_ID = 1, FRAME_CAP = 64 };
enum { REG_LED, REG_ADC, REG_MV, REG_TEMP, REG_RH, REG_AUX, REG_COUNT };

uint16_t modbus_crc(const uint8_t *data, size_t length);
uint16_t adc_millivolts(uint16_t raw);
/* Returns reply size. A valid broadcast write changes regs and returns zero.
 * rx and tx are distinct buffers; tx has room for FRAME_CAP bytes. */
size_t modbus_process(uint16_t regs[REG_COUNT], const uint8_t *rx, size_t length,
                      uint8_t tx[FRAME_CAP]);
#endif
