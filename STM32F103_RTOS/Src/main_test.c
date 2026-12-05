#include "stm32f10x.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_gpio.h"
#include "FreeRTOS.h"
#include "task.h"

static void Led_Init(void){
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);
    gpio.GPIO_Pin = GPIO_Pin_13;
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOC, &gpio);
    GPIO_SetBits(GPIOC, GPIO_Pin_13);
}

static void LedTask(void *argument){
    (void)argument;
    for (;;){
        GPIO_ResetBits(GPIOC, GPIO_Pin_13);
        vTaskDelay(pdMS_TO_TICKS(500U));
        GPIO_SetBits(GPIOC, GPIO_Pin_13);
        vTaskDelay(pdMS_TO_TICKS(500U));
    }
}

int main(void){
    SystemCoreClockUpdate();
    Led_Init();

    if (xTaskCreate(LedTask, "LED", configMINIMAL_STACK_SIZE, NULL, 1U, NULL) != pdPASS){
        GPIO_ResetBits(GPIOC, GPIO_Pin_13);
        for (;;){}
    }

    vTaskStartScheduler();
    GPIO_ResetBits(GPIOC, GPIO_Pin_13);
    for (;;){}
}

void vApplicationMallocFailedHook(void){
    taskDISABLE_INTERRUPTS();
    for (;;){}
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *taskName){
    (void)task;
    (void)taskName;
    taskDISABLE_INTERRUPTS();
    for (;;){}
}