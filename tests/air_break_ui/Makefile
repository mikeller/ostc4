# Host test of the air break texts of the dive screen: the five new text tokens
# exist in every language and resolve like the display routine resolves them,
# and the labels and quick action prompts fit their fields in FontT24 / FontT42 /
# FontT48 with the glyph widths of the real fonts (t7 and t3).
#
# Usage: make -C tests/air_break_ui          run the checks
#
# Compiles Discovery/Src/text_multilanguage.c and the font tables
# (Discovery/Inc/Fonts) on the host.

CC ?= cc
CFLAGS ?= -std=gnu99 -Wall -Wextra -Werror -O1

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BUILD := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/build

SRC := test_air_break_ui.c
DEPS := $(TOP)/Discovery/Src/text_multilanguage.c $(TOP)/Discovery/Inc/text_multilanguage.h \
	$(TOP)/Discovery/Inc/Fonts/font_T24.h $(TOP)/Discovery/Inc/Fonts/font_T42.h $(TOP)/Discovery/Inc/Fonts/font_T48_plus.h
INC := -I$(TOP)/Discovery/Src -I$(TOP)/Discovery/Inc -I$(TOP)/Common/Inc

check: $(BUILD)/test_air_break_ui
	$(BUILD)/test_air_break_ui

$(BUILD)/test_air_break_ui: $(SRC) $(DEPS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ $(SRC)

clean:
	rm -rf $(BUILD)

.PHONY: check clean
