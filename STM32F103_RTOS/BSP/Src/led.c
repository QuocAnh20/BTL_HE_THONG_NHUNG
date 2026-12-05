#include "led.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_gpio.h"

void Led_Init(void) {
    GPIO_InitTypeDef GPIO_InitStructure;
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_14;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_2MHz;
    GPIO_Init(GPIOC, &GPIO_InitStructure);
    GPIO_SetBits(GPIOC, GPIO_Pin_14);
}

void Led_On(void) {
    GPIO_ResetBits(GPIOC, GPIO_Pin_14);
}

void Led_Off(void) {
    GPIO_SetBits(GPIOC, GPIO_Pin_14);
}

void Led_Toggle(void) {
    if (GPIO_ReadOutputDataBit(GPIOC, GPIO_Pin_14) != Bit_RESET) {
        GPIO_SetBits(GPIOC, GPIO_Pin_14);
    }
    else {
        GPIO_ResetBits(GPIOC, GPIO_Pin_14);
    }
}