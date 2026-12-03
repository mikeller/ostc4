///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Common/Inc/bnoProbeData.h
/// \brief  Result of the BNO08x I2C probe, exchanged between the RTE and the main CPU (debug view).
///
/// The RTE probes the I2C bus for a BNO08x (BNO085 / BNO086) on request of the main CPU and sends the result in six bytes of the SPI frame which were not used before.
/// The main CPU collects the records in SBnoProbeInfo and shows them on the surface debug page.
/// The probe itself is described in Small_CPU/Src/bnoProbe.c.
///
/// The six bytes are one record, the RTE sends the records in turn, one with each 100 ms cycle of the surface mode:
///   byte 0  SPARE bytes of the header      bnoProbe_A[0]  record index (bits 0..3) and check value (bits 4..7)
///   byte 1                                 bnoProbe_A[1]  payload 0
///   byte 2  data[0]                        bnoProbe_B[0]  payload 1
///   byte 3                                 bnoProbe_B[1]  payload 2
///   byte 4  data[1]                        bnoProbe_B[0]  payload 3
///   byte 5                                 bnoProbe_B[1]  payload 4
/// The check value (XOR of the nibbles of the index and of the payload, and a constant so that a frame of zeros is not a record) detects a record which was read
/// while the RTE was writing it. The probe result does not change after the probe ended, so every record is repeated unchanged until the next probe.
/// Without a probe all six bytes are 0, which is the content of the frame before the probe was added.
///
/// The request for a probe is the byte bnoProbeRequest of SDataReceiveFromMaster: BNO_PROBE_REQUEST while the debug page is shown, 0 otherwise.
///
/// After the probe of the BNO08x the RTE scans the I2C bus for every address which acknowledges its address (BNO_SCAN_*, described in Small_CPU/Src/bnoProbe.c). The result
/// is the bitmap of the addresses which answered (112 addresses, 14 bytes: 3 records) and a summary record (state, count, progress, generation of the probe, address of a fault).
//////////////////////////////////////////////////////////////////////////////

#ifndef BNO_PROBE_DATA_H
#define BNO_PROBE_DATA_H

#include <stdint.h>
#include <string.h>
#include "data_exchange.h"

#define BNO_PROBE_REQUEST			0xB5u		/* value of bnoProbeRequest, anything else is no request */

#define BNO_PROBE_REC_SIZE			6u
#define BNO_PROBE_RAW_SIZE			12u			/* 4 bytes of the SHTP header and the first 8 bytes of the payload of a packet */

/* Result, as in the summary record */
#define BNO_RESULT_NOT_PROBED		0u			/* no probe since the start of the RTE */
#define BNO_RESULT_NO_ACK			1u			/* no acknowledge at 0x4A and 0x4B. Inconclusive: no device, or a BNO08x which does not answer at this time */
#define BNO_RESULT_ACK_4A_NO_SHTP	2u			/* acknowledge at 0x4A, no valid SHTP packet received */
#define BNO_RESULT_ACK_4B_NO_SHTP	3u			/* acknowledge at 0x4B, no valid SHTP packet received */
#define BNO_RESULT_ADVERTISEMENT	4u			/* advertisement packet (SHTP channel 0) received, no product ID. The address is in the flags */
#define BNO_RESULT_PRODUCT_ID		5u			/* product ID response (report 0xF8) received. The address is in the flags */
#define BNO_RESULT_BUS_FAULT		6u			/* the I2C bus did not answer as it should (time out or busy), the bus was reset. No probe until the RTE is restarted */
#define BNO_RESULT_RUNNING			7u			/* the probe is running */
#define BNO_RESULT_ABORTED			8u			/* the probe was stopped because the mode changed (dive, compass calibration, sleep) or the I2C bus of the RTE was not OK */
#define BNO_RESULT_NOT_ALLOWED		9u			/* the probe was requested but is not allowed: not an OSTC 5 or the I2C bus of the RTE was not OK. Like BNO_RESULT_RUNNING it removes the old records on the main CPU */
#define BNO_RESULT_SHTP_OTHER		10u			/* valid SHTP packets received, but neither an advertisement nor a product ID. The address is in the flags */

/* Flags of the summary record */
#define BNO_FLAG_ACK_4A				0x01u		/* the address 0x4A was acknowledged */
#define BNO_FLAG_ACK_4B				0x02u		/* the address 0x4B was acknowledged */
#define BNO_FLAG_ADVERTISEMENT		0x04u		/* advertisement packet seen */
#define BNO_FLAG_RESET_COMPLETE		0x08u		/* reset complete packet (channel 1) seen */
#define BNO_FLAG_INIT_RESPONSE		0x10u		/* initialize response (channel 2, report 0xF1, command 0x84) seen */
#define BNO_FLAG_PRODUCT_ID			0x20u		/* product ID response (channel 2, report 0xF8) seen, version, part number and build number are valid */
#define BNO_FLAG_CONTINUATION		0x40u		/* a continuation packet (bit 15 of the length) was seen and ignored */
#define BNO_FLAG_OTHER_SHTP			0x80u		/* another valid SHTP packet was seen */

/* Kind of a packet which was read */
#define BNO_KIND_NONE				0u
#define BNO_KIND_ADVERTISEMENT		1u
#define BNO_KIND_RESET_COMPLETE		2u
#define BNO_KIND_INIT_RESPONSE		3u
#define BNO_KIND_PRODUCT_ID			4u
#define BNO_KIND_OTHER				5u			/* valid SHTP header, other content */
#define BNO_KIND_CONTINUATION		6u			/* valid SHTP header with the continuation bit */
#define BNO_KIND_INVALID			7u			/* no valid SHTP header (no data, 0xFFFF as length, unknown channel, length out of range) */
#define BNO_KIND_ERROR_LIST			8u			/* SHTP error list (channel 0, response 1): the payload has the error codes, 11 is a write before the advertisement was read */

/* State of the scan of the I2C bus, in the scan summary record */
#define BNO_SCAN_NONE				0u			/* not scanned: no probe since the start of the RTE, the probe was refused or stopped before the scan started, or the bus is locked after a fault */
#define BNO_SCAN_RUNNING			1u			/* the scan is running, the bitmap has the acknowledges until now */
#define BNO_SCAN_DONE				2u			/* all addresses were probed */
#define BNO_SCAN_ABORTED			3u			/* stopped by a change of the mode, a bus which was not OK, or the time limit: the bitmap has the acknowledges until then */
#define BNO_SCAN_BUS_FAULT			4u			/* time out or busy bus: the bus was reset, no further probe until the RTE is restarted. The fault address is in the summary */

/* Scanned addresses: 7 bit addresses 0x08 to 0x77. The reserved addresses 0x00 to 0x07 and 0x78 to 0x7F of the I2C specification (UM10204, table 5) are not scanned. Bit n of the bitmap
 * (byte n / 8, bit n % 8) is the address BNO_SCAN_FIRST_ADDR + n */
#define BNO_SCAN_FIRST_ADDR			0x08u
#define BNO_SCAN_LAST_ADDR			0x77u
#define BNO_SCAN_ADDR_CNT			112u
#define BNO_SCAN_BITMAP_SIZE		14u

/* Records. The index is a 4 bit value */
#define BNO_REC_SUMMARY				0u			/* [1] result, [2] flags, [3] number of reads, [4] SH-2 version major, [5] minor (both valid with BNO_FLAG_PRODUCT_ID) */
#define BNO_REC_PART				1u			/* [1..4] software part number, little endian, [5] reset cause (valid with BNO_FLAG_PRODUCT_ID) */
#define BNO_REC_BUILD				2u			/* [1..4] software build number, little endian (valid with BNO_FLAG_PRODUCT_ID), [5] 0 */
#define BNO_REC_FIRST_A				3u			/* first valid packet (raw header and payload): [1..4] header, [5] payload 0 */
#define BNO_REC_FIRST_B				4u			/*                                              [1..5] payload 1..5 */
#define BNO_REC_FIRST_C				5u			/*                                              [1..2] payload 6..7, [3] BNO_KIND_*, [4] number of the read (1..), [5] 0 */
#define BNO_REC_LAST_A				6u			/* last packet which was read (valid or not), same layout as BNO_REC_FIRST_A to C */
#define BNO_REC_LAST_B				7u
#define BNO_REC_LAST_C				8u
#define BNO_REC_SCAN_SUMMARY		9u			/* [1] BNO_SCAN_* state, [2] number of acknowledges, [3] addresses probed (0..112), [4] generation of the probe (counts the probes, 8 bit), [5] address of a bus fault (7 bit, 0: none) */
#define BNO_REC_SCAN_A				10u			/* [1..5] bytes 0..4 of the bitmap */
#define BNO_REC_SCAN_B				11u			/* [1..5] bytes 5..9 of the bitmap */
#define BNO_REC_SCAN_C				12u			/* [1..4] bytes 10..13 of the bitmap, [5] 0 */
#define BNO_REC_CNT					13u

/* sets the check value of a record: the index is already set in the low bits of byte 0 */
static inline void BnoProbeRecord_Seal(uint8_t rec[BNO_PROBE_REC_SIZE])
{
	uint8_t chk = rec[0] & 0x0Fu;
	uint8_t i;

	chk ^= 0x05u;		/* all bytes 0 is not a valid record */
	for (i = 1; i < BNO_PROBE_REC_SIZE; i++) {
		chk ^= rec[i] & 0x0Fu;
		chk ^= rec[i] >> 4;
	}
	rec[0] &= 0x0Fu;
	rec[0] |= chk << 4;
}

/* returns 1 if the check value of the record is correct and the index is known */
static inline uint8_t BnoProbeRecord_IsValid(const uint8_t rec[BNO_PROBE_REC_SIZE])
{
	uint8_t copy[BNO_PROBE_REC_SIZE];

	memcpy(copy, rec, BNO_PROBE_REC_SIZE);
	BnoProbeRecord_Seal(copy);
	return copy[0] == rec[0] && (rec[0] & 0x0Fu) < BNO_REC_CNT;
}

static inline void BnoProbeRecord_Put(SDataExchangeSlaveToMaster *d, const uint8_t rec[BNO_PROBE_REC_SIZE])
{
	d->bnoProbe_A[0] = rec[0];
	d->bnoProbe_A[1] = rec[1];
	d->data[0].bnoProbe_B[0] = rec[2];
	d->data[0].bnoProbe_B[1] = rec[3];
	d->data[1].bnoProbe_B[0] = rec[4];
	d->data[1].bnoProbe_B[1] = rec[5];
}

static inline void BnoProbeRecord_Get(const SDataExchangeSlaveToMaster *d, uint8_t rec[BNO_PROBE_REC_SIZE])
{
	rec[0] = d->bnoProbe_A[0];
	rec[1] = d->bnoProbe_A[1];
	rec[2] = d->data[0].bnoProbe_B[0];
	rec[3] = d->data[0].bnoProbe_B[1];
	rec[4] = d->data[1].bnoProbe_B[0];
	rec[5] = d->data[1].bnoProbe_B[1];
}

static inline uint8_t BnoScan_GetBit(const uint8_t bitmap[BNO_SCAN_BITMAP_SIZE], uint8_t address)
{
	uint8_t n;

	if (address < BNO_SCAN_FIRST_ADDR || address > BNO_SCAN_LAST_ADDR)
		return 0;
	n = address - BNO_SCAN_FIRST_ADDR;
	return bitmap[n / 8u] >> (n % 8u) & 1u;
}

static inline void BnoScan_SetBit(uint8_t bitmap[BNO_SCAN_BITMAP_SIZE], uint8_t address)
{
	uint8_t n;

	if (address < BNO_SCAN_FIRST_ADDR || address > BNO_SCAN_LAST_ADDR)
		return;
	n = address - BNO_SCAN_FIRST_ADDR;
	bitmap[n / 8u] |= 1u << (n % 8u);
}

/* Device which the address table of the RTE (Small_CPU/Inc/i2c.h: the HAL address shifted right by one) or the probe of the BNO08x assigns to a 7 bit address. A guess from the table,
 * not a detection: the acknowledge of an address says that something answers, not what it is. Returns 0 for an address which is not in the table. */
static inline const char* BnoScan_GuessName(uint8_t address)
{
	switch (address) {
	case 0x19:				/* DEVICE_ACCELARATOR_303AGR 0x32: LSM303AGR accelerometer */
	case 0x1C:				/* DEVICE_ACCELARATOR_MMA8452Q 0x38: MMA8452Q accelerometer */
		return "acc";
	case 0x1E:				/* DEVICE_COMPASS_303D, _303AGR and _HMC5883L 0x3C: LSM303D, LSM303AGR or HMC5883L magnetometer */
		return "mag";
	case 0x4A:				/* BNO_PROBE_HALADDR_4A, _4B: the addresses of the BNO08x, which the probe asks for */
	case 0x4B:
		return "bno";
	case 0x64:				/* DEVICE_BATTERYGAUGE 0xC8: LTC2941 */
		return "gau";
	case 0x68:				/* DEVICE_EXTERNAL_ADC 0xD0: MCP3424 */
		return "adc";
	case 0x76:				/* DEVICE_PRESSURE_MS5837 0xEC */
	case 0x77:				/* DEVICE_PRESSURE_MS5803 0xEE */
		return "prs";
	default:
		return 0;
	}
}

/* What the main CPU knows about the probe, collected from the records */
typedef struct {
	uint8_t result;							/* BNO_RESULT_* */
	uint8_t flags;							/* BNO_FLAG_* */
	uint8_t reads;							/* number of reads */
	uint8_t swMajor;						/* SH-2 version, part number, build number and reset cause are valid with BNO_FLAG_PRODUCT_ID */
	uint8_t swMinor;
	uint8_t resetCause;
	uint32_t partNumber;
	uint32_t buildNumber;
	uint8_t firstKind;						/* BNO_KIND_*, number of the read and raw bytes of the first valid packet */
	uint8_t firstRead;
	uint8_t firstRaw[BNO_PROBE_RAW_SIZE];
	uint8_t lastKind;						/* the same for the last packet which was read */
	uint8_t lastRead;
	uint8_t lastRaw[BNO_PROBE_RAW_SIZE];
	uint16_t recordsSeen;					/* bit n: the record n was received. Bit 0 not set: no summary yet, nothing to show */
	uint8_t scanState;						/* BNO_SCAN_*, valid with the bit BNO_REC_SCAN_SUMMARY of recordsSeen. The bitmap is complete when the bits of the records A to C are set too */
	uint8_t scanCount;						/* number of acknowledges */
	uint8_t scanProbed;						/* addresses probed until now (0..112) */
	uint8_t scanGeneration;					/* the bitmap is removed when it changes */
	uint8_t scanFaultAddress;				/* 7 bit address of the bus fault, 0: none */
	uint8_t scanBitmap[BNO_SCAN_BITMAP_SIZE];
} SBnoProbeInfo;

#define BNO_SCAN_RECORDS_SEEN		((1u << BNO_REC_SCAN_SUMMARY) | (1u << BNO_REC_SCAN_A) | (1u << BNO_REC_SCAN_B) | (1u << BNO_REC_SCAN_C))

static inline uint32_t BnoProbeInfo_GetLe32(const uint8_t *p)
{
	uint32_t value = p[3];

	value = value << 8 | p[2];
	value = value << 8 | p[1];
	return value << 8 | p[0];
}

/* Takes one record. Records with a wrong check value are ignored, the same record is received repeatedly without harm.
 * The summary of a probe which just started (BNO_RESULT_RUNNING) or which was refused (BNO_RESULT_NOT_ALLOWED) removes the records of the probe before. */
static inline void BnoProbeInfo_Collect(SBnoProbeInfo *info, const uint8_t rec[BNO_PROBE_REC_SIZE])
{
	uint8_t index;
	uint8_t *raw;

	if (!BnoProbeRecord_IsValid(rec))
		return;

	index = rec[0] & 0x0Fu;
	switch (index) {
	case BNO_REC_SUMMARY:
		if (rec[1] == BNO_RESULT_RUNNING || rec[1] == BNO_RESULT_NOT_ALLOWED)
			memset(info, 0, sizeof(*info));
		info->result = rec[1];
		info->flags = rec[2];
		info->reads = rec[3];
		info->swMajor = rec[4];
		info->swMinor = rec[5];
		break;
	case BNO_REC_PART:
		info->partNumber = BnoProbeInfo_GetLe32(&rec[1]);
		info->resetCause = rec[5];
		break;
	case BNO_REC_BUILD:
		info->buildNumber = BnoProbeInfo_GetLe32(&rec[1]);
		break;
	case BNO_REC_SCAN_SUMMARY:
		if (rec[4] != info->scanGeneration) {		/* the bitmap of the scan before is not shown with this one */
			memset(info->scanBitmap, 0, sizeof(info->scanBitmap));
			info->recordsSeen &= (uint16_t)~(BNO_SCAN_RECORDS_SEEN & ~(1u << BNO_REC_SCAN_SUMMARY));
		}
		info->scanState = rec[1];
		info->scanCount = rec[2];
		info->scanProbed = rec[3];
		info->scanGeneration = rec[4];
		info->scanFaultAddress = rec[5];
		break;
	case BNO_REC_SCAN_A:
		memcpy(&info->scanBitmap[0], &rec[1], 5);
		break;
	case BNO_REC_SCAN_B:
		memcpy(&info->scanBitmap[5], &rec[1], 5);
		break;
	case BNO_REC_SCAN_C:
		memcpy(&info->scanBitmap[10], &rec[1], 4);
		break;
	default:
		raw = index < BNO_REC_LAST_A ? info->firstRaw : info->lastRaw;
		switch ((index - BNO_REC_FIRST_A) % 3u) {
		case 0:
			memcpy(&raw[0], &rec[1], 5);
			break;
		case 1:
			memcpy(&raw[5], &rec[1], 5);
			break;
		default:
			raw[10] = rec[1];
			raw[11] = rec[2];
			if (index < BNO_REC_LAST_A) {
				info->firstKind = rec[3];
				info->firstRead = rec[4];
			} else {
				info->lastKind = rec[3];
				info->lastRead = rec[4];
			}
			break;
		}
		break;
	}
	info->recordsSeen |= 1u << index;
}

#endif /* BNO_PROBE_DATA_H */
