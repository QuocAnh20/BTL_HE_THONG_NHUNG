#ifndef __RC522_H
#define __RC522_H

#include "stm32f10x.h"

/* Định nghĩa chân điều khiển CS (PA4) và RST (PB0) */
#define RC522_CS_LOW()      GPIO_ResetBits(GPIOA, GPIO_Pin_4)
#define RC522_CS_HIGH()     GPIO_SetBits(GPIOA, GPIO_Pin_4)

#define RC522_RST_LOW()     GPIO_ResetBits(GPIOB, GPIO_Pin_0)
#define RC522_RST_HIGH()    GPIO_SetBits(GPIOB, GPIO_Pin_0)

/* Một số thanh ghi cấu hình chính của MFRC522 */
#define MFRC522_REG_COMMAND         0x01
#define MFRC522_REG_MODE            0x11
#define MFRC522_REG_TX_CONTROL      0x14
#define MFRC522_REG_TX_ASK          0x15
#define MFRC522_REG_T_MODE          0x2A
#define MFRC522_REG_T_PRESCALER     0x2B
#define MFRC522_REG_T_RELOAD_H      0x2C
#define MFRC522_REG_T_RELOAD_L      0x2D
#define MFRC522_REG_VERSION         0x37

#define PCD_RESETPHASE              0x0F

typedef enum {
    RC522_OK = 0,
    RC522_ERROR
} RC522_Status_t;

void RC522_SPI_Config(void);
void RC522_WriteReg(uint8_t addr, uint8_t val);
uint8_t RC522_ReadReg(uint8_t addr);
void RC522_Init(void);
RC522_Status_t RC522_Request(void);
RC522_Status_t RC522_Anticoll(uint8_t uid[4]);
void RC522_Halt(void);

#endif