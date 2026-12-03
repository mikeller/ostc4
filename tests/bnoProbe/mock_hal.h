/* Mock of the HAL I2C layer for the host test of the BNO08x probe.
 * It behaves like the HAL of the STM32F4 where it matters for the probe: a transfer on a handle which is not ready returns HAL_BUSY, HAL_I2C_IsDeviceReady()
 * leaves the handle busy and locked after a time out (the transfer functions do not), HAL_I2C_DeInit() releases the handle. */
#ifndef MOCK_HAL_H
#define MOCK_HAL_H

#include <stdint.h>
#include "stm32f4xx_hal.h"

typedef enum {
	MOCK_ACK = 0,			/* the device answers */
	MOCK_NACK,				/* HAL_ERROR, handle ready and unlocked */
	MOCK_TIMEOUT,			/* HAL_TIMEOUT, handle ready and unlocked (as the transfer functions leave it) */
	MOCK_TIMEOUT_LOCKED,	/* HAL_TIMEOUT, handle busy and locked (as HAL_I2C_IsDeviceReady leaves it) */
	MOCK_BUSY				/* HAL_BUSY, handle ready (the busy flag of the bus did not clear) */
} MockOutcome;

#define MOCK_PACKET_SIZE	(128u)
#define MOCK_MAX_PACKETS	(16u)
#define MOCK_LOG_SIZE		(1024u)

typedef struct {
	char type;				/* 'R' IsDeviceReady, 'W' transmit, 'r' receive, 'D' deinit, 'I' init, 'G' GPIO write, 'F' digital filter.
							 * While scanPhase is set: 'Q' IsDeviceReady, 'X' transmit, 'y' receive */
	uint16_t addr;
	uint16_t size;
	uint8_t data[8];		/* first bytes of a write */
} MockEvent;

typedef struct {
	/* script */
	MockOutcome ready[2];						/* IsDeviceReady at HAL address 0x94 (index 0) and 0x96 (index 1) */
	MockOutcome write;							/* the one write of the probe */
	MockOutcome read[MOCK_MAX_PACKETS + 2];		/* outcome of read n (0 based) */
	uint8_t packets[MOCK_MAX_PACKETS][MOCK_PACKET_SIZE];
	unsigned numPackets;						/* queued answers; after them the device answers with idleByte */
	uint8_t idleByte;
	HAL_StatusTypeDef initResult;				/* result of HAL_I2C_Init */
	uint8_t scanPhase;							/* set by the test while the step is the one of the address scan: the accesses are logged and counted as 'Q', 'X' and 'y' */
	MockOutcome scan[128];						/* IsDeviceReady in the scan phase, by 7 bit address (all MOCK_NACK after mock_reset()) */
	uint32_t scanTrialsMin;						/* Trials and Timeout of the calls in the scan phase */
	uint32_t scanTrialsMax;
	uint32_t scanTimeoutMax;
	GPIO_PinState sda;
	unsigned readDurationMs;					/* time of one read of 128 bytes */
	uint32_t lastTrials;						/* Trials and Timeout of the last call of HAL_I2C_IsDeviceReady() */
	uint32_t lastTimeout;

	/* state */
	unsigned nextPacket;
	uint32_t tick;
	uint32_t busMs;								/* time spent in transfers, to measure a step */
	unsigned numRead;
	unsigned counts[256];						/* number of events by type */
	MockEvent log[MOCK_LOG_SIZE];
	unsigned numLog;
	unsigned gpioWritesOtherThanScl;
} MockHal;

extern MockHal mock;

void mock_reset(void);
void mock_advance(uint32_t ms);					/* time passes without bus activity */
void mock_queue_packet(const uint8_t *data, unsigned len);	/* answer of the next read, padded with 0 to the size of a read */

#endif
