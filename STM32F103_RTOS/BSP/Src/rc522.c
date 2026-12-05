#include "rc522.h"
#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_spi.h"

#define RC522_REG_COM_IEN       0x02
#define RC522_REG_COM_IRQ       0x04
#define RC522_REG_ERROR         0x06
#define RC522_REG_FIFO_DATA     0x09
#define RC522_REG_FIFO_LEVEL    0x0A
#define RC522_REG_CONTROL       0x0C
#define RC522_REG_BIT_FRAMING   0x0D
#define RC522_REG_DIV_IRQ       0x05
#define RC522_REG_CRC_RESULT_H  0x21
#define RC522_REG_CRC_RESULT_L  0x22

#define RC522_CMD_IDLE          0x00
#define RC522_CMD_CALC_CRC      0x03
#define RC522_CMD_TRANSCEIVE    0x0C

/* 1. Cấu hình GPIO và SPI1 (Mode 0, 4.5 MHz) */
void RC522_SPI_Config(void) {
    GPIO_InitTypeDef GPIO_InitStruct;
    SPI_InitTypeDef  SPI_InitStruct;
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_SPI1, ENABLE);
    /* PA5 (SCK), PA7 (MOSI): Alternate Function Push-Pull */
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_7;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStruct);
    /* PA6 (MISO): Input Floating */
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_6;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &GPIO_InitStruct);
    /* PA4 (CS): Output Push-Pull */
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_4;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStruct);
    /* PB0 (RST): Output Push-Pull */
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_0;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStruct);
    RC522_CS_HIGH();
    RC522_RST_HIGH();
    /* Cấu hình SPI1: Master, 8-bit, CPOL=0, CPHA=0, Prescaler=16 (72MHz/16 = 4.5MHz) */
    SPI_InitStruct.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStruct.SPI_Mode = SPI_Mode_Master;
    SPI_InitStruct.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStruct.SPI_CPOL = SPI_CPOL_Low;
    SPI_InitStruct.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStruct.SPI_NSS = SPI_NSS_Soft;
    SPI_InitStruct.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_16;
    SPI_InitStruct.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_InitStruct.SPI_CRCPolynomial = 7;
    SPI_Init(SPI1, &SPI_InitStruct);
    SPI_Cmd(SPI1, ENABLE);
}

/* 2. Hàm truyền/nhận 1 byte qua SPI1 */
static uint8_t SPI1_Transfer(uint8_t data) {
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET);
    SPI_I2S_SendData(SPI1, data);
    while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) == RESET);
    return (uint8_t)SPI_I2S_ReceiveData(SPI1);
}

/* 3. Ghi dữ liệu vào thanh ghi RC522 (Bit 7 = 0) */
void RC522_WriteReg(uint8_t addr, uint8_t val) {
    RC522_CS_LOW();
    SPI1_Transfer((addr << 1) & 0x7E);
    SPI1_Transfer(val);
    RC522_CS_HIGH();
}

/* 4. Đọc dữ liệu từ thanh ghi RC522 (Bit 7 = 1) */
uint8_t RC522_ReadReg(uint8_t addr) {
    uint8_t val;
    RC522_CS_LOW();
    SPI1_Transfer(((addr << 1) & 0x7E) | 0x80);
    val = SPI1_Transfer(0x00);
    RC522_CS_HIGH();
    return val;
}

/* 5. Khởi tạo bộ định thời, sóng mang 13.56MHz và bật Anten */
void RC522_Init(void) {
    uint8_t temp;
    RC522_SPI_Config();
    /* Reset cứng qua chân PB0 */
    RC522_RST_LOW();
    for (volatile int i = 0; i < 10000; i++);
    RC522_RST_HIGH();
    for (volatile int i = 0; i < 10000; i++);
    /* Soft Reset */
    RC522_WriteReg(MFRC522_REG_COMMAND, PCD_RESETPHASE);
    /* Cấu hình Timer nội bộ cho giao tiếp thẻ (f_timer = 13.56MHz / (2*TPrescaler+1)) */
    RC522_WriteReg(MFRC522_REG_T_MODE, 0x8D);       // TAuto=1; Prescaler high 4 bits
    RC522_WriteReg(MFRC522_REG_T_PRESCALER, 0x3E);  // TPrescaler = 3390 -> ~25us/tick
    RC522_WriteReg(MFRC522_REG_T_RELOAD_L, 30);     // Reload = 30 -> timeout ~750us
    RC522_WriteReg(MFRC522_REG_T_RELOAD_H, 0);
    RC522_WriteReg(MFRC522_REG_TX_ASK, 0x40);       // Bắt buộc điều chế 100% ASK
    RC522_WriteReg(MFRC522_REG_MODE, 0x3D);         // Giá trị khởi tạo CRC = 0x6363
    /* Bật Anten (Set bit 0 và bit 1 của TxControlReg) */
    temp = RC522_ReadReg(MFRC522_REG_TX_CONTROL);
    if (!(temp & 0x03)) {
        RC522_WriteReg(MFRC522_REG_TX_CONTROL, temp | 0x03);
    }
}

static RC522_Status_t RC522_Transceive(const uint8_t *sendData,
                                       uint8_t sendLength,
                                       uint8_t txLastBits,
                                       uint8_t *receiveData,
                                       uint8_t *receiveLength,
                                       uint16_t *receiveBits) {
    uint8_t irq;
    uint8_t fifoLength;
    uint8_t lastBits;
    uint16_t timeout = 2000;
    uint8_t i;
    RC522_WriteReg(RC522_REG_COM_IEN, 0x77 | 0x80);
    RC522_WriteReg(RC522_REG_COM_IRQ, 0x7F);
    RC522_WriteReg(RC522_REG_FIFO_LEVEL, 0x80);
    for (i = 0; i < sendLength; i++) {
        RC522_WriteReg(RC522_REG_FIFO_DATA, sendData[i]);
    }
    RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_TRANSCEIVE);
    RC522_WriteReg(RC522_REG_BIT_FRAMING, (uint8_t)(0x80 | txLastBits));
    do {
        irq = RC522_ReadReg(RC522_REG_COM_IRQ);
        timeout--;
    } while (timeout > 0 && (irq & 0x01) == 0 && (irq & 0x30) == 0);
    RC522_WriteReg(RC522_REG_BIT_FRAMING, 0x00);
    if (timeout == 0 || (irq & 0x01) != 0 ||
        (RC522_ReadReg(RC522_REG_ERROR) & 0x1B) != 0) {
        RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_IDLE);
        return RC522_ERROR;
    }
    fifoLength = RC522_ReadReg(RC522_REG_FIFO_LEVEL);
    if (receiveLength != 0 && fifoLength > *receiveLength) {
        RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_IDLE);
        return RC522_ERROR;
    }
    for (i = 0; i < fifoLength; i++) {
        uint8_t value = RC522_ReadReg(RC522_REG_FIFO_DATA);
        if (receiveData != 0) {
            receiveData[i] = value;
        }
    }
    if (receiveLength != 0) {
        *receiveLength = fifoLength;
    }
    if (receiveBits != 0) {
        lastBits = RC522_ReadReg(RC522_REG_CONTROL) & 0x07;
        *receiveBits = fifoLength == 0
            ? 0
            : (uint16_t)(fifoLength - 1) * 8 + (lastBits != 0 ? lastBits : 8);
    }
    RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_IDLE);
    return RC522_OK;
}

static RC522_Status_t RC522_CalculateCRC(const uint8_t *data,
                                         uint8_t length,
                                         uint8_t crc[2]) {
    uint8_t irq;
    uint16_t timeout = 0x00FF;
    uint8_t i;
    RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_IDLE);
    RC522_WriteReg(RC522_REG_DIV_IRQ, 0x04);
    RC522_WriteReg(RC522_REG_FIFO_LEVEL, 0x80);
    for (i = 0; i < length; i++) {
        RC522_WriteReg(RC522_REG_FIFO_DATA, data[i]);
    }
    RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_CALC_CRC);
    do {
        irq = RC522_ReadReg(RC522_REG_DIV_IRQ);
        timeout--;
    } while (timeout > 0 && (irq & 0x04) == 0);
    RC522_WriteReg(MFRC522_REG_COMMAND, RC522_CMD_IDLE);
    if (timeout == 0) {
        return RC522_ERROR;
    }
    crc[0] = RC522_ReadReg(RC522_REG_CRC_RESULT_L);
    crc[1] = RC522_ReadReg(RC522_REG_CRC_RESULT_H);
    return RC522_OK;
}

RC522_Status_t RC522_Request(void) {
    uint8_t request = 0x26;
    uint8_t atqa[2];
    uint8_t receiveLength = sizeof(atqa);
    uint16_t receiveBits;
    if (RC522_Transceive(&request, 1, 7, atqa, &receiveLength, &receiveBits) != RC522_OK ||
        receiveBits != 16) {
        return RC522_ERROR;
    }
    return RC522_OK;
}

RC522_Status_t RC522_Anticoll(uint8_t uid[4]) {
    uint8_t anticollision[] = { 0x93, 0x20 };
    uint8_t serial[5];
    uint8_t receiveLength = sizeof(serial);
    uint16_t receiveBits;
    uint8_t checksum;
    uint8_t i;
    if (uid == 0 ||
        RC522_Transceive(anticollision, sizeof(anticollision), 0,
                         serial, &receiveLength, &receiveBits) != RC522_OK ||
        receiveLength != sizeof(serial) || receiveBits != 40) {
        return RC522_ERROR;
    }
    checksum = serial[0] ^ serial[1] ^ serial[2] ^ serial[3];
    if (checksum != serial[4]) {
        return RC522_ERROR;
    }
    for (i = 0; i < 4; i++) {
        uid[i] = serial[i];
    }
    return RC522_OK;
}

void RC522_Halt(void) {
    uint8_t haltCommand[] = { 0x50, 0x00 };
    uint8_t crc[2];
    if (RC522_CalculateCRC(haltCommand, sizeof(haltCommand), crc) == RC522_OK) {
        uint8_t frame[] = { haltCommand[0], haltCommand[1], crc[0], crc[1] };
        (void)RC522_Transceive(frame, sizeof(frame), 0, 0, 0, 0);
    }
}