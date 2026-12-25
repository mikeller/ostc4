# Host test of the ascent rate guide (Discovery/Src/ascent_guide.c): vertical
# speed estimator, target selection, colour classification, bar geometry and
# unit conversion.
#
# Usage: make -C tests/ascent_guide          run the checks
#        make -C tests/ascent_guide report   print the estimator figures
#        make -C tests/ascent_guide render   write images of the field to build/images
#
# The module under test uses standard C only, no firmware headers are needed.

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BUILD := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/build

SRC := test_ascent_guide.c $(TOP)/Discovery/Src/ascent_guide.c
INC := -I$(TOP)/Common/Inc -I$(TOP)/Discovery/Inc

check: $(BUILD)/test_ascent_guide
	$(BUILD)/test_ascent_guide

report: $(BUILD)/test_ascent_guide
	$(BUILD)/test_ascent_guide --report

render: $(BUILD)/test_ascent_guide
	@mkdir -p $(BUILD)/images
	$(BUILD)/test_ascent_guide --render $(BUILD)/images

$(BUILD)/test_ascent_guide: $(SRC) $(TOP)/Discovery/Inc/ascent_guide.h $(TOP)/Common/Inc/ascent_guide_cfg.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ $(SRC) -lm

clean:
	rm -rf $(BUILD)

.PHONY: check report render clean
