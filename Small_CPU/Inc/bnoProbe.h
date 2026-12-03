/**
  ******************************************************************************
  * @file    bnoProbe.h
  * @brief   Read only probe of a BNO08x (BNO085 / BNO086) on the I2C bus of the RTE (debug view)
  ******************************************************************************
  */

#ifndef BNO_PROBE_H
#define BNO_PROBE_H

#include "configuration.h"

#ifdef HAVE_DEBUG_VIEW

#include <stdint.h>
#include "bnoProbeData.h"

/* Address of the BNO08x as the HAL wants it (7 bit address shifted left): the two addresses which the DI pin of the BNO08x selects */
#define BNO_PROBE_HALADDR_4A		0x94u		/* 7 bit address 0x4A */
#define BNO_PROBE_HALADDR_4B		0x96u		/* 7 bit address 0x4B */

#define BNO_PROBE_MAX_READS			10u			/* reads after the request for the product ID: the rest of the advertisement, the messages of the reset, the product ID */
#define BNO_PROBE_MAX_READ_MS		150u		/* time on the bus of all these reads. A read of 128 bytes at 88 kHz takes 13 ms */
#define BNO_PROBE_REARM_MS			3000u		/* a new probe is only accepted after no request was received for this time */

/* Called for every frame from the main CPU which asks for a probe, from scheduleSpecial_Evaluate_DataSendToSlave() */
void BnoProbe_Request(void);

/* One step of the probe and then of the address scan which follows it, called once per 100 ms cycle of the surface mode */
void BnoProbe_Step(void);

/* Stops a probe and a scan which are running, called when the surface mode is entered. Does not touch the bus */
void BnoProbe_Abort(void);

/* Result code (BNO_RESULT_*) and the state of the bus fault lock, for the tests */
uint8_t BnoProbe_GetResult(void);
uint8_t BnoProbe_GetScanState(void);		/* BNO_SCAN_* */
uint8_t BnoProbe_IsRunning(void);
uint8_t BnoProbe_IsLocked(void);

#endif /* HAVE_DEBUG_VIEW */

#endif /* BNO_PROBE_H */
