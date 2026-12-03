# Host tests of the BNO08x probe and of the I2C scan of the RTE (debug view): make -C tests/bnoProbe
# test_bnoProbe includes Small_CPU/Src/i2c.c and Small_CPU/Src/bnoProbe.c and runs them on a mock of the HAL I2C layer.
# test_layout measures the text of the scan on the surface debug page of the main CPU (Discovery/Inc/bnoProbeView.h) with the fonts of the firmware.

ROOT := ../..
CC ?= gcc
CFLAGS := -std=gnu11 -g -O0 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	-Ishim -I. -I$(ROOT)/Small_CPU/Inc -I$(ROOT)/Common/Inc -I$(ROOT)/Discovery/Inc

all: test

test_bnoProbe: test_bnoProbe.c mock_hal.c mock_hal.h $(ROOT)/Small_CPU/Src/i2c.c $(ROOT)/Small_CPU/Src/bnoProbe.c $(ROOT)/Common/Inc/bnoProbeData.h
	$(CC) $(CFLAGS) -o $@ test_bnoProbe.c mock_hal.c

test_layout: test_layout.c $(ROOT)/Discovery/Inc/bnoProbeView.h $(ROOT)/Common/Inc/bnoProbeData.h
	$(CC) -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable -Wno-unused-const-variable -Ishim -I$(ROOT)/Small_CPU/Inc -I$(ROOT)/Common/Inc -I$(ROOT)/Discovery/Inc -o $@ test_layout.c

test: test_bnoProbe test_layout
	./test_bnoProbe
	./test_layout

clean:
	rm -f test_bnoProbe test_layout

.PHONY: all test clean
