///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Inc/bnoProbeView.h
/// \brief  Text and place of the result of the I2C address scan on the surface debug page (debug view).
///
/// The scan is described in Small_CPU/Src/bnoProbe.c, the result arrives in SBnoProbeInfo (Common/Inc/bnoProbeData.h). This file builds the texts without drawing, so that
/// the host test (tests/bnoProbe/test_layout.c) can measure them with the fonts of the firmware. t7.c draws them with Gfx_write_label_var() and FontT24 (cell 28 pixels high).
///
/// Layout, x and y of the top left corner of the cell as Gfx_write_label_var() takes them, screen 800 x 480:
///   strip     x 692 to 799, 5 lines at y 101, 129, 157, 185, 213 (cells y 102 to 241): state of the scan, then the acknowledged addresses in at most 4 lines
///   guess     x 400 to 799, y 247: the names which the address table gives to the acknowledged addresses
///   legend    x 400 to 799, y 275: how to read the strip
/// The strip is free on the surface debug page: the ink of the battery in volts ends at x = 684 and that of the icon of the battery at x = 672, the counters of the lost frames end at
/// y = 90, nothing else is in x >= 686 between y = 91 and y = 246. The lines of the guess and the legend are the places of the raw packets of the BNO08x probe (y 247 and 275) and of its
/// detail line, which are empty when the BNO08x did not send a packet, so they are only drawn then (t7.c: info->lastRead == 0).
//////////////////////////////////////////////////////////////////////////////

#ifndef BNO_PROBE_VIEW_H
#define BNO_PROBE_VIEW_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "bnoProbeData.h"

#define BNO_VIEW_STRIP_X			692
#define BNO_VIEW_STRIP_Y			101
#define BNO_VIEW_LINE_PITCH			28			/* height of the cell of FontT24 */
#define BNO_VIEW_LIST_LINES			4			/* lines of addresses below the state line */
#define BNO_VIEW_WIDE_X				400
#define BNO_VIEW_GUESS_Y			247
#define BNO_VIEW_LEGEND_Y			275
#define BNO_VIEW_RIGHT				799			/* last column of the screen: the text of a line has to end here */

#define BNO_VIEW_TEXT_SIZE			40
#define BNO_VIEW_GUESS_ENTRIES		4			/* names in the guess line */
#define BNO_VIEW_LEGEND				"I2C ACK, 7-bit hex, ? = not in table"

/* Text of the first line of the strip, from the scan state. Returns 1 if it is to be drawn as a warning. The progress is the share of the 112 addresses which were probed */
static inline uint8_t BnoView_StateText(const SBnoProbeInfo *info, char text[BNO_VIEW_TEXT_SIZE])
{
	unsigned percent;

	switch (info->scanState) {
	case BNO_SCAN_NONE:
		snprintf(text, BNO_VIEW_TEXT_SIZE, "scan -");
		return 0;
	case BNO_SCAN_RUNNING:
		percent = (unsigned)info->scanProbed * 100u / BNO_SCAN_ADDR_CNT;
		snprintf(text, BNO_VIEW_TEXT_SIZE, "scan %u%%", percent > 100u ? 100u : percent);
		return 0;
	case BNO_SCAN_DONE:
		snprintf(text, BNO_VIEW_TEXT_SIZE, "done %u", info->scanCount);
		return 0;
	case BNO_SCAN_ABORTED:
		snprintf(text, BNO_VIEW_TEXT_SIZE, "abort %u", info->scanCount);
		return 0;
	case BNO_SCAN_BUS_FAULT:
		snprintf(text, BNO_VIEW_TEXT_SIZE, "FAULT %02X", info->scanFaultAddress);
		return 1;
	default:
		snprintf(text, BNO_VIEW_TEXT_SIZE, "scan ?");
		return 0;
	}
}

static inline uint8_t BnoView_BitmapComplete(const SBnoProbeInfo *info)
{
	return (info->recordsSeen & BNO_SCAN_RECORDS_SEEN) == BNO_SCAN_RECORDS_SEEN;
}

/* The acknowledged addresses, in at most BNO_VIEW_LIST_LINES lines of text. Addresses which are not in the address table of the RTE (BnoScan_GuessName() is 0) come first, with a
 * "?" before each, 2 in a line and drawn as a warning (unknown[n] is 1). The known addresses follow, 3 in a line. If they do not fit, the last line is "+n" with the number of
 * the addresses which are not shown. Returns the number of lines, 0 until all records of the bitmap were received. */
static inline uint8_t BnoView_ListLines(const SBnoProbeInfo *info, char lines[BNO_VIEW_LIST_LINES][BNO_VIEW_TEXT_SIZE], uint8_t unknown[BNO_VIEW_LIST_LINES])
{
	uint8_t address;
	uint8_t pass;
	uint8_t unknownCount = 0;
	uint8_t knownCount = 0;
	uint8_t shown = 0;
	uint8_t n = 0;
	uint8_t limit;

	if (!BnoView_BitmapComplete(info))
		return 0;

	for (address = BNO_SCAN_FIRST_ADDR; address <= BNO_SCAN_LAST_ADDR; address++) {
		if (BnoScan_GetBit(info->scanBitmap, address)) {
			if (BnoScan_GuessName(address))
				knownCount++;
			else
				unknownCount++;
		}
	}

	if ((unknownCount + 1u) / 2u + (knownCount + 2u) / 3u <= BNO_VIEW_LIST_LINES)
		limit = BNO_VIEW_LIST_LINES;
	else
		limit = BNO_VIEW_LIST_LINES - 1u;		/* the last line is for the number of the addresses which are not shown */

	for (pass = 0; pass < 2; pass++) {
		uint8_t perLine = pass == 0 ? 2 : 3;
		uint8_t inLine = 0;

		for (address = BNO_SCAN_FIRST_ADDR; address <= BNO_SCAN_LAST_ADDR; address++) {
			size_t len;

			if (!BnoScan_GetBit(info->scanBitmap, address) || (BnoScan_GuessName(address) == 0) != (pass == 0))
				continue;
			if (inLine == 0) {
				if (n >= limit)
					break;
				lines[n][0] = 0;
				unknown[n] = pass == 0;
				n++;
			}
			len = strlen(lines[n - 1]);
			snprintf(&lines[n - 1][len], BNO_VIEW_TEXT_SIZE - len, "%s%s%02X", inLine ? " " : "", pass == 0 ? "?" : "", address);
			shown++;
			inLine++;
			if (inLine == perLine)
				inLine = 0;
		}
	}

	if (shown < unknownCount + knownCount) {
		snprintf(lines[n], BNO_VIEW_TEXT_SIZE, "+%u", unknownCount + knownCount - shown);
		unknown[n] = 0;
		n++;
	}
	return n;
}

/* The names which the address table gives to the acknowledged addresses, "guess: 19 acc 1E mag 64 gau 76 prs", for at most BNO_VIEW_GUESS_ENTRIES addresses. If more of them
 * answered, the line has one entry less and ends with "+", so that it still fits the screen. A guess from the table, not a detection. Returns 0 if there is nothing to show. */
static inline uint8_t BnoView_GuessText(const SBnoProbeInfo *info, char text[BNO_VIEW_TEXT_SIZE])
{
	uint8_t address;
	uint8_t total = 0;
	uint8_t limit;
	uint8_t entries = 0;
	size_t len = snprintf(text, BNO_VIEW_TEXT_SIZE, "guess:");

	if (!BnoView_BitmapComplete(info))
		return 0;

	for (address = BNO_SCAN_FIRST_ADDR; address <= BNO_SCAN_LAST_ADDR; address++) {
		if (BnoScan_GuessName(address) && BnoScan_GetBit(info->scanBitmap, address))
			total++;
	}
	limit = total > BNO_VIEW_GUESS_ENTRIES ? BNO_VIEW_GUESS_ENTRIES - 1u : total;

	for (address = BNO_SCAN_FIRST_ADDR; address <= BNO_SCAN_LAST_ADDR && entries < limit; address++) {
		const char *name = BnoScan_GuessName(address);

		if (name && BnoScan_GetBit(info->scanBitmap, address)) {
			len += snprintf(&text[len], BNO_VIEW_TEXT_SIZE - len, " %02X %s", address, name);
			entries++;
		}
	}
	if (total > limit)
		snprintf(&text[len], BNO_VIEW_TEXT_SIZE - len, " +");
	return entries != 0;
}

#endif /* BNO_PROBE_VIEW_H */
