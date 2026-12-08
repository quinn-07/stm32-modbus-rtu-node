#include "modbus.h"
#include <string.h>

uint16_t modbus_crc(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xffffu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            uint16_t poly = (crc & 1u) ? 0xa001u : 0u;
            crc = (uint16_t)((crc >> 1) ^ poly);
        }
    }
    return crc;
}

uint16_t adc_millivolts(uint16_t raw)
{
    return (uint16_t)(((uint32_t)raw * 3300u) / 4095u);
}

static uint16_t big16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static size_t finish(uint8_t *tx, size_t size)
{
    uint16_t crc = modbus_crc(tx, size);
    tx[size] = (uint8_t)crc;
    tx[size + 1] = (uint8_t)(crc >> 8);
    return size + 2;
}

static size_t exception(uint8_t *tx, uint8_t function, uint8_t reason)
{
    tx[0] = NODE_ID;
    tx[1] = function | 0x80u;
    tx[2] = reason;
    return finish(tx, 3);
}

size_t modbus_process(uint16_t regs[REG_COUNT], const uint8_t *rx, size_t length,
                      uint8_t tx[FRAME_CAP])
{
    if (length < 4 || length > FRAME_CAP || (rx[0] != NODE_ID && rx[0] != 0))
        return 0;
    if (modbus_crc(rx, length) != 0)
        return 0;

    const uint8_t fn = rx[1];
    const int broadcast = rx[0] == 0;
    if (broadcast && (fn != 6 || length != 8))
        return 0;
    if (fn != 3 && fn != 6)
        return exception(tx, fn, 1);
    if (length != 8)
        return exception(tx, fn, 3);

    const uint16_t address = big16(rx + 2);
    const uint16_t value = big16(rx + 4);
    if (fn == 6) {
        if (address != REG_LED && address != REG_AUX)
            return broadcast ? 0 : exception(tx, fn, 2);
        if (address == REG_LED && value > 1)
            return broadcast ? 0 : exception(tx, fn, 3);
        regs[address] = value;
        if (broadcast)
            return 0;
        memcpy(tx, rx, 8);
        return 8;
    }

    if (value == 0 || value > 125)
        return exception(tx, fn, 3);
    if (address >= REG_COUNT || value > REG_COUNT - address)
        return exception(tx, fn, 2);

    tx[0] = NODE_ID;
    tx[1] = fn;
    tx[2] = (uint8_t)(2u * value);
    for (uint16_t i = 0; i < value; ++i) {
        uint16_t v = regs[address + i];
        tx[3u + 2u*i] = (uint8_t)(v >> 8);
        tx[4u + 2u*i] = (uint8_t)v;
    }
    return finish(tx, 3u + 2u * value);
}
