#include <stdint.h>
#include "keypad.h"
#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"

#define ROW_PORT GPIOB
#define COL_PORT GPIOA
#define ROW_PINS (GPIO_Pin_15 | GPIO_Pin_14 | GPIO_Pin_13 | GPIO_Pin_12)
#define COL_PINS (GPIO_Pin_15 | GPIO_Pin_12 | GPIO_Pin_11 | GPIO_Pin_8)


static const uint16_t ROW_LIST[4] = { GPIO_Pin_15, GPIO_Pin_14, GPIO_Pin_13, GPIO_Pin_12 };
static const uint16_t COL_LIST[4] = { GPIO_Pin_8, GPIO_Pin_11, GPIO_Pin_12, GPIO_Pin_15 };

static const char KEY_MAP[4][4] = {
    { '1', '2', '3', 'A' },
    { '4', '5', '6', 'B' },
    { '7', '8', '9', 'C' },
    { '*', '0', '#', 'D' }
};

static void DelayMs(uint32_t ms) {
    volatile uint32_t i;
    while (ms--)
        for (i = 0; i < 7200U; i++) __NOP(); /* ~1ms @ 72MHz */
}

void Keypad_Init(void) {
    GPIO_InitTypeDef GPIO_InitStructure;
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);
    GPIO_InitStructure.GPIO_Pin = ROW_PINS;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(ROW_PORT, &GPIO_InitStructure);
    GPIO_SetBits(ROW_PORT, ROW_PINS);
    GPIO_InitStructure.GPIO_Pin = COL_PINS;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(COL_PORT, &GPIO_InitStructure);
}

char Keypad_ScanRaw(void) {
    uint8_t r, c;
    for (r = 0; r < 4; r++) {
        GPIO_SetBits(ROW_PORT, ROW_PINS);
        GPIO_ResetBits(ROW_PORT, ROW_LIST[r]);
        __NOP(); __NOP(); __NOP(); __NOP();
        for (c = 0; c < 4; c++) {
            if (GPIO_ReadInputDataBit(COL_PORT, COL_LIST[c]) == Bit_RESET) {
                GPIO_SetBits(ROW_PORT, ROW_PINS);
                return KEY_MAP[r][c];
            }
        }
    }
    GPIO_SetBits(ROW_PORT, ROW_PINS);
    return '\0';
}

char Keypad_GetKey(void) {
    static char prev = '\0';
    char k1 = Keypad_ScanRaw();
    if (k1 == '\0') {
        prev = '\0';
        return '\0';
    }
    DelayMs(20); /* Chống dội phím */
    if (Keypad_ScanRaw() == k1 && k1 != prev) {
        prev = k1;
        return k1;
    }
    return '\0';
}
