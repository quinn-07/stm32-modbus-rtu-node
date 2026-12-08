#include "transport.h"
#include "node.h"
#include "rtu_timing.h"
#include <stdbool.h>

/* Only the DMA-owned bank may be rearmed. rx_flag pins the other bank until
 * foreground parsing is finished. Modbus masters normally have one outstanding
 * transaction. Overload drops the new frame, never the one being processed. */
static uint8_t rx_buf[2][FRAME_CAP], tx_buf[FRAME_CAP], drain[FRAME_CAP];
static volatile uint8_t write_bank, rx_len, rx_flag;
static uint16_t used, last_end;
static bool bad, gap_armed;
static volatile bool restart_needed;
static size_t pending_tx;
volatile uint32_t rtu_overruns, rtu_bad_gaps, rtu_uart_errors;

static void stop_gap(void)
{
    irq_bits_disable(&EXTI->IMR, EXTI_IMR_MR10);
    irq_bits_disable(&TIM2->DIER, TIM_DIER_CC1IE);
    gap_armed = false;
}

static void arm_gap(uint16_t now, uint16_t delay)
{
    last_end = (uint16_t)(now + delay - RTU_T35_US);
    EXTI->PR = EXTI_PR_PR10;
    irq_bits_enable(&EXTI->IMR, EXTI_IMR_MR10);
    TIM2->CCR1 = (uint16_t)(now + delay);
    __HAL_TIM_CLEAR_IT(&htim2, TIM_IT_CC1);
    gap_armed = true;
    irq_bits_enable(&TIM2->DIER, TIM_DIER_CC1IE);
}

static void arm_dma(void)
{
    uint8_t *dst = drain;
    uint16_t count = sizeof drain;
    if (used < FRAME_CAP) {
        dst = rx_buf[write_bank] + used;
        count = FRAME_CAP - used;
    }
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, dst, count) == HAL_OK)
        __HAL_DMA_DISABLE_IT(huart1.hdmarx, DMA_IT_HT);
    else
        restart_needed = true;
}

static void close_frame(void)
{
    stop_gap();
    /* At a confirmed gap DMA is armed for a continuation but contains no new
     * byte. Even when called on a start edge we have an entire UART character
     * before the first new byte reaches DR. The TX direction stays independent. */
    if (HAL_UART_AbortReceive(&huart1) != HAL_OK) {
        restart_needed = true;
        return;
    }
    if (!bad && used >= 4) {
        if (rx_flag) {
            ++rtu_overruns;
        } else {
            rx_len = (uint8_t)used;
            write_bank ^= 1u;
            __DMB();
            rx_flag = 1;
        }
    }
    used = 0;
    bad = false;
    arm_dma();
}

void transport_init(void)
{
    /* Observe a new start bit after IDLE on the same PA10 used by USART1.
     * EXTI observes the input without changing the USART pin mode. */
    AFIO->EXTICR[2] &= ~AFIO_EXTICR3_EXTI10;
    EXTI->FTSR |= EXTI_FTSR_TR10;
    EXTI->RTSR &= ~EXTI_RTSR_TR10;
    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
    bad = true;                 /* synchronise to bus silence at power up */
    arm_dma();
    arm_gap((uint16_t)TIM2->CNT, RTU_T35_US);
}

/* Called before HAL consumes the IDLE flag, including IDLE following exactly
 * 64 bytes (where HAL may suppress its zero-length callback). */
void node_uart_idle_irq(void)
{
    if (__HAL_UART_GET_FLAG(&huart1, UART_FLAG_IDLE) &&
        __HAL_UART_GET_IT_SOURCE(&huart1, UART_IT_IDLE))
        arm_gap((uint16_t)TIM2->CNT, RTU_T35_US - RTU_CHAR_US);
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *uart, uint16_t size)
{
    if (uart != &huart1) return;
    if (used == FRAME_CAP)
        bad = true;             /* sink received at least one extra byte */
    else
        used += size;
    arm_dma();                  /* append in place until a real frame boundary */
}

void EXTI15_10_IRQHandler(void)
{
    if (!(EXTI->PR & EXTI_PR_PR10)) return;
    EXTI->PR = EXTI_PR_PR10;
    if (!gap_armed) return;

    RtuGap gap = rtu_gap(last_end, (uint16_t)TIM2->CNT);
    stop_gap();
    if (gap == GAP_NEW_FRAME)
        close_frame();
    else if (gap == GAP_INVALID) {
        bad = true;
        ++rtu_bad_gaps;
    }
}

void transport_gap_timeout_irq(void)
{
    __HAL_TIM_CLEAR_IT(&htim2, TIM_IT_CC1);
    /* TIM2 and RX start edge may be pending together near the boundary. */
    if (gap_armed && (EXTI->PR & EXTI_PR_PR10))
        EXTI15_10_IRQHandler();
    else if (gap_armed)
        close_frame();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart != &huart1) return;
    ++rtu_uart_errors;
    stop_gap();
    restart_needed = true;
}

static void recover_rx(void)
{
    /* Protect UART/DMA/gap state. Priority-zero DHT edges remain enabled. */
    uint32_t mask = __get_BASEPRI();
    __set_BASEPRI_MAX(1u << (8u - __NVIC_PRIO_BITS));
    __DSB();
    stop_gap();
    HAL_UART_AbortReceive(&huart1);
    __HAL_UART_CLEAR_OREFLAG(&huart1);
    used = 0;
    bad = true;
    restart_needed = false;
    arm_dma();
    arm_gap((uint16_t)TIM2->CNT, RTU_T35_US);
    __set_BASEPRI(mask);
}

void transport_poll(uint16_t regs[REG_COUNT])
{
    if (restart_needed)
        recover_rx();
    if (huart1.gState != HAL_UART_STATE_READY) return;
    if (rx_flag && pending_tx == 0) {
        __DMB();
        uint16_t previous = regs[REG_LED];
        pending_tx = modbus_process(regs, rx_buf[write_bank ^ 1u], rx_len, tx_buf);
        if (previous != regs[REG_LED])
            HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, regs[REG_LED] ? GPIO_PIN_RESET : GPIO_PIN_SET);
        __DMB();
        rx_flag = 0;
    }
    if (pending_tx && HAL_UART_Transmit_IT(&huart1, tx_buf, (uint16_t)pending_tx) == HAL_OK)
        pending_tx = 0;
}
