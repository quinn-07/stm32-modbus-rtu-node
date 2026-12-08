/* Drive the real display state machine with a fake I2C transmitter. */
#include "node.h"
#include "oled.h"
#include "font6x8.inc"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

I2C_HandleTypeDef hi2c1;
unsigned int bench_i2c_busy;
static uint8_t *pixels;
static unsigned int setups, frames, resets;
static uint16_t regs[REG_COUNT] = {0, 1909, 1538, 25, 52, 0};
void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *i2c);
void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *i2c);

int HAL_I2C_Master_Transmit_IT(I2C_HandleTypeDef *i2c, uint16_t addr, uint8_t *p, uint16_t n)
{
    assert(i2c == &hi2c1 && addr == 0x78 && !bench_i2c_busy);
    if (p[0] == 0) {
        assert(p[1] == 0xae && p[n - 1] == 0xaf);
        ++setups;
    } else {
        assert(p[0] == 0x40 && n == 1025);
        pixels = p + 1;
        ++frames;
    }
    return HAL_OK;
}

int HAL_I2C_DeInit(I2C_HandleTypeDef *i2c)
{
    assert(i2c == &hi2c1);
    ++resets;
    return HAL_OK;
}

int HAL_I2C_Init(I2C_HandleTypeDef *i2c)
{
    assert(i2c == &hi2c1);
    return HAL_OK;
}

static void expect_line(unsigned int page, const char *s)
{
    uint8_t expected[128] = {0};
    assert(strlen(s) <= 21);
    for (size_t c = 0; s[c]; ++c)
        memcpy(expected + 6 * c, glyphs[(unsigned char)s[c] - 32], 5);
    assert(!memcmp(pixels + page * 128, expected, 128));
}

static void frame_case(const char *dump_path)
{
    uint8_t saved[1024];
    oled_init(0);
    oled_poll(99, regs, ENV_OK); assert(setups == 0);
    oled_poll(100, regs, ENV_OK); assert(setups == 1);
    HAL_I2C_MasterTxCpltCallback(&hi2c1);
    oled_poll(101, regs, ENV_OK);
    oled_poll(102, regs, ENV_OK);
    assert(frames == 1);
    expect_line(0, "MODBUS SLAVE    ID:01");
    expect_line(2, "LED[0]: OFF");
    expect_line(4, "ADC[1]:1909 1538mV");
    expect_line(6, "T[3]:25C RH[4]:52%");
    for (unsigned int i = 1; i < 8; i += 2) expect_line(i, "");
    if (dump_path) {
        FILE *out = fopen(dump_path, "wb");
        assert(out && fwrite(pixels, 1, sizeof saved, out) == sizeof saved);
        assert(fclose(out) == 0);
    }
    memcpy(saved, pixels, sizeof saved);
    regs[REG_LED] = 1;
    oled_poll(120, regs, ENV_STALE);
    assert(!memcmp(saved, pixels, sizeof saved)); /* the active packet is immutable */
    HAL_I2C_MasterTxCpltCallback(&hi2c1);
    oled_poll(125, regs, ENV_STALE);
    oled_poll(301, regs, ENV_STALE); assert(frames == 1);
    oled_poll(302, regs, ENV_STALE); assert(frames == 2);
    expect_line(2, "LED[0]: ON");
    expect_line(6, "STALE: 25C 52%");
}

static void recovery_case(void)
{
    uint32_t base = 0xfffffff0u; /* all deadlines cross the HAL tick wrap */
    oled_init(base);
    bench_i2c_busy = 1;
    oled_poll(base + 100, regs, ENV_WAIT);
    oled_poll(base + 110, regs, ENV_WAIT);
    assert(resets == 1 && setups == 0);
    bench_i2c_busy = 0;
    oled_poll(base + 1109, regs, ENV_WAIT); assert(setups == 0);
    oled_poll(base + 1110, regs, ENV_WAIT); assert(setups == 1);
    HAL_I2C_ErrorCallback(&hi2c1);
    oled_poll(base + 1111, regs, ENV_WAIT); assert(resets == 2);
    oled_poll(base + 2111, regs, ENV_WAIT); assert(setups == 2);
    oled_poll(base + 2171, regs, ENV_WAIT); assert(resets == 3); /* lost completion */
    oled_poll(base + 3171, regs, ENV_MISSING); assert(setups == 3);
    HAL_I2C_MasterTxCpltCallback(&hi2c1);
    oled_poll(base + 3172, regs, ENV_MISSING);
    oled_poll(base + 3173, regs, ENV_MISSING);
    assert(frames == 1);
    expect_line(6, "DHT: NO VALID SAMPLE");
}

int main(int argc, char **argv)
{
    assert(argc >= 2);
    if (!strcmp(argv[1], "frame")) frame_case(argc > 2 ? argv[2] : NULL);
    else if (!strcmp(argv[1], "recovery")) recovery_case();
    else abort();
    return 0;
}
