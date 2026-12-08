#include "oled.h"
#include "node.h"
#include <string.h>
#include "font6x8.inc"

enum { OLED_ADDR = 0x3c << 1, WIDTH = 128, PAGES = 8, REFRESH_MS = 200 };
typedef enum { NEED_INIT, INIT_ACTIVE, READY, FRAME_ACTIVE } DisplayState;
typedef enum { BUS_WAIT, BUS_DONE, BUS_ERROR } BusEvent;

static DisplayState display;
static volatile BusEvent bus;
static uint32_t due, started;
static uint8_t frame[1 + WIDTH * PAGES];
static uint8_t setup[] = {
    0x00, 0xae, 0xd5, 0x80, 0xa8, 0x3f, 0xd3, 0x00, 0x40, 0x8d, 0x14,
    0x20, 0x00, 0xa1, 0xc8, 0xda, 0x12, 0x81, 0x7f, 0xd9, 0xf1, 0xdb,
    0x40, 0xa4, 0xa6, 0x21, 0, 127, 0x22, 0, 7, 0xaf
};
volatile uint32_t oled_retries;

static unsigned text_at(unsigned page, unsigned col, const char *s)
{
    uint8_t *p = frame + 1 + page * WIDTH;
    for (; *s && col < WIDTH / 6; ++col, ++s) {
        unsigned glyph = (unsigned char)*s;
        if (glyph < 32 || glyph > 126) glyph = '?';
        memcpy(p + 6 * col, glyphs[glyph - 32], 5);
    }
    return col;
}

static unsigned number_at(unsigned page, unsigned col, uint16_t value)
{
    char digits[6];
    char *begin = digits + sizeof digits - 1;
    *begin = '\0';
    do {
        *--begin = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    return text_at(page, col, begin);
}

static void render(const uint16_t regs[REG_COUNT], EnvStatus env)
{
    memset(frame + 1, 0, sizeof frame - 1);
    frame[0] = 0x40; /* one control byte, followed by a full horizontal window */
    unsigned col = text_at(0, 0, "MODBUS SLAVE    ID:");
    if (NODE_ID < 10) col = text_at(0, col, "0");
    number_at(0, col, NODE_ID);
    text_at(2, 0, regs[REG_LED] ? "LED[0]: ON" : "LED[0]: OFF");
    col = text_at(4, 0, "ADC[1]:");
    col = number_at(4, col, regs[REG_ADC]);
    col = number_at(4, col + 1, regs[REG_MV]);
    text_at(4, col, "mV");
    if (env == ENV_OK || env == ENV_STALE) {
        col = text_at(6, 0, env == ENV_OK ? "T[3]:" : "STALE: ");
        col = number_at(6, col, regs[REG_TEMP]);
        col = text_at(6, col, env == ENV_OK ? "C RH[4]:" : "C ");
        col = number_at(6, col, regs[REG_RH]);
        text_at(6, col, "%");
    } else {
        text_at(6, 0, env == ENV_WAIT ? "DHT: WAIT" : "DHT: NO VALID SAMPLE");
    }
}

void oled_init(uint32_t now)
{
    display = NEED_INIT;
    due = now + 100;
}

static void retry_later(uint32_t now)
{
    /* Reset the peripheral and address window after a NACK, stuck BUSY or
     * interrupted frame. A disconnected screen costs one attempt per second. */
    HAL_I2C_DeInit(&hi2c1);
    HAL_I2C_Init(&hi2c1);
    bus = BUS_WAIT;
    display = NEED_INIT;
    due = now + 1000;
    ++oled_retries;
}

void oled_poll(uint32_t now, const uint16_t regs[REG_COUNT], EnvStatus env)
{
    if (display == INIT_ACTIVE || display == FRAME_ACTIVE) {
        if (bus == BUS_ERROR || (bus != BUS_DONE && now - started >= 60u)) {
            retry_later(now);
        } else if (bus == BUS_DONE) {
            due = display == INIT_ACTIVE ? now + 1u : started + REFRESH_MS;
            display = READY;
        }
        return;
    }
    if ((int32_t)(now - due) < 0) return;
    /* The F1 HAL's _IT entry point waits synchronously if BUSY is already set. */
    if (__HAL_I2C_GET_FLAG(&hi2c1, I2C_FLAG_BUSY)) {
        if (now - due >= 10u) retry_later(now);
        return;
    }

    uint8_t *packet = setup;
    uint16_t length = sizeof setup;
    if (display == READY) {
        render(regs, env);
        packet = frame;
        length = sizeof frame;
        display = FRAME_ACTIVE;
    } else {
        display = INIT_ACTIVE;
    }
    started = now;
    bus = BUS_WAIT;
    if (HAL_I2C_Master_Transmit_IT(&hi2c1, OLED_ADDR, packet, length) != HAL_OK)
        retry_later(now);
}

void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *i2c)
{
    if (i2c == &hi2c1) bus = BUS_DONE;
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *i2c)
{
    if (i2c == &hi2c1) bus = BUS_ERROR;
}
