# Host check of the line selection of the menu pages (Discovery/Src/tMenu.c):
# lines which are marked as unused with disableLineOfMenu() must never be
# reached by the cursor, for every number of used lines of a page.
#
# The functions under test are cut out of tMenu.c (the file needs the whole
# firmware), so the check runs the code of the firmware, not a copy.
#
# Usage: make -C tests/menu_lines

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
HERE := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
BUILD := $(HERE)/build
SRC ?= $(TOP)/Discovery/Src/tMenu.c

check: $(BUILD)/test_menu_lines
	$(BUILD)/test_menu_lines

$(BUILD)/test_menu_lines: $(BUILD)/tmenu_extract.inc test_menu_lines.c
	$(CC) $(CFLAGS) -I$(BUILD) -I$(TOP)/Common/Inc -I$(TOP)/Discovery/Inc -o $@ test_menu_lines.c

$(BUILD)/tmenu_extract.inc: $(SRC) Makefile
	@mkdir -p $(BUILD)
	{ sed -n '/^typedef struct$$/,/^} SMenuMemory;/p' $(SRC) | sed '1,2d;$$d' > $(BUILD)/members.inc; \
	  sed -n '/^void disableLineOfMenu/,/^}/p' $(SRC); \
	  sed -n '/^static void findValidPosition/,/^}/p' $(SRC); \
	  sed -n '/^void tM_setLinesForPage/,/^}/p' $(SRC); } > $@
	@test -s $(BUILD)/members.inc && test $$(grep -c '^}' $@) -ge 3

.PHONY: check
