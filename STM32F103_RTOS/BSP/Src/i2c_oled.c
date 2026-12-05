#include "i2c_oled.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_i2c.h"

/* Font ASCII 5x7 co ban (32..126) */
static const uint8_t FONT5X7[][5] = {
    [' ' - 32] = {0x00, 0x00, 0x00, 0x00, 0x00},
    ['!' - 32] = {0x00, 0x00, 0x5F, 0x00, 0x00},
    ['#' - 32] = {0x14, 0x7F, 0x14, 0x7F, 0x14},
    ['*' - 32] = {0x24, 0x18, 0x7E, 0x18, 0x24},
    ['.' - 32] = {0x00, 0x60, 0x60, 0x00, 0x00},
    [':' - 32] = {0x00, 0x36, 0x36, 0x00, 0x00},
    ['0' - 32] = {0x3E, 0x51, 0x49, 0x45, 0x3E},
    ['1' - 32] = {0x00, 0x42, 0x7F, 0x40, 0x00},
    ['2' - 32] = {0x42, 0x61, 0x51, 0x49, 0x46},
    ['3' - 32] = {0x21, 0x41, 0x45, 0x4B, 0x31},
    ['4' - 32] = {0x18, 0x14, 0x12, 0x7F, 0x10},
    ['5' - 32] = {0x27, 0x45, 0x45, 0x45, 0x39},
    ['6' - 32] = {0x3C, 0x4A, 0x49, 0x49, 0x30},
    ['7' - 32] = {0x01, 0x71, 0x09, 0x05, 0x03},
    ['8' - 32] = {0x36, 0x49, 0x49, 0x49, 0x36},
    ['9' - 32] = {0x06, 0x49, 0x49, 0x29, 0x1E},
    ['A' - 32] = {0x7E, 0x11, 0x11, 0x11, 0x7E},
    ['B' - 32] = {0x7F, 0x49, 0x49, 0x49, 0x36},
    ['C' - 32] = {0x3E, 0x41, 0x41, 0x41, 0x22},
    ['D' - 32] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
    ['E' - 32] = {0x7F, 0x49, 0x49, 0x49, 0x41},
    ['F' - 32] = {0x7F, 0x09, 0x09, 0x09, 0x01},
    ['G' - 32] = {0x3E, 0x41, 0x49, 0x49, 0x7A},
    ['H' - 32] = {0x7F, 0x08, 0x08, 0x08, 0x7F},
    ['I' - 32] = {0x00, 0x41, 0x7F, 0x41, 0x00},
    ['J' - 32] = {0x20, 0x40, 0x41, 0x3F, 0x01},
    ['K' - 32] = {0x7F, 0x08, 0x14, 0x22, 0x41},
    ['L' - 32] = {0x7F, 0x40, 0x40, 0x40, 0x40},
    ['M' - 32] = {0x7F, 0x02, 0x0C, 0x02, 0x7F},
    ['N' - 32] = {0x7F, 0x04, 0x08, 0x10, 0x7F},
    ['O' - 32] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['P' - 32] = {0x7F, 0x09, 0x09, 0x09, 0x06},
    ['Q' - 32] = {0x3E, 0x41, 0x51, 0x21, 0x5E},
    ['R' - 32] = {0x7F, 0x09, 0x19, 0x29, 0x46},
    ['S' - 32] = {0x46, 0x49, 0x49, 0x49, 0x31},
    ['T' - 32] = {0x01, 0x01, 0x7F, 0x01, 0x01},
    ['U' - 32] = {0x3F, 0x40, 0x40, 0x40, 0x3F},
    ['V' - 32] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
    ['W' - 32] = {0x3F, 0x40, 0x38, 0x40, 0x3F},
    ['X' - 32] = {0x63, 0x14, 0x08, 0x14, 0x63},
    ['Y' - 32] = {0x07, 0x08, 0x70, 0x08, 0x07},
    ['Z' - 32] = {0x61, 0x51, 0x49, 0x45, 0x43},
    ['a' - 32] = {0x20, 0x54, 0x54, 0x54, 0x78},
    ['b' - 32] = {0x7F, 0x48, 0x44, 0x44, 0x38},
    ['c' - 32] = {0x38, 0x44, 0x44, 0x44, 0x20},
    ['d' - 32] = {0x38, 0x44, 0x44, 0x48, 0x7F},
    ['e' - 32] = {0x38, 0x54, 0x54, 0x54, 0x18},
    ['f' - 32] = {0x08, 0x7E, 0x09, 0x01, 0x02},
    ['g' - 32] = {0x0C, 0x52, 0x52, 0x52, 0x3E},
    ['h' - 32] = {0x7F, 0x08, 0x04, 0x04, 0x78},
    ['i' - 32] = {0x00, 0x44, 0x7D, 0x40, 0x00},
    ['j' - 32] = {0x20, 0x40, 0x44, 0x3D, 0x00},
    ['k' - 32] = {0x7F, 0x10, 0x28, 0x44, 0x00},
    ['l' - 32] = {0x00, 0x41, 0x7F, 0x40, 0x00},
    ['m' - 32] = {0x7C, 0x04, 0x18, 0x04, 0x78},
    ['n' - 32] = {0x7C, 0x08, 0x04, 0x04, 0x78},
    ['o' - 32] = {0x38, 0x44, 0x44, 0x44, 0x38},
    ['p' - 32] = {0x7C, 0x14, 0x14, 0x14, 0x08},
    ['q' - 32] = {0x08, 0x14, 0x14, 0x18, 0x7C},
    ['r' - 32] = {0x7C, 0x08, 0x04, 0x04, 0x08},
    ['s' - 32] = {0x48, 0x54, 0x54, 0x54, 0x20},
    ['t' - 32] = {0x04, 0x3F, 0x44, 0x40, 0x20},
    ['u' - 32] = {0x3C, 0x40, 0x40, 0x20, 0x7C},
    ['v' - 32] = {0x1C, 0x20, 0x40, 0x20, 0x1C},
    ['w' - 32] = {0x3C, 0x40, 0x30, 0x40, 0x3C},
    ['x' - 32] = {0x44, 0x28, 0x10, 0x28, 0x44},
    ['y' - 32] = {0x0C, 0x50, 0x50, 0x50, 0x3C},
    ['z' - 32] = {0x44, 0x64, 0x54, 0x4C, 0x44},
    ['+' - 32] = {0x08, 0x08, 0x3E, 0x08, 0x08},
    ['-' - 32] = {0x08, 0x08, 0x08, 0x08, 0x08},
    ['=' - 32] = {0x14, 0x14, 0x14, 0x14, 0x14},
    ['>' - 32] = {0x41, 0x22, 0x14, 0x08, 0x00},
    ['<' - 32] = {0x00, 0x08, 0x14, 0x22, 0x41},
    ['_' - 32] = {0x40, 0x40, 0x40, 0x40, 0x40},
    ['/' - 32] = {0x20, 0x10, 0x08, 0x04, 0x02},
    [',' - 32] = {0x00, 0x80, 0x60, 0x00, 0x00},
    ['?' - 32] = {0x02, 0x01, 0x51, 0x09, 0x06},
    /* Icon tu tao (dung cac ky tu ASCII it dung) */
    ['{' - 32] = {0xF8, 0xFF, 0xD9, 0xFF, 0xF8},   /* khoa dong */
    ['}' - 32] = {0xF8, 0xF8, 0xD9, 0xFF, 0xF8},   /* khoa mo   */
    ['|' - 32] = {0x10, 0x20, 0x40, 0x30, 0x0C},   /* dau tich  */
    ['~' - 32] = {0x22, 0x14, 0x08, 0x14, 0x22},   /* dau X     */
};

static void OLED_I2C_Config(void) {
    GPIO_InitTypeDef GPIO_InitStruct;
    I2C_InitTypeDef  I2C_InitStruct;
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1, ENABLE);
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF_OD;
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStruct);
    I2C_DeInit(I2C1);
    I2C_InitStruct.I2C_Mode = I2C_Mode_I2C;
    I2C_InitStruct.I2C_DutyCycle = I2C_DutyCycle_2;
    I2C_InitStruct.I2C_OwnAddress1 = 0x00;
    I2C_InitStruct.I2C_Ack = I2C_Ack_Enable;
    I2C_InitStruct.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
    I2C_InitStruct.I2C_ClockSpeed = 400000;
    I2C_Init(I2C1, &I2C_InitStruct);
    I2C_Cmd(I2C1, ENABLE);
}

static void OLED_SendByte(uint8_t control, uint8_t value) {
    uint32_t timeout = OLED_TIMEOUT;
    while (I2C_GetFlagStatus(I2C1, I2C_FLAG_BUSY) && timeout--);
    I2C_GenerateSTART(I2C1, ENABLE);
    timeout = OLED_TIMEOUT;
    while (!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_MODE_SELECT) && timeout--);
    I2C_Send7bitAddress(I2C1, OLED_I2C_ADDR, I2C_Direction_Transmitter);
    timeout = OLED_TIMEOUT;
    while (!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED) && timeout--);
    I2C_SendData(I2C1, control);
    timeout = OLED_TIMEOUT;
    while (!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_BYTE_TRANSMITTED) && timeout--);
    I2C_SendData(I2C1, value);
    timeout = OLED_TIMEOUT;
    while (!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_BYTE_TRANSMITTED) && timeout--);
    I2C_GenerateSTOP(I2C1, ENABLE);
}

void OLED_WriteCmd(uint8_t cmd) {
    OLED_SendByte(0x00, cmd);
}

void OLED_WriteData(uint8_t data) {
    OLED_SendByte(0x40, data);
}

void OLED_Init(void) {
    OLED_I2C_Config();
    for (volatile int i = 0; i < 50000; i++);
    OLED_WriteCmd(0xAE);
    OLED_WriteCmd(0x02);
    OLED_WriteCmd(0x10);
    OLED_WriteCmd(0x40);
    OLED_WriteCmd(0xB0);
    OLED_WriteCmd(0x81);
    OLED_WriteCmd(0xCF);
    OLED_WriteCmd(0xA1);
    OLED_WriteCmd(0xA6);
    OLED_WriteCmd(0xA8);
    OLED_WriteCmd(0x3F);
    OLED_WriteCmd(0xAD);
    OLED_WriteCmd(0x8B);
    OLED_WriteCmd(0x33);
    OLED_WriteCmd(0xC8);
    OLED_WriteCmd(0xD3);
    OLED_WriteCmd(0x00);
    OLED_WriteCmd(0xD5);
    OLED_WriteCmd(0x80);
    OLED_WriteCmd(0xD9);
    OLED_WriteCmd(0x1F);
    OLED_WriteCmd(0xDA);
    OLED_WriteCmd(0x12);
    OLED_WriteCmd(0xDB);
    OLED_WriteCmd(0x40);
    OLED_WriteCmd(0xAF);
    OLED_Fill(0x00);
}

void OLED_SetCursor(uint8_t page, uint8_t col) {
    col += 2;
    OLED_WriteCmd(0xB0 + page);
    OLED_WriteCmd(0x00 + (col & 0x0F));
    OLED_WriteCmd(0x10 + ((col >> 4) & 0x0F));
}

void OLED_Fill(uint8_t pattern) {
    for (uint8_t page = 0; page < 8; page++) {
        OLED_SetCursor(page, 0);
        for (uint8_t col = 0; col < 128; col++) {
            OLED_WriteData(pattern);
        }
    }
}

void OLED_PrintStr(uint8_t page, uint8_t col, const char *str) {
    uint8_t x = col;
    OLED_SetCursor(page, x);
    while (*str && (x + 6) <= 128) {
        char ch = *str++;
        const uint8_t *glyph;
        if (ch < 32 || ch > 126) ch = ' ';
        glyph = FONT5X7[ch - 32];
        for (uint8_t i = 0; i < 5; i++) {
            OLED_WriteData(glyph[i]);
        }
        OLED_WriteData(0x00);
        x += 6;
    }
}

/* Xoa ca 1 page */
void OLED_ClearPage(uint8_t page) {
    OLED_SetCursor(page, 0);
    for (uint8_t c = 0; c < 128; c++) OLED_WriteData(0x00);
}

/* Tieu de dao mau, canh giua, phu kin 128 cot */
void OLED_PrintTitle(uint8_t page, const char *str) {
    uint8_t n = 0, k, i;
    uint8_t start;
    uint16_t c;
    while (str[n] != '\0' && n < 21) n++;
    start = (uint8_t)((128 - n * 6) / 2);
    OLED_SetCursor(page, 0);
    for (c = 0; c < start; c++) OLED_WriteData(0xFF);
    for (k = 0; k < n; k++) {
        char ch = str[k];
        const uint8_t *glyph;
        if (ch < 32 || ch > 126) ch = ' ';
        glyph = FONT5X7[ch - 32];
        for (i = 0; i < 5; i++) OLED_WriteData((uint8_t)~glyph[i]);
        OLED_WriteData(0xFF);
    }
    for (c = start + n * 6; c < 128; c++) OLED_WriteData(0xFF);
}

/* Thanh tien trinh rong 120 cot (tu cot 4 den 123), percent 0..100 */
void OLED_DrawBar(uint8_t page, uint8_t percent) {
    uint8_t filled, i;
    if (percent > 100) percent = 100;
    filled = (uint8_t)((118 * percent) / 100);
    OLED_SetCursor(page, 4);
    OLED_WriteData(0x7E);
    for (i = 0; i < 118; i++) {
        OLED_WriteData(i < filled ? 0x7E : 0x42);
    }
    OLED_WriteData(0x7E);
}

/* In 1 dong canh giua man hinh, xoa phan thua cua dong (str rong = xoa dong) */
void OLED_PrintCenter(uint8_t page, const char *str) {
    uint8_t n = 0, left, i, k;
    while (str[n] != '\0' && n < 21) n++;
    left = (uint8_t)((128 - n * 6) / 2);
    OLED_SetCursor(page, 0);
    for (i = 0; i < left; i++) OLED_WriteData(0x00);
    for (k = 0; k < n; k++) {
        char ch = str[k];
        const uint8_t *glyph;
        if (ch < 32 || ch > 122) ch = ' ';
        glyph = FONT5X7[ch - 32];
        for (i = 0; i < 5; i++) OLED_WriteData(glyph[i]);
        OLED_WriteData(0x00);
    }
    for (i = (uint8_t)(left + n * 6); i < 128; i++) OLED_WriteData(0x00);
}
