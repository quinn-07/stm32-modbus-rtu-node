#include "node.h"
#include "dht11.h"
#include "modbus.h"
#include "oled.h"
#include "transport.h"

/* Only foreground code writes the public register table. */
static uint16_t regs[REG_COUNT];
static volatile uint16_t adc_sample;
static volatile uint8_t adc_ready;
static uint32_t last_adc;

void node_init(void)
{
    if (HAL_TIM_Base_Start(&htim2) != HAL_OK ||
        HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK)
        Error_Handler();
    HAL_NVIC_SetPriority(TIM2_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(TIM2_IRQn);
    dht11_init();
    transport_init();
    oled_init(HAL_GetTick());
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *adc)
{
    if (adc != &hadc1) return;
    adc_sample = (uint16_t)HAL_ADC_GetValue(adc);
    adc_ready = 1;
}

void TIM2_IRQHandler(void)
{
    uint32_t pending = TIM2->SR & TIM2->DIER;
    if (pending & TIM_SR_CC2IF) dht11_timeout_irq();
    if (pending & TIM_SR_CC1IF) transport_gap_timeout_irq();
}

void node_poll(void)
{
    uint32_t now = HAL_GetTick();
    if (adc_ready) {
        adc_ready = 0;
        uint16_t raw = adc_sample;
        regs[REG_ADC] = raw;
        regs[REG_MV] = adc_millivolts(raw);
    }
    if (now - last_adc >= 20u && HAL_ADC_Start_IT(&hadc1) == HAL_OK)
        last_adc = now;
    EnvStatus env = dht11_poll(now, regs);
    transport_poll(regs);
    oled_poll(now, regs, env);
}
