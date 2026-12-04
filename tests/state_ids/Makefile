# Host check that the menu state IDs of Discovery/Inc/tStructure.h are unique,
# except for the documented pairs in check_state_ids.c.
#
# Usage: make -C tests/state_ids
#
# The check is built and run once for every combination of the switches that
# change the set of IDs: ENABLE_MOTION_CONTROL, ENABLE_CAVEMODE,
# ENABLE_SETTING_PROFILES, ENABLE_ADVANCED_GAS and HAVE_DEBUG_VIEW.

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BUILD := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))/build
HEADER := $(TOP)/Discovery/Inc/tStructure.h

check: $(BUILD)/state_table.inc check_state_ids.c
	@set -e; \
	n=0; \
	while [ $$n -lt 32 ]; do \
		defs=; name=; \
		if [ $$((n & 1)) -ne 0 ]; then defs="$$defs -DENABLE_MOTION_CONTROL"; name="$$name+motion"; fi; \
		if [ $$((n & 2)) -ne 0 ]; then defs="$$defs -DENABLE_CAVEMODE"; name="$$name+cave"; fi; \
		if [ $$((n & 4)) -ne 0 ]; then defs="$$defs -DENABLE_SETTING_PROFILES"; name="$$name+profiles"; fi; \
		if [ $$((n & 8)) -ne 0 ]; then defs="$$defs -DENABLE_ADVANCED_GAS"; name="$$name+advgas"; fi; \
		if [ $$((n & 16)) -ne 0 ]; then defs="$$defs -DSTATE_IDS_NO_DEBUG_VIEW"; name="$$name-debugview"; else name="$$name+debugview"; fi; \
		$(CC) $(CFLAGS) $$defs -DSTATE_IDS_CONFIG="\"$$name\"" \
			-I$(BUILD) -I$(TOP)/Common/Inc -I$(TOP)/Discovery/Inc \
			-o $(BUILD)/check_state_ids check_state_ids.c; \
		$(BUILD)/check_state_ids; \
		n=$$((n + 1)); \
	done

# One table entry per St* define that uses _MB(); entries for IDs that are not
# defined in the configuration under test (commented out or behind #if) are
# skipped by their #ifdef.
$(BUILD)/state_table.inc: $(HEADER)
	@mkdir -p $(BUILD)
	tr -d '\r' < $(HEADER) \
		| sed -n 's/^[[:space:]]*#[[:space:]]*define[[:space:]][[:space:]]*\(St[A-Za-z0-9_]*\)[[:space:]][[:space:]]*_MB(.*/\1/p' \
		| sort -u \
		| while read -r n; do printf '#ifdef %s\n{"%s", %s},\n#endif\n' "$$n" "$$n" "$$n"; done > $@

clean:
	rm -rf $(BUILD)

.PHONY: check clean
