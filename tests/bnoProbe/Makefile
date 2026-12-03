# Host test of the BNO08x probe of the RTE (debug view): make -C tests/bnoProbe
# The test includes Small_CPU/Src/i2c.c and Small_CPU/Src/bnoProbe.c and runs them on a mock of the HAL I2C layer.

ROOT := ../..
CC ?= gcc
CFLAGS := -std=gnu11 -g -O0 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	-Ishim -I. -I$(ROOT)/Small_CPU/Inc -I$(ROOT)/Common/Inc -I$(ROOT)/Discovery/Inc

all: test

test_bnoProbe: test_bnoProbe.c mock_hal.c mock_hal.h $(ROOT)/Small_CPU/Src/i2c.c $(ROOT)/Small_CPU/Src/bnoProbe.c $(ROOT)/Common/Inc/bnoProbeData.h
	$(CC) $(CFLAGS) -o $@ test_bnoProbe.c mock_hal.c

test: test_bnoProbe
	./test_bnoProbe

clean:
	rm -f test_bnoProbe

.PHONY: all test clean
