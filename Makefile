MCU = atmega328p
F_CPU = 16000000UL

BUILD_DIR = build

# Überschreibbar beim Aufruf, z.B. make flash PORT=/dev/ttyUSB0
# GCC_DIR leer lassen (make GCC_DIR=), um die Tools aus dem PATH zu nehmen
PORT    ?= COM3
GCC_DIR ?= /d/avr-gcc/bin

PROGRAMMER_ARGS ?= -P $(PORT)

TOOL_PREFIX = $(if $(GCC_DIR),$(GCC_DIR)/)
AVRDUDE_CONF ?= $(if $(GCC_DIR),$(GCC_DIR)/avrdude.conf)

CC      = "$(TOOL_PREFIX)avr-gcc"
OBJCOPY = "$(TOOL_PREFIX)avr-objcopy"
SIZE    = "$(TOOL_PREFIX)avr-size"
AVRDUDE = "$(TOOL_PREFIX)avrdude" $(if $(AVRDUDE_CONF),-C "$(AVRDUDE_CONF)")

UART_FRAMESIZE ?= 8

CFLAGS = -mmcu=$(MCU) -DF_CPU=$(F_CPU) -DUART_FRAMESIZE=$(UART_FRAMESIZE)
CFLAGS += -Iapp -Ibsp -Ihal -Idsp -Iutil
CFLAGS += -ffunction-sections -fdata-sections
# Warnings
CFLAGS += -Wall -Wextra -Wconversion -Wshadow
# Optimizations
CFLAGS += -std=gnu23 -Os
CFLAGS += -MMD -MP
# --gc-sections removes unused functions. Reduce load
LDFLAGS = -mmcu=$(MCU) -Wl,--gc-sections

.DEFAULT_GOAL := all

# alle .c Dateien aus diesen Ordnern einsammeln
SRCS = $(wildcard app/*.c bsp/*.c hal/*.c dsp/*.c util/*.c)
# jede z.B. hal/gpio.c wird zu build/hal/gpio.o
OBJS = $(patsubst %.c, $(BUILD_DIR)/%.o, $(SRCS))

$(BUILD_DIR)/%.o: %.c
	mkdir -p $(dir $@) && $(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/main.elf: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) -lm -o $@

$(BUILD_DIR)/main.hex: $(BUILD_DIR)/main.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

flash: $(BUILD_DIR)/main.hex
	$(AVRDUDE) -c arduino -p $(MCU) $(PROGRAMMER_ARGS) -D -U flash:w:$<

-include $(OBJS:.o=.d)

.PHONY: clean all flash size

all : $(BUILD_DIR)/main.hex

clean :
	rm -rf $(BUILD_DIR)

size : $(BUILD_DIR)/main.elf
	$(SIZE) $<
