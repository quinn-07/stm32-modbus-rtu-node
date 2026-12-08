#include "node.h"
#include "transport.h"
#include "rtu_timing.h"
#include "dht11.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ExtiRegs exti_regs;
static TimerRegs timer_regs;
static AfioRegs afio_regs;
static GpioRegs pa, pc;
ExtiRegs *EXTI = &exti_regs;
TimerRegs *TIM2 = &timer_regs;
AfioRegs *AFIO = &afio_regs;
GpioRegs *DHT_GPIO_Port = &pa, *LED_GPIO_Port = &pc;
UART_HandleTypeDef huart1;
TIM_HandleTypeDef htim2;
static uint16_t regs[REG_COUNT], wire_end, span, count;
static uint8_t *dest, reply[FRAME_CAP];
static size_t reply_size;
static uint32_t ms;
static const uint8_t led_on[] = {1,6,0,0,0,1,0x48,0x0a};
static const uint8_t led_off[] = {1,6,0,0,0,0,0x89,0xca};
void EXTI15_10_IRQHandler(void);
void EXTI1_IRQHandler(void);
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *, uint16_t);
void HAL_UART_ErrorCallback(UART_HandleTypeDef *);

uint32_t HAL_GetTick(void) { return ms; }
void HAL_GPIO_WritePin(GpioRegs *p, unsigned pin, unsigned value)
{
    if (value) p->IDR |= pin;
    else p->IDR &= ~pin;
}
int HAL_UARTEx_ReceiveToIdle_DMA(UART_HandleTypeDef *u, uint8_t *ptr, uint16_t n)
{
    (void)u;
    assert(dest == NULL && n != 0);
    dest = ptr; span = n; count = 0;
    return HAL_OK;
}
int HAL_UART_AbortReceive(UART_HandleTypeDef *u)
{
    (void)u; dest = NULL; return HAL_OK;
}
int HAL_UART_Transmit_IT(UART_HandleTypeDef *u, uint8_t *ptr, uint16_t n)
{
    assert(u == &huart1 && n <= FRAME_CAP);
    memcpy(reply, ptr, n); reply_size = n;
    return HAL_OK;
}

static void rx_event(void)
{
    uint16_t n = count;
    dest = NULL; /* normal-mode HAL releases DMA before invoking user code */
    HAL_UARTEx_RxEventCallback(&huart1, n);
}

static void burst(const uint8_t *bytes, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        TIM2->CNT = (uint16_t)(TIM2->CNT + RTU_CHAR_US);
        assert(dest && count < span);
        dest[count++] = bytes[i];
        if (count == span) rx_event(); /* transfer complete, even without IDLE */
    }
    wire_end = (uint16_t)TIM2->CNT;
    TIM2->CNT = (uint16_t)(wire_end + RTU_CHAR_US);
    node_uart_idle_irq();
    if (count) rx_event();
    EXTI->PR = 0; /* model F1 write-one-to-clear */
}

static void resumed(unsigned gap)
{
    TIM2->CNT = (uint16_t)(wire_end + gap);
    if (EXTI->IMR & EXTI_IMR_MR10) {
        EXTI->PR = EXTI_PR_PR10;
        EXTI15_10_IRQHandler();
        EXTI->PR = 0;
    }
}

static void silence(void)
{
    assert(TIM2->DIER & TIM_DIER_CC1IE);
    TIM2->CNT = TIM2->CCR1;
    EXTI->PR = 0;
    transport_gap_timeout_irq();
}

static void poll(void)
{
    reply_size = 0;
    transport_poll(regs);
}

static void check_on(void)
{
    poll();
    assert(reply_size == 8 && memcmp(reply, led_on, 8) == 0);
    assert(regs[REG_LED] == 1 && (pc.IDR & LED_Pin) == 0);
}

static void uart_case(const char *name)
{
    transport_init();
    silence();
    if (strcmp(name, "ownership") == 0) {
        burst(led_on, 8); silence();
        burst(led_off, 8); silence();
        check_on(); /* queued data survived the next frame */
        burst(led_off, 8); silence(); poll();
        assert(reply_size == 8 && !memcmp(reply, led_off, 8) && (pc.IDR & LED_Pin));
    } else if (strcmp(name, "gap") == 0) {
        burst(led_on, 3); resumed(700); burst(led_on + 3, 5);
        poll(); assert(reply_size == 0); /* IDLE alone cannot commit a write */
        silence(); check_on();
        burst(led_off, 4); resumed(1250); burst(led_off + 4, 4); silence(); poll();
        assert(reply_size == 0 && regs[REG_LED] == 1);
        burst(led_off, 8); resumed(2100); poll(); /* start edge can also close */
        assert(reply_size == 8 && !memcmp(reply, led_off, 8));
    } else if (strcmp(name, "overflow") == 0) {
        uint8_t bytes[65] = {1, 0x41};
        uint16_t crc = modbus_crc(bytes, 62);
        bytes[62] = (uint8_t)crc; bytes[63] = (uint8_t)(crc >> 8);
        burst(bytes, 64); silence(); poll();
        assert(reply_size == 5 && reply[1] == 0xc1);
        burst(bytes, 65); silence(); poll(); assert(reply_size == 0);
        burst(led_on, 8); silence(); check_on();
    } else if (strcmp(name, "uart-error") == 0) {
        burst(led_on, 3); HAL_UART_ErrorCallback(&huart1); poll();
        silence(); burst(led_on, 8); silence(); check_on();
    } else if (strcmp(name, "wrap") == 0) {
        TIM2->CNT = 63000;
        burst(led_on, 4); resumed(790); burst(led_on + 4, 4); silence(); check_on();
        assert(rtu_gap(65500, (uint16_t)(65500 + 859)) == GAP_CONTINUE);
        assert(rtu_gap(65500, (uint16_t)(65500 + 860)) == GAP_INVALID);
        assert(rtu_gap(65500, (uint16_t)(65500 + 2006)) == GAP_NEW_FRAME);
    } else { abort(); }
}

static void start_dht(void)
{
    ms += 2000;
    dht11_poll(ms, regs);
    assert((pa.IDR & DHT_Pin) == 0);
    ms += 20;
    dht11_poll(ms, regs);
    assert((pa.IDR & DHT_Pin) != 0 && (TIM2->DIER & TIM_DIER_CC2IE));
}

static void edge(unsigned delta, unsigned high)
{
    TIM2->CNT = (uint16_t)(TIM2->CNT + delta);
    HAL_GPIO_WritePin(&pa, DHT_Pin, high);
    EXTI->PR = EXTI_PR_PR1;
    EXTI1_IRQHandler();
    EXTI->PR = 0;
}

static void send_dht(const uint8_t bytes[5])
{
    edge(4, 1); /* the host releases its open-drain output */
    edge(24, 0); edge(80, 1); edge(80, 0);
    for (int i = 0; i < 40; ++i) {
        edge(50, 1);
        edge((bytes[i / 8] & (0x80u >> (i % 8))) ? 70 : 27, 0);
    }
}

static void dht_case(const char *name)
{
    const uint8_t good[] = {52,3,25,1,81}, bad[] = {99,0,40,0,10};
    TIM2->CNT = 65400;
    dht11_init();
    start_dht();
    if (!strcmp(name, "dht-timeout")) {
        TIM2->CNT = TIM2->CCR2;
        dht11_timeout_irq();
        assert(dht11_poll(ms, regs) == ENV_MISSING);
        assert(!(EXTI->IMR & EXTI_IMR_MR1));
        start_dht(); send_dht(good);
        assert(dht11_poll(ms, regs) == ENV_OK);
    } else {
        send_dht(good);
        assert(dht11_poll(ms, regs) == ENV_OK);
        assert(regs[REG_TEMP] == 25 && regs[REG_RH] == 52);
        start_dht();
        if (!strcmp(name, "dht-checksum")) {
            send_dht(bad);
        } else if (!strcmp(name, "dht-pulse")) {
            edge(28, 0); edge(80, 1); edge(80, 0); edge(50, 1); edge(48, 0);
        } else { abort(); }
        assert(dht11_poll(ms, regs) == ENV_STALE);
        assert(regs[REG_TEMP] == 25 && regs[REG_RH] == 52);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strncmp(argv[1], "dht-", 4)) dht_case(argv[1]);
    else uart_case(argv[1]);
    return 0;
}
