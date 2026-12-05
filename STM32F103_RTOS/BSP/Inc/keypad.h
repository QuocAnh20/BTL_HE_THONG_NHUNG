#ifndef __KEYPAD_H
#define __KEYPAD_H

#include "stm32f10x.h"

void Keypad_Init(void);
char Keypad_ScanRaw(void);
char Keypad_GetKey(void);

#endif