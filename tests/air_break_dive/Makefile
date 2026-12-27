# Host test of the air break integration in the dive mode: the real
# check_warning.c (check_warning2(), check_AirBreak(), the better gas and better
# setpoint hints) is compiled on the host together with air_break.c and linked
# against a small set of stubs for the rest of the firmware (test_air_break_dive.c).
#
# Usage: make -C tests/air_break_dive          run the checks
#
# The firmware headers are used as they are (including the CMSIS and HAL headers
# from Common/Drivers); no target code is compiled or run, and the stubs replace
# the deco information, settings and gas switching of the real firmware.

CC ?= cc
CFLAGS ?= -std=gnu99 -Wall -Wextra -O1

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BUILD := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/build

SRC := test_air_break_dive.c $(TOP)/Discovery/Src/check_warning.c $(TOP)/Discovery/Src/air_break.c
INC := -I$(TOP)/Discovery/Inc -I$(TOP)/Common/Inc \
	-I$(TOP)/Common/Drivers/CMSIS/Include -I$(TOP)/Common/Drivers/STM32F4xx/Include \
	-I$(TOP)/Common/Drivers/STM32F4xx_HAL_Driver/Inc
DEFS := -DSTM32 -DSTM32F4 -DSTM32F429xx -DSTM32F429IITx

check: $(BUILD)/test_air_break_dive
	$(BUILD)/test_air_break_dive

$(BUILD)/test_air_break_dive: $(SRC) $(TOP)/Discovery/Inc/air_break.h $(TOP)/Common/Inc/air_break_cfg.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(DEFS) $(INC) -o $@ $(SRC)

clean:
	rm -rf $(BUILD)

.PHONY: check clean
