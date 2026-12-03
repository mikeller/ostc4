/**
  ******************************************************************************
  * @file    bnoProbe.c
  * @brief   Read only probe of a BNO08x (BNO085 / BNO086) on the I2C bus of the RTE (debug view)
  *
  * Question: is a BNO08x connected to the I2C bus of the OSTC 5, at which address, and what does it answer?
  *
  * The main CPU asks for a probe with bnoProbeRequest while its surface debug page is shown. The probe takes one step per 100 ms cycle of the surface mode
  * (BnoProbe_Step(), 75 ms into the cycle, after the compass and the ambient light, not in the last cycle of a second), every step is a single HAL call:
  *   1. HAL_I2C_IsDeviceReady() for 0x4A (HAL address 0x94), if there is no acknowledge for 0x4B (0x96). 2 trials each, no data is read.
  *   2. after an acknowledge: one write of the request for the product ID (SHTP: length 6, channel 2, sequence 0, report 0xF9, reserved 0).
  *   3. up to BNO_PROBE_MAX_READS reads of BNO_SHTP_READ_SIZE bytes (one transfer with one stop each, no repeated start) while no product ID response
  *      (report 0xF8) was received and BNO_PROBE_MAX_READ_MS were not used. Each packet is classified by its channel and the first byte of the payload
  *      (advertisement, reset complete, initialize response, product ID). There is no read after the product ID response.
  *
  * Why several reads: a BNO08x which was not read since its start has its advertisement (about 300 bytes), the reset message of the executable (channel 1) and the
  * initialization message of the sensor hub (channel 2) waiting before the answer to the request. A read which ends before the end of a packet leaves the rest for the
  * next read, which starts with a header with bit 15 of the length set (continuation, SHTP 2.3.1). The probe does not decode continuations, it reads them to get to
  * the packets behind them.
  * That is 13 steps at most, 1.5 s (9 steps per second, the last cycle of a second is left alone).
  *
  * What the probe never does: reset, initialize or configure the BNO08x, enable or read sensor reports, write the FRS or the DCD, and it does not use a GPIO.
  * The only thing which is written to the device is the request for the product ID.
  *
  * Bus rules:
  *  - the probe runs in the surface mode only and only on an OSTC 5 (the main CPU tells the RTE with displayVersion). It stops in every other mode,
  *    and when global.I2C_SystemStatus is not HAL_OK. Nothing of the probe runs in the dive mode, during the calibration of the compass and in the sleep mode.
  *  - a missing acknowledge (NACK) is the normal result and is not an error of the bus. The helpers of i2c.c do not touch global.I2C_SystemStatus and do not
  *    count errors.
  *  - a time out or a busy bus is a fault: the bus is reset at once (I2C_Probe_Recover(), as the recovery of the scheduler does), the result is
  *    BNO_RESULT_BUS_FAULT and there is no further probe until the RTE is restarted. The next access of the compass or the pressure sensor already finds a
  *    clean handle.
  *  - a BNO085 which is read while it has nothing to send holds the clock until it has data (data sheet 1000-3927, 1.2.2.2), a BNO086 sends zero length packets.
  *    The request for the product ID makes sure that there is a packet to read until the answer was read, which is the last read. If the answer does not come,
  *    the read of a BNO085 ends with a time out, which is a bus fault as above.
  *
  * Trigger: one probe per request. A request is accepted if there was none for BNO_PROBE_REARM_MS (the debug page was left and shown again) and no
  * probe is running. The probe which is started consumes the request, so the following frames with the request do nothing until the debug page was left for the
  * time. A request which is refused because the bus is not OK (not an OSTC 5, or global.I2C_SystemStatus not HAL_OK) is not consumed.
  *
  * The result is sent to the main CPU as records (bnoProbeData.h), one per cycle, in turn: 13 records, 9 per second, a turn takes 1.44 s.
  *
  * Scan of the I2C bus (BNO_SCAN_*): which addresses acknowledge? It is a positive control of the probe (the known devices of the bus have to answer through the same helper
  * as the BNO08x does, I2C_Probe_IsDeviceReadyTrials()) and a search for any other device, for example a gyro on another address than 0x4A and 0x4B.
  * It starts with the step after the probe of the BNO08x ended, whatever its result, but not after BNO_RESULT_ABORTED and BNO_RESULT_BUS_FAULT, and it follows every rule of
  * the probe: once per trigger, surface mode only, OSTC 5 only, only while global.I2C_SystemStatus is HAL_OK, stopped without access of the bus when the mode changes
  * (compass calibration, dive, sleep), a time out or HAL_BUSY is one reset of the bus and the lock for the rest of the boot (BNO_SCAN_BUS_FAULT, the address is reported).
  *  - Addresses: the 7 bit addresses 0x08 to 0x77, 112 addresses. Not scanned: 0x00 to 0x07 and 0x78 to 0x7F, which the I2C specification reserves (UM10204, table 5: general
  *    call, START byte, CBUS, other bus formats, Hs-mode master codes, 10 bit addressing). The general call is the one with an effect on devices (the MCP3424 data sheet
  *    describes General Call Reset and Latch), so it is not addressed. No address of 0x08 to 0x77 is left out: there is nothing in the address table of this RTE which an address
  *    with the write bit and no data does anything to (see the devices below), and a scan which skips addresses cannot tell that nothing is there.
  *  - Per address one HAL_I2C_IsDeviceReady(): START, the address with the write bit, ACK or NACK, STOP. 1 trial, time out 5 ms. No data byte is sent and nothing is read.
  *  - Two addresses per step of the probe (BNO_SCAN_PER_STEP), 56 steps, that is 56 / 9 = 6.2 s (9 steps per second). A step is about 2 x 0.3 ms on the bus
  *    (START, 9 bits at 88 kHz, STOP for each address). The probe of the BNO08x takes 13 steps at most, so a probe and its scan take 69 steps, 7.7 s at most, before the bus is left alone.
  *    A bus fault ends the step at once, the bound of the reset is as for the probe. BNO_SCAN_MAX_MS stops the scan if the scheduler is so slow that the steps do not come.
  *  - The step is the one of the probe (scheduler.c, 75 ms into the 100 ms cycle), which comes after the pressure sensor (20 ms), the compass (50 ms) and the ambient light
  *    (70 ms) of the same cycle. All of them are blocking calls of the same loop and no transfer is started in an interrupt (the interrupt and DMA transfer functions of the HAL are not used),
  *    so the scan never overlaps a transfer of another user. pressure_update_alternating() sends the conversion command, waits for the conversion (2 to 11 ms with HAL_Delay()) and reads the result in the same call: when
  *    the step of the scan runs, no conversion of the pressure sensor is running and the result was read, the next conversion is started 45 ms later by the next cycle.
  *    The scan does not run if global.I2C_SystemStatus is not HAL_OK, which is when the scheduler is about to repair the bus.
  *  - Known devices on the bus (HAL address in i2c.h, 7 bit address after the dash), what an address with the write bit and no data can do to them:
  *      LSM303AGR 0x19 (accelerometer) and 0x1E (magnetometer), LSM303D 0x1E: every write transfer of the data sheets (LSM303AGR DocID027765 rev 11, LSM303D DocID023312 rev 2) is
  *        SAD+W, then the register address SUB, then data. Without SUB and data nothing is written. The data sheets do not describe an address only transfer: inference that it is ignored.
  *      HMC5883L 0x1E (gen 1): the data sheet (Honeywell, form 900405 rev E) sets the address pointer with the byte after the address. Without it the pointer stays. Same inference.
  *      MMA8452Q 0x1C (gen 1): data sheet rev 4.1: write is address, register address, data. No register is written without them (inference for the address only transfer).
  *      MCP3424 0x68 (external ADC of gen 3): Microchip data sheet DS22088C: after the address with the write bit the device expects one configuration byte, and a conversion is
  *        started by a configuration byte (5.3.3: "If the device receives a write command with a new configuration setting, the device immediately begins a new conversion").
  *        Without the byte the configuration and a conversion which runs are not changed (inference from that statement). Not on the bus without an external sensor.
  *      LTC2941 0x64 (battery gauge): Analog Devices data sheet rev. C: a write is address, command (register) byte, data. The alert response address 0x0C is used with a read bit
  *        and the gauge does not drive the alert in this firmware (batteryGasGauge.c sets AL/CC to off, 0xF8 and 0xF9 in the control register), so scanning 0x0C does nothing to it.
  *      MS5837 0x76 and MS5803 0x77 (pressure): the interface is command based (reset 0x1E, convert 0x40 to 0x5A, read ADC 0x00, read PROM 0xA0 to 0xAE, as pressure.c uses it).
  *        An address only transfer has no command. The data sheets could not be read for this change, so this is inference. The scheduling above keeps it away from a conversion.
  *      BNO08x 0x4A and 0x4B: the probe has addressed them with the same call before. The data sheet (1000-3927) was not read for this: inference that an address only write is harmless.
  *    Devices which are not known are not known to be safe: an address with the write bit but no data is what an i2cdetect quick write does, and that is known to disturb
  *    some EEPROMs. The repo has no I2C EEPROM, and the scan reports what it finds, it does not touch what it finds.
  *  - The state and the bitmap are sent in the records BNO_REC_SCAN_*. The bitmap is monotonic while the scan runs, so a turn of records which mixes two steps is still true.
  ******************************************************************************
  */

#include "configuration.h"

#ifdef HAVE_DEBUG_VIEW

#include <string.h>
#include "stm32f4xx_hal.h"
#include "scheduler.h"
#include "gpio.h"
#include "i2c.h"
#include "bnoProbe.h"

#define BNO_SCAN_PER_STEP			2u			/* addresses per step. 112 / 2 = 56 steps, at 9 steps per second 6.2 s */
#define BNO_SCAN_TRIALS				1u			/* one start and one address per address */
#define BNO_SCAN_MAX_MS				15000u		/* the scan is stopped after this time, whatever the scheduler did. 2.4 times the 6.2 s which it takes */

#define BNO_SHTP_HEADER_SIZE		4u
#define BNO_SHTP_READ_SIZE			128u		/* bytes of a read, as the common drivers of the BNO08x read. A read longer than the packet is padded with zeros by the BNO08x */
#define BNO_SHTP_MAX_LENGTH			4096u		/* longer is not accepted as the length of a packet */
#define BNO_SHTP_MAX_CHANNEL		5u			/* SHTP channels 0 (command / advertisement) to 5 */
#define BNO_SHTP_CONTINUATION		0x8000u		/* bit 15 of the length */
#define BNO_SHTP_CHANNEL_COMMAND	0u
#define BNO_SHTP_CHANNEL_EXECUTABLE	1u
#define BNO_SHTP_CHANNEL_CONTROL	2u
#define BNO_SHTP_RESPONSE_ADVERTISEMENT	0u		/* first byte of the payload on the command channel */
#define BNO_SHTP_RESPONSE_ERROR_LIST	1u

#define BNO_REPORT_COMMAND_RESPONSE	0xF1u
#define BNO_COMMAND_INITIALIZE_RSP	0x84u		/* command field of the response to the initialize command */
#define BNO_REPORT_PRODUCT_ID_RSP	0xF8u
#define BNO_EXEC_RESET_COMPLETE		0x01u
#define BNO_PRODUCT_ID_NEEDED		12u			/* bytes of the payload of the product ID response up to the build number */

typedef enum {
	BNO_ST_IDLE = 0,		/* no probe running */
	BNO_ST_ADDR_4A,
	BNO_ST_ADDR_4B,
	BNO_ST_WRITE,
	BNO_ST_READ
} BnoProbeState_t;

typedef struct {
	uint8_t state;
	uint8_t result;
	uint8_t flags;
	uint8_t halAddress;						/* address which was acknowledged */
	uint8_t reads;							/* number of reads */
	uint32_t readMs;						/* time spent in the reads */
	uint8_t swMajor;
	uint8_t swMinor;
	uint8_t resetCause;
	uint32_t partNumber;
	uint32_t buildNumber;
	uint8_t haveFirst;
	uint8_t firstKind;
	uint8_t firstRead;
	uint8_t firstRaw[BNO_PROBE_RAW_SIZE];
	uint8_t lastKind;
	uint8_t lastRead;
	uint8_t lastRaw[BNO_PROBE_RAW_SIZE];
} SBnoProbeResult;

typedef struct {
	uint8_t state;							/* BNO_SCAN_* */
	uint8_t next;							/* index of the next address to probe, the number of addresses probed */
	uint8_t count;							/* addresses which acknowledged */
	uint8_t faultAddress;					/* 7 bit address at which the bus fault was seen, 0: none */
	uint8_t bitmap[BNO_SCAN_BITMAP_SIZE];	/* bit n: the address BNO_SCAN_FIRST_ADDR + n acknowledged */
	uint32_t startTick;						/* time of the first step, for BNO_SCAN_MAX_MS */
} SBnoScan;

typedef struct {
	SBnoProbeResult r;
	SBnoScan scan;
	uint8_t scanGeneration;					/* counts the probes, so that the main CPU can tell the bitmap of a new probe from the one before */
	uint8_t reportActive;					/* the records are sent */
	uint8_t nextRecord;
	uint8_t armed;							/* a request starts a probe */
	uint8_t scanWanted;						/* the scan follows the probe */
	uint8_t busFaultLock;
	uint32_t lastRequestTick;
} SBnoProbe;

static SBnoProbe bnoProbe = {.armed = 1};

static uint8_t bnoProbe_readBuffer[BNO_SHTP_READ_SIZE];		/* not on the stack, which is 1 KB (startup_stm32f4xx.S) */
static uint8_t bnoProbe_productIdRequest[6] = {0x06, 0x00, BNO_SHTP_CHANNEL_CONTROL, 0x00, 0xF9, 0x00};	/* SHTP header: length 6, channel 2, sequence 0, then report 0xF9 and reserved 0 */

static uint8_t bnoProbe_isAllowed(void)
{
	return global.mode == MODE_SURFACE && global.I2C_SystemStatus == HAL_OK;
}

static void bnoProbe_finish(uint8_t result)
{
	bnoProbe.r.state = BNO_ST_IDLE;
	bnoProbe.r.result = result;

	if (bnoProbe.scanWanted && result != BNO_RESULT_ABORTED && result != BNO_RESULT_BUS_FAULT) {
		bnoProbe.scan.state = BNO_SCAN_RUNNING;
		bnoProbe.scan.startTick = HAL_GetTick();
	}
	bnoProbe.scanWanted = 0;
}

/* the bus did not answer as it should: reset it now, before the compass or the pressure sensor use it, and do not probe again */
static void bnoProbe_fault(void)
{
	I2C_Probe_Recover();
	bnoProbe.busFaultLock = 1;
	bnoProbe_finish(BNO_RESULT_BUS_FAULT);
}

/* One step of the scan: up to BNO_SCAN_PER_STEP addresses, each one address with the write bit, no data, no read. Same handling of faults as in the probe */
static void bnoScan_step(void)
{
	SBnoScan *scan = &bnoProbe.scan;
	uint8_t n;

	if (!bnoProbe_isAllowed() || HAL_GetTick() - scan->startTick > BNO_SCAN_MAX_MS) {
		scan->state = BNO_SCAN_ABORTED;
		return;
	}

	for (n = 0; n < BNO_SCAN_PER_STEP && scan->next < BNO_SCAN_ADDR_CNT; n++) {
		uint8_t address = BNO_SCAN_FIRST_ADDR + scan->next;
		I2C_ProbeStatus_t status = I2C_Probe_IsDeviceReadyTrials(address << 1, BNO_SCAN_TRIALS);

		if (status == I2C_PROBE_FAULT) {
			scan->faultAddress = address;
			I2C_Probe_Recover();
			bnoProbe.busFaultLock = 1;
			scan->state = BNO_SCAN_BUS_FAULT;
			return;
		}
		if (status == I2C_PROBE_OK) {
			BnoScan_SetBit(scan->bitmap, address);
			scan->count++;
		}
		scan->next++;
	}

	if (scan->next >= BNO_SCAN_ADDR_CNT)
		scan->state = BNO_SCAN_DONE;
}

static uint8_t bnoProbe_ackNoShtpResult(void)
{
	return bnoProbe.r.halAddress == BNO_PROBE_HALADDR_4A ? BNO_RESULT_ACK_4A_NO_SHTP : BNO_RESULT_ACK_4B_NO_SHTP;
}

/* result at the end of the reads, from what was seen */
static void bnoProbe_finishReads(void)
{
	uint8_t flags = bnoProbe.r.flags;

	if (flags & BNO_FLAG_PRODUCT_ID)
		bnoProbe_finish(BNO_RESULT_PRODUCT_ID);
	else if (flags & BNO_FLAG_ADVERTISEMENT)
		bnoProbe_finish(BNO_RESULT_ADVERTISEMENT);
	else if (flags & (BNO_FLAG_RESET_COMPLETE | BNO_FLAG_INIT_RESPONSE | BNO_FLAG_CONTINUATION | BNO_FLAG_OTHER_SHTP))
		bnoProbe_finish(BNO_RESULT_SHTP_OTHER);
	else
		bnoProbe_finish(bnoProbe_ackNoShtpResult());
}

/* Classifies a packet which was read, keeps what the packet tells in bnoProbe.r */
static uint8_t bnoProbe_classify(const uint8_t *buf)
{
	uint16_t rawLength = buf[0] | buf[1] << 8;
	uint16_t length = rawLength & ~BNO_SHTP_CONTINUATION;
	uint8_t channel = buf[2];
	const uint8_t *payload = &buf[BNO_SHTP_HEADER_SIZE];
	uint16_t payloadLength;

	if (rawLength == 0u || rawLength == 0xFFFFu)	/* nothing to read or nobody drives the bus */
		return BNO_KIND_INVALID;
	if (length < BNO_SHTP_HEADER_SIZE || length > BNO_SHTP_MAX_LENGTH || channel > BNO_SHTP_MAX_CHANNEL)
		return BNO_KIND_INVALID;

	if (rawLength & BNO_SHTP_CONTINUATION) {
		bnoProbe.r.flags |= BNO_FLAG_CONTINUATION;
		return BNO_KIND_CONTINUATION;
	}

	payloadLength = length - BNO_SHTP_HEADER_SIZE;
	if (payloadLength > BNO_SHTP_READ_SIZE - BNO_SHTP_HEADER_SIZE)
		payloadLength = BNO_SHTP_READ_SIZE - BNO_SHTP_HEADER_SIZE;		/* only this part was read */

	if (channel == BNO_SHTP_CHANNEL_COMMAND && payloadLength > 0u) {
		if (payload[0] == BNO_SHTP_RESPONSE_ADVERTISEMENT) {
			bnoProbe.r.flags |= BNO_FLAG_ADVERTISEMENT;
			return BNO_KIND_ADVERTISEMENT;
		}
		bnoProbe.r.flags |= BNO_FLAG_OTHER_SHTP;
		return payload[0] == BNO_SHTP_RESPONSE_ERROR_LIST ? BNO_KIND_ERROR_LIST : BNO_KIND_OTHER;
	}
	if (channel == BNO_SHTP_CHANNEL_EXECUTABLE && payloadLength > 0u && payload[0] == BNO_EXEC_RESET_COMPLETE) {
		bnoProbe.r.flags |= BNO_FLAG_RESET_COMPLETE;
		return BNO_KIND_RESET_COMPLETE;
	}
	if (channel == BNO_SHTP_CHANNEL_CONTROL && payloadLength >= BNO_PRODUCT_ID_NEEDED && payload[0] == BNO_REPORT_PRODUCT_ID_RSP) {
		bnoProbe.r.flags |= BNO_FLAG_PRODUCT_ID;
		bnoProbe.r.resetCause = payload[1];
		bnoProbe.r.swMajor = payload[2];
		bnoProbe.r.swMinor = payload[3];
		bnoProbe.r.partNumber = BnoProbeInfo_GetLe32(&payload[4]);
		bnoProbe.r.buildNumber = BnoProbeInfo_GetLe32(&payload[8]);
		return BNO_KIND_PRODUCT_ID;
	}
	if (channel == BNO_SHTP_CHANNEL_CONTROL && payloadLength >= 3u && payload[0] == BNO_REPORT_COMMAND_RESPONSE && payload[2] == BNO_COMMAND_INITIALIZE_RSP) {
		bnoProbe.r.flags |= BNO_FLAG_INIT_RESPONSE;
		return BNO_KIND_INIT_RESPONSE;
	}

	bnoProbe.r.flags |= BNO_FLAG_OTHER_SHTP;
	return BNO_KIND_OTHER;
}

static void bnoProbe_stepRead(void)
{
	uint8_t *buf = bnoProbe_readBuffer;
	uint32_t tickStart = HAL_GetTick();
	I2C_ProbeStatus_t status = I2C_Probe_Receive(bnoProbe.r.halAddress, buf, BNO_SHTP_READ_SIZE);
	uint8_t kind;

	bnoProbe.r.readMs += HAL_GetTick() - tickStart;

	if (status == I2C_PROBE_FAULT) {
		bnoProbe_fault();
		return;
	}
	if (status != I2C_PROBE_OK) {		/* the device does not answer any more: keep what was seen */
		bnoProbe_finishReads();
		return;
	}

	bnoProbe.r.reads++;
	kind = bnoProbe_classify(buf);

	if (kind != BNO_KIND_INVALID && !bnoProbe.r.haveFirst) {
		bnoProbe.r.haveFirst = 1;
		bnoProbe.r.firstKind = kind;
		bnoProbe.r.firstRead = bnoProbe.r.reads;
		memcpy(bnoProbe.r.firstRaw, buf, BNO_PROBE_RAW_SIZE);
	}
	bnoProbe.r.lastKind = kind;
	bnoProbe.r.lastRead = bnoProbe.r.reads;
	memcpy(bnoProbe.r.lastRaw, buf, BNO_PROBE_RAW_SIZE);

	if (kind == BNO_KIND_PRODUCT_ID || bnoProbe.r.reads >= BNO_PROBE_MAX_READS || bnoProbe.r.readMs >= BNO_PROBE_MAX_READ_MS)
		bnoProbe_finishReads();
}

/* the raw bytes of a packet are sent in three records (A: header and payload 0, B: payload 1 to 5, C: payload 6 and 7, the kind and the number of the read) */
static void bnoProbe_rawRecord(uint8_t rec[BNO_PROBE_REC_SIZE], const uint8_t *raw, uint8_t kind, uint8_t read, uint8_t part)
{
	if (part == 0u) {
		memcpy(&rec[1], &raw[0], 5);
	} else if (part == 1u) {
		memcpy(&rec[1], &raw[5], 5);
	} else {
		rec[1] = raw[10];
		rec[2] = raw[11];
		rec[3] = kind;
		rec[4] = read;
	}
}

static void bnoProbe_putLe32(uint8_t *p, uint32_t value)
{
	p[0] = value;
	p[1] = value >> 8;
	p[2] = value >> 16;
	p[3] = value >> 24;
}

/* sends the next record */
static void bnoProbe_publish(void)
{
	const SBnoProbeResult *r = &bnoProbe.r;
	uint8_t rec[BNO_PROBE_REC_SIZE] = {0};

	rec[0] = bnoProbe.nextRecord;
	switch (bnoProbe.nextRecord) {
	case BNO_REC_SUMMARY:
		rec[1] = r->result;
		rec[2] = r->flags;
		rec[3] = r->reads;
		rec[4] = r->swMajor;
		rec[5] = r->swMinor;
		break;
	case BNO_REC_PART:
		bnoProbe_putLe32(&rec[1], r->partNumber);
		rec[5] = r->resetCause;
		break;
	case BNO_REC_BUILD:
		bnoProbe_putLe32(&rec[1], r->buildNumber);
		break;
	case BNO_REC_FIRST_A:
	case BNO_REC_FIRST_B:
	case BNO_REC_FIRST_C:
		bnoProbe_rawRecord(rec, r->firstRaw, r->firstKind, r->firstRead, bnoProbe.nextRecord - BNO_REC_FIRST_A);
		break;
	case BNO_REC_SCAN_SUMMARY:
		rec[1] = bnoProbe.scan.state;
		rec[2] = bnoProbe.scan.count;
		rec[3] = bnoProbe.scan.next;
		rec[4] = bnoProbe.scanGeneration;
		rec[5] = bnoProbe.scan.faultAddress;
		break;
	case BNO_REC_SCAN_A:
		memcpy(&rec[1], &bnoProbe.scan.bitmap[0], 5);
		break;
	case BNO_REC_SCAN_B:
		memcpy(&rec[1], &bnoProbe.scan.bitmap[5], 5);
		break;
	case BNO_REC_SCAN_C:
		memcpy(&rec[1], &bnoProbe.scan.bitmap[10], 4);
		break;
	default:
		bnoProbe_rawRecord(rec, r->lastRaw, r->lastKind, r->lastRead, bnoProbe.nextRecord - BNO_REC_LAST_A);
		break;
	}
	BnoProbeRecord_Seal(rec);
	BnoProbeRecord_Put(&global.dataSendToMaster, rec);

	bnoProbe.nextRecord++;
	if (bnoProbe.nextRecord >= BNO_REC_CNT)
		bnoProbe.nextRecord = 0;
}

void BnoProbe_Step(void)
{
	I2C_ProbeStatus_t status;

	if (bnoProbe.r.state != BNO_ST_IDLE) {
		if (!bnoProbe_isAllowed()) {
			bnoProbe_finish(BNO_RESULT_ABORTED);
		} else {
			switch (bnoProbe.r.state) {
			case BNO_ST_ADDR_4A:
				status = I2C_Probe_IsDeviceReady(BNO_PROBE_HALADDR_4A);
				if (status == I2C_PROBE_OK) {
					bnoProbe.r.flags |= BNO_FLAG_ACK_4A;
					bnoProbe.r.halAddress = BNO_PROBE_HALADDR_4A;
					bnoProbe.r.state = BNO_ST_WRITE;
				} else if (status == I2C_PROBE_NACK) {
					bnoProbe.r.state = BNO_ST_ADDR_4B;
				} else {
					bnoProbe_fault();
				}
				break;
			case BNO_ST_ADDR_4B:
				status = I2C_Probe_IsDeviceReady(BNO_PROBE_HALADDR_4B);
				if (status == I2C_PROBE_OK) {
					bnoProbe.r.flags |= BNO_FLAG_ACK_4B;
					bnoProbe.r.halAddress = BNO_PROBE_HALADDR_4B;
					bnoProbe.r.state = BNO_ST_WRITE;
				} else if (status == I2C_PROBE_NACK) {
					bnoProbe_finish(BNO_RESULT_NO_ACK);
				} else {
					bnoProbe_fault();
				}
				break;
			case BNO_ST_WRITE:
				status = I2C_Probe_Transmit(bnoProbe.r.halAddress, bnoProbe_productIdRequest, sizeof(bnoProbe_productIdRequest));
				if (status == I2C_PROBE_OK)
					bnoProbe.r.state = BNO_ST_READ;
				else if (status == I2C_PROBE_NACK)
					bnoProbe_finish(bnoProbe_ackNoShtpResult());
				else
					bnoProbe_fault();
				break;
			case BNO_ST_READ:
				bnoProbe_stepRead();
				break;
			default:
				bnoProbe_finish(BNO_RESULT_ABORTED);
				break;
			}
		}
	} else if (bnoProbe.scan.state == BNO_SCAN_RUNNING) {
		bnoScan_step();
	}

	if (bnoProbe.reportActive)
		bnoProbe_publish();
}

void BnoProbe_Request(void)
{
	uint32_t now;

	if (global.mode != MODE_SURFACE)
		return;

	now = HAL_GetTick();
	if (now - bnoProbe.lastRequestTick >= BNO_PROBE_REARM_MS)
		bnoProbe.armed = 1;
	bnoProbe.lastRequestTick = now;

	if (!bnoProbe.armed || bnoProbe.r.state != BNO_ST_IDLE || bnoProbe.busFaultLock)
		return;

	if (GPIO_GetVersion() == 0 || global.I2C_SystemStatus != HAL_OK) {
		memset(&bnoProbe.r, 0, sizeof(bnoProbe.r));		/* the result of an earlier probe is not shown with this one */
		memset(&bnoProbe.scan, 0, sizeof(bnoProbe.scan));
		bnoProbe.scanGeneration++;
		bnoProbe.r.result = BNO_RESULT_NOT_ALLOWED;
		bnoProbe.scanWanted = 0;
		bnoProbe.nextRecord = 0;
		bnoProbe.reportActive = 1;
		return;
	}

	memset(&bnoProbe.r, 0, sizeof(bnoProbe.r));
	memset(&bnoProbe.scan, 0, sizeof(bnoProbe.scan));
	bnoProbe.scanGeneration++;
	bnoProbe.r.state = BNO_ST_ADDR_4A;
	bnoProbe.r.result = BNO_RESULT_RUNNING;
	bnoProbe.scanWanted = 1;
	bnoProbe.nextRecord = 0;				/* the next record is the summary, it tells the main CPU that a new probe started */
	bnoProbe.armed = 0;
	bnoProbe.reportActive = 1;
}

void BnoProbe_Abort(void)
{
	if (bnoProbe.r.state != BNO_ST_IDLE)
		bnoProbe_finish(BNO_RESULT_ABORTED);
	if (bnoProbe.scan.state == BNO_SCAN_RUNNING)
		bnoProbe.scan.state = BNO_SCAN_ABORTED;
}

uint8_t BnoProbe_GetResult(void)
{
	return bnoProbe.r.result;
}

uint8_t BnoProbe_GetScanState(void)
{
	return bnoProbe.scan.state;
}

uint8_t BnoProbe_IsRunning(void)
{
	return bnoProbe.r.state != BNO_ST_IDLE;
}

uint8_t BnoProbe_IsLocked(void)
{
	return bnoProbe.busFaultLock;
}

#endif /* HAVE_DEBUG_VIEW */
