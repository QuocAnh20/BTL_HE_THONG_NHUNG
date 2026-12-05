TARGET = firmware
BUILD_DIR ?= Build
PREFIX = arm-none-eabi-
APP_MAIN ?= Src/main.c

CC = $(PREFIX)gcc
AS = $(PREFIX)gcc -x assembler-with-cpp
OBJCOPY = $(PREFIX)objcopy
SIZE = $(PREFIX)size
PROGRAMMER ?= C:/Program Files/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe

MCU = -mcpu=cortex-m3 -mthumb -mfloat-abi=soft
DEFS = -DSTM32F103xB -DSTM32F10X_MD -DUSE_STDPERIPH_DRIVER
INCLUDES = -IInc \
-IBSP/Inc \
-IDrivers/CMSIS/CM3/DeviceSupport/ST/STM32F10x \
-IDrivers/STM32F10x_StdPeriph_Driver/inc \
-IDrivers/CMSIS/Core/Include \
-IDrivers/CMSIS/Device/ST/STM32F1xx/Include \
-IFreeRTOS/Source/include \
-IFreeRTOS/Source/portable/GCC/ARM_CM3

C_SOURCES = $(APP_MAIN) \
BSP/Src/keypad.c \
BSP/Src/i2c_oled.c \
BSP/Src/rc522.c \
BSP/Src/servo.c \
BSP/Src/store.c \
BSP/Src/led.c \
Drivers/CMSIS/CM3/DeviceSupport/ST/STM32F10x/system_stm32f10x.c \
Drivers/STM32F10x_StdPeriph_Driver/src/stm32f10x_gpio.c \
Drivers/STM32F10x_StdPeriph_Driver/src/stm32f10x_rcc.c \
Drivers/STM32F10x_StdPeriph_Driver/src/stm32f10x_i2c.c \
Drivers/STM32F10x_StdPeriph_Driver/src/stm32f10x_spi.c \
Drivers/STM32F10x_StdPeriph_Driver/src/stm32f10x_exti.c \
Drivers/STM32F10x_StdPeriph_Driver/src/stm32f10x_tim.c \
Drivers/STM32F10x_StdPeriph_Driver/src/misc.c \
$(RTOS_SOURCES)

RTOS_SOURCES = FreeRTOS/Source/tasks.c \
FreeRTOS/Source/queue.c \
FreeRTOS/Source/event_groups.c \
FreeRTOS/Source/list.c \
FreeRTOS/Source/stream_buffer.c \
FreeRTOS/Source/portable/GCC/ARM_CM3/port.c \
FreeRTOS/Source/portable/MemMang/heap_4.c
ASM_SOURCES = startup_stm32f103xb.s

CFLAGS = $(MCU) -std=gnu11 $(DEFS) $(INCLUDES) -Og -g3 -Wall -Wextra -ffunction-sections -fdata-sections -MMD -MP
LDSCRIPT = STM32F103C8Tx_FLASH.ld
LDFLAGS = $(MCU) -specs=nano.specs -T$(LDSCRIPT) -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref -Wl,--gc-sections -Wl,--print-memory-usage
LIBS = -lc -lm -lnosys

OBJECTS = $(addprefix $(BUILD_DIR)/,$(notdir $(C_SOURCES:.c=.o)))
OBJECTS += $(addprefix $(BUILD_DIR)/,$(notdir $(ASM_SOURCES:.s=.o)))
vpath %.c $(sort $(dir $(C_SOURCES)))
vpath %.s $(sort $(dir $(ASM_SOURCES)))

.PHONY: all baremetal clean size flash flash-ocd
all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin

# Independent bare-metal build; outputs go to a separate directory so RTOS
# object files can never be reused with different compiler/source settings.
baremetal:
	$(MAKE) APP_MAIN=Src/main_baremetal.c RTOS_SOURCES= BUILD_DIR=Build/baremetal all

$(BUILD_DIR)/%.o: %.c Makefile | $(BUILD_DIR)
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.s Makefile | $(BUILD_DIR)
	$(AS) -c $(MCU) $(DEFS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) Makefile $(LDSCRIPT)
	$(CC) $(OBJECTS) $(LDFLAGS) $(LIBS) -o $@
	$(SIZE) $@

$(BUILD_DIR)/%.hex: $(BUILD_DIR)/%.elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf
	$(OBJCOPY) -O binary -S $< $@

$(BUILD_DIR):
	cmd /d /c if not exist "$(subst /,\,$(BUILD_DIR))" mkdir "$(subst /,\,$(BUILD_DIR))"

size: $(BUILD_DIR)/$(TARGET).elf
	$(SIZE) $<

flash: all
	"$(PROGRAMMER)" -c port=SWD -w "$(BUILD_DIR)/$(TARGET).bin" 0x08000000 -v -rst

flash-ocd: all
	openocd -f interface/stlink.cfg -f target/stm32f1x.cfg -c "program $(BUILD_DIR)/$(TARGET).elf verify reset exit"

clean:
ifeq ($(OS),Windows_NT)
	-cmd /d /c if exist "$(subst /,\,$(BUILD_DIR))" rmdir /s /q "$(subst /,\,$(BUILD_DIR))"
else
	-rm -rf $(BUILD_DIR)
endif

-include $(wildcard $(BUILD_DIR)/*.d)
