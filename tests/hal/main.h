/* Host fixture models register reads, DMA ownership, and callback delivery.
 * Interrupt latency, pin levels and baud accuracy still need a physical board. */
#ifndef BENCH_HAL_H
#define BENCH_HAL_H
#include <stdint.h>
typedef struct { int unused; } ADC_HandleTypeDef;
typedef struct { int unused; } I2C_HandleTypeDef;
typedef struct { int unused; } TIM_HandleTypeDef;
typedef struct { int gState; void *hdmarx; } UART_HandleTypeDef;
typedef struct { uint32_t IMR, PR, FTSR, RTSR; } ExtiRegs;
typedef struct { uint32_t SR, DIER, CNT, CCR1, CCR2; } TimerRegs;
typedef struct { uint32_t EXTICR[4]; } AfioRegs;
typedef struct { uint32_t IDR; } GpioRegs;
extern ExtiRegs *EXTI;
extern TimerRegs *TIM2;
extern AfioRegs *AFIO;
extern GpioRegs *DHT_GPIO_Port, *LED_GPIO_Port;
#define DHT_Pin 2u
#define LED_Pin (1u << 13)
enum { EXTI_IMR_MR10=1u<<10, EXTI_PR_PR10=1u<<10, EXTI_FTSR_TR10=1u<<10,
       EXTI_RTSR_TR10=1u<<10, EXTI_IMR_MR1=2, EXTI_PR_PR1=2,
       EXTI_FTSR_TR1=2, EXTI_RTSR_TR1=2, AFIO_EXTICR3_EXTI10=0xf00,
       AFIO_EXTICR1_EXTI1=0xf0, TIM_DIER_CC1IE=2, TIM_DIER_CC2IE=4,
       TIM_IT_CC1=2, TIM_IT_CC2=4, EXTI15_10_IRQn=40, EXTI1_IRQn=7,
       GPIO_PIN_RESET=0, GPIO_PIN_SET=1, HAL_OK=0, HAL_BUSY=1,
       HAL_UART_STATE_READY=0, __NVIC_PRIO_BITS=4 };
#define __HAL_TIM_CLEAR_IT(h,b) (TIM2->SR &= ~(uint32_t)(b))
#define __HAL_UART_GET_FLAG(h,b) (1)
#define __HAL_UART_GET_IT_SOURCE(h,b) (1)
#define __HAL_DMA_DISABLE_IT(h,b) ((void)0)
#define __HAL_UART_CLEAR_OREFLAG(h) ((void)0)
#define __get_BASEPRI() 0u
#define __get_PRIMASK() 0u
#define __set_BASEPRI_MAX(x) ((void)(x))
#define __set_BASEPRI(x) ((void)(x))
#define __set_PRIMASK(x) ((void)(x))
#define __disable_irq() ((void)0)
#define __DMB() ((void)0)
#define __DSB() ((void)0)
#define HAL_NVIC_SetPriority(a,b,c) ((void)0)
#define HAL_NVIC_EnableIRQ(a) ((void)0)
uint32_t HAL_GetTick(void);
void HAL_GPIO_WritePin(GpioRegs *port, unsigned pin, unsigned value);
int HAL_UARTEx_ReceiveToIdle_DMA(UART_HandleTypeDef *, uint8_t *, uint16_t);
int HAL_UART_AbortReceive(UART_HandleTypeDef *);
int HAL_UART_Transmit_IT(UART_HandleTypeDef *, uint8_t *, uint16_t);
extern unsigned int bench_i2c_busy;
#define __HAL_I2C_GET_FLAG(h,b) (bench_i2c_busy)
int HAL_I2C_DeInit(I2C_HandleTypeDef *);
int HAL_I2C_Init(I2C_HandleTypeDef *);
int HAL_I2C_Master_Transmit_IT(I2C_HandleTypeDef *, uint16_t, uint8_t *, uint16_t);
#endif
