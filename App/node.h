#ifndef SENSOR_NODE_H
#define SENSOR_NODE_H
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern I2C_HandleTypeDef hi2c1;
extern TIM_HandleTypeDef htim2;
extern UART_HandleTypeDef huart1;

/* DHT and UART interrupts share TIM2->DIER and EXTI->IMR. Preserve a
 * preempting handler's other enable bits during a read-modify-write. */
static inline void irq_bits_enable(volatile uint32_t *reg, uint32_t bits)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    *reg |= bits;
    __set_PRIMASK(mask);
}

static inline void irq_bits_disable(volatile uint32_t *reg, uint32_t bits)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    *reg &= ~bits;
    __set_PRIMASK(mask);
}

void node_init(void);
void node_poll(void);
void node_uart_idle_irq(void);
#endif
