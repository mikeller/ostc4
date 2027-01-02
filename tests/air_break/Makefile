# Host test of the air break regime (Discovery/Src/air_break.c): configuration
# sanitising, choice of the break candidate and the state machine with its
# timers.
#
# Usage: make -C tests/air_break          run the checks
#
# The module under test uses standard C only, no firmware headers are needed.

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BUILD := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/build

SRC := test_air_break.c $(TOP)/Discovery/Src/air_break.c
INC := -I$(TOP)/Common/Inc -I$(TOP)/Discovery/Inc

check: $(BUILD)/test_air_break
	$(BUILD)/test_air_break

$(BUILD)/test_air_break: $(SRC) $(TOP)/Discovery/Inc/air_break.h $(TOP)/Common/Inc/air_break_cfg.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ $(SRC)

clean:
	rm -rf $(BUILD)

.PHONY: check clean
