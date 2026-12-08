#include "dht11.h"
#include "dht_decode.h"
#include "node.h"

/* Foreground owns scheduling and register publication. EXTI1 owns the bit
 * decoder while armed. A timer-compare watchdog also covers a missing edge. */
typedef enum { DHT_SLEEP, DHT_START_LOW, DHT_CAPTURE, DHT_DONE, DHT_FAIL } BusState;
static volatile BusState state;
static DhtDecoder decoder;
static uint32_t last_start;
static EnvStatus status = ENV_WAIT;
static bool have_sample;
volatile uint32_t dht_failed_samples;

void dht11_init(void)
{
    AFIO->EXTICR[0] &= ~AFIO_EXTICR1_EXTI1;
    irq_bits_disable(&EXTI->IMR, EXTI_IMR_MR1);
    EXTI->FTSR |= EXTI_FTSR_TR1;
    EXTI->RTSR |= EXTI_RTSR_TR1;
    EXTI->PR = EXTI_PR_PR1;
    HAL_NVIC_SetPriority(EXTI1_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(EXTI1_IRQn);
    last_start = HAL_GetTick();
}

static void stop_capture(BusState result)
{
    irq_bits_disable(&EXTI->IMR, EXTI_IMR_MR1);
    irq_bits_disable(&TIM2->DIER, TIM_DIER_CC2IE);
    __DMB();
    state = result;
}

static void arm_watchdog(void)
{
    TIM2->CCR2 = (uint16_t)(decoder.since + DHT_EDGE_TIMEOUT_US);
    __HAL_TIM_CLEAR_IT(&htim2, TIM_IT_CC2);
    irq_bits_enable(&TIM2->DIER, TIM_DIER_CC2IE);
}

void EXTI1_IRQHandler(void)
{
    if (!(EXTI->PR & EXTI_PR_PR1)) return;
    EXTI->PR = EXTI_PR_PR1;
    if (state != DHT_CAPTURE) return;
    uint16_t now = (uint16_t)TIM2->CNT;
    dht_edge(&decoder, now, (DHT_GPIO_Port->IDR & DHT_Pin) != 0);
    if (decoder.phase == DHT_VALID)
        stop_capture(DHT_DONE);
    else if (decoder.phase == DHT_INVALID)
        stop_capture(DHT_FAIL);
    else
        arm_watchdog();
}

void dht11_timeout_irq(void)
{
    /* Edge IRQ has higher priority. Serialize the final expiration decision. */
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    __HAL_TIM_CLEAR_IT(&htim2, TIM_IT_CC2);
    if (state == DHT_CAPTURE && (uint16_t)(TIM2->CNT - decoder.since) >= DHT_EDGE_TIMEOUT_US)
        stop_capture(DHT_FAIL);
    __set_PRIMASK(mask);
}

EnvStatus dht11_poll(uint32_t now, uint16_t regs[REG_COUNT])
{
    switch (state) {
    case DHT_SLEEP:
        if (now - last_start >= 2000u) {
            last_start = now;
            HAL_GPIO_WritePin(DHT_GPIO_Port, DHT_Pin, GPIO_PIN_RESET);
            state = DHT_START_LOW;
        }
        break;
    case DHT_START_LOW:
        if (now - last_start >= 20u) {
            /* The line is still driven low until the decoder is ready. */
            dht_begin(&decoder, (uint16_t)TIM2->CNT);
            state = DHT_CAPTURE;
            EXTI->PR = EXTI_PR_PR1;
            arm_watchdog();
            irq_bits_enable(&EXTI->IMR, EXTI_IMR_MR1);
            HAL_GPIO_WritePin(DHT_GPIO_Port, DHT_Pin, GPIO_PIN_SET);
        }
        break;
    case DHT_DONE:
        __DMB();
        regs[REG_TEMP] = decoder.bytes[2];
        regs[REG_RH] = decoder.bytes[0];
        have_sample = true;
        status = ENV_OK;
        state = DHT_SLEEP;
        break;
    case DHT_FAIL:
        ++dht_failed_samples;
        status = have_sample ? ENV_STALE : ENV_MISSING;
        state = DHT_SLEEP;
        break;
    default:
        break;
    }
    return status;
}
