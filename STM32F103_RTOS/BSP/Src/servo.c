#include "servo.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_tim.h"

void Servo_Init(void) {
    GPIO_InitTypeDef GPIO_InitStructure;
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef TIM_OCInitStructure;
    /* 1. Bat clock cho GPIOB, AFIO (APB2) va TIM3 (APB1) */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);
    /* 2. Cau hinh PB1 (TIM3_CH4) o che do Alternate Function Push-Pull, 50MHz */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStructure);
    /* 3. Cau hinh Time Base cho TIM3: 72MHz / 72 = 1MHz (1us/tick), ARR = 20000 -> 20ms (50Hz) */
    TIM_TimeBaseStructure.TIM_Prescaler = 72U - 1U;
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
    TIM_TimeBaseStructure.TIM_Period = 20000U - 1U;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;
    TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);
    /* 4. Cau hinh Kenh 4 (CH4) o che do PWM Mode 1 */
    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_Pulse = 500U; /* Mac dinh 0 do = 500us */
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;
    TIM_OC4Init(TIM3, &TIM_OCInitStructure);
    TIM_OC4PreloadConfig(TIM3, TIM_OCPreload_Enable);
    TIM_ARRPreloadConfig(TIM3, ENABLE);
    /* 5. Bat bo dem TIM3 */
    TIM_Cmd(TIM3, ENABLE);
}

void Servo_Write(uint8_t angle) {
    uint32_t pulse_us;
    if (angle > 180U) {
        angle = 180U;
    }
    /* 0 do = 500us, 180 do = 2500us */
    pulse_us = 500U + (((uint32_t)angle * 2000U) / 180U);
    TIM_SetCompare4(TIM3, (uint16_t)pulse_us);
}
