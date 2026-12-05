#ifndef __I2C_OLED_H
#define __I2C_OLED_H

#include "stm32f10x.h"

#define OLED_I2C_ADDR   0x78U
#define OLED_TIMEOUT    10000U

void OLED_Init(void);
void OLED_WriteCmd(uint8_t cmd);
void OLED_WriteData(uint8_t data);
void OLED_SetCursor(uint8_t page, uint8_t col);
void OLED_Fill(uint8_t pattern);
void OLED_PrintStr(uint8_t page, uint8_t col, const char *str);
void OLED_ClearPage(uint8_t page);
void OLED_PrintTitle(uint8_t page, const char *str);
void OLED_DrawBar(uint8_t page, uint8_t percent);
void OLED_PrintCenter(uint8_t page, const char *str);

#endif
