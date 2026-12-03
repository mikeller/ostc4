/* Host test of the text and the place of the I2C scan on the surface debug page of the main CPU (Discovery/Inc/bnoProbeView.h, drawn by Discovery/Src/t7.c).
 * It measures the text with the glyphs of the fonts of the firmware, by the rules of GFX_write_string_color() and GFX_write_char() (gfx_engine.c): the advance of a glyph is its
 * width and that of a space the spacesize of the font, the column data of a glyph start at the bottom of the cell (index k is the row top + height - k), a column which starts with
 * 0x01 is empty. The whole rectangle of a glyph is written, also its blank pixels, so the rectangles of the cells must not overlap and not only the ink.
 * Build and run: make -C tests/bnoProbe */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx_fonts.h"
#include "Fonts/font_T24.h"
#include "Fonts/font_T42.h"
#include "Fonts/font_T48_plus.h"
#include "Fonts/image_battery.h"
#include "Fonts/image_ostc.h"
#include "bnoProbeView.h"

static unsigned checks;
static unsigned failures;
static const char *currentTest = "";

static void check(int ok, const char *expression, int line)
{
	checks++;
	if (!ok) {
		failures++;
		printf("  FAIL %s: %s (line %d)\n", currentTest, expression, line);
	}
}

#define CHECK(cond) check(cond, #cond, __LINE__)

typedef struct {
	int x0, x1, y0, y1;			/* cell: the rectangle which the glyphs write, x0 is the left of the label, y0 and y1 the first and the last row */
	int ix0, ix1, iy0, iy1;		/* ink: pixels which are not 0 */
	int ink;
} Box;

static Box measure(const tFont *f, int xleft, int ytop, const char *text)
{
	Box b = {xleft, xleft - 1, ytop + 1, ytop + f->height, 9999, -1, 9999, -1, 0};
	int xd = 0;

	for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
		const tChar *c = NULL;

		if (*p == ' ') {
			xd += f->spacesize;
			continue;
		}
		for (uint32_t i = 0; i < f->length; i++) {
			if (f->chars[i].code == *p) {
				c = &f->chars[i];
				break;
			}
		}
		if (!c) {
			printf("missing glyph %c\n", *p);
			exit(1);
		}
		int w = c->image->width;
		int h = c->image->height;
		const uint8_t *d = c->image->data;

		for (int i = 0; i < w; i++) {
			if (d[0] == 0x01) {
				d++;
				continue;
			}
			for (int k = 0; k < h; k++) {
				if (d[k]) {
					int x = xleft + xd + i;
					int y = ytop + h - k;

					if (x < b.ix0) b.ix0 = x;
					if (x > b.ix1) b.ix1 = x;
					if (y < b.iy0) b.iy0 = y;
					if (y > b.iy1) b.iy1 = y;
					b.ink = 1;
				}
			}
			d += h;
		}
		xd += w;
	}
	b.x1 = xleft + xd - 1;
	return b;
}

static int overlap(const Box *a, const Box *b)
{
	return a->x0 <= b->x1 && b->x0 <= a->x1 && a->y0 <= b->y1 && b->y0 <= a->y1;
}

/* the cell of a which is drawn later writes over the ink of b which was drawn before */
static int overwrites_ink(const Box *a, const Box *b)
{
	return b->ink && a->x0 <= b->ix1 && b->ix0 <= a->x1 && a->y0 <= b->iy1 && b->iy0 <= a->y1;
}

/* ---- the elements of the page which are there already, at the places of t7_refresh_surface_debugmode() and t7_showBnoProbe(), with the longest text which they can show ---- */

typedef struct {
	const char *name;
	Box box;
	int exclusive;		/* only drawn when the new guess and legend are not (the BNO08x sent no packet), so they may use the same place */
} Element;

static Element elements[40];
static unsigned numElements;

static void add(const char *name, const tFont *f, int x, int y, const char *text, int exclusive)
{
	Element *e = &elements[numElements++];

	e->name = name;
	e->box = measure(f, x, y, text);
	e->exclusive = exclusive;
}

static void add_rect(const char *name, int x0, int x1, int y0, int y1, int exclusive)
{
	Element *e = &elements[numElements++];

	e->name = name;
	e->box.x0 = e->box.ix0 = x0;
	e->box.x1 = e->box.ix1 = x1;
	e->box.y0 = e->box.iy0 = y0;
	e->box.y1 = e->box.iy1 = y1;
	e->box.ink = 1;
	e->exclusive = exclusive;
}

static void build_elements(void)
{
	numElements = 0;
	add_rect("logo (image 230 x 77)", 400, 400 + ImgOSTC.width - 1, 1, ImgOSTC.height, 0);
	add_rect("lost frames, right aligned", 600, 799, 1, 56, 0);				/* "\002%i" in the window 600 to 800 at y 0, FontT48 */
	add("old (connection lost)", &FontT42, 500, 0, "old", 0);
	add("check code (lost)", &FontT48, 500, 45, "FF FF FF FF", 0);
	add_rect("lost count, right aligned", 600, 799, 46, 101, 0);			/* "\002%ld" in the window 600 to 800 at y 45, FontT48 */
	add("RTE label", &FontT42, 320, 100, "RTE", 0);
	add("RTE value", &FontT48, 320, 145, "255.255", 0);
	add("Battery label", &FontT42, 500, 100, "Battery", 0);
	add("Battery V", &FontT48, 500, 145, "9.9999 V", 0);
	add("Battery %", &FontT48, 500, 200, "100.0 %", 0);
	add("Battery icon", &Batt24, 660, 200, "4", 0);
	add("Light label", &FontT42, 401, 310, "Light", 0);
	add("Light value", &FontT48, 401, 355, "# 65535 (4294967295)", 0);
	add("stable", &FontT48, 500, 400, "unstable", 0);
	add("date", &FontT48, 0, 420, "03-12-2026  21:50:22  Dives: 1234", 0);
	add("custom text (60 characters)", &FontT24, 0, 420, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", 0);
	add("ambient pressure label", &FontT42, 0, 0, "Ambient Pressure", 0);
	add("ambient pressure", &FontT48, 0, 45, "1013 mbar", 0);
	add("temperature label", &FontT42, 0, 100, "Temperature", 0);
	add("temperature", &FontT48, 0, 145, "-12.34 C", 0);
	add("heading label", &FontT42, 0, 200, "Heading Roll Pitch", 0);
	add("heading", &FontT48, 0, 255, "359 359 359", 0);
	add("surface pressure label", &FontT42, 0, 310, "Surface Pressure", 0);
	add("surface pressure", &FontT48, 0, 355, "1013 mbar", 0);
	/* the BNO08x probe */
	add("BNO F (raw packet)", &FontT24, 400, 247, "F DDDDDDDD DDDDDDDDDDDDDDDD", 1);
	add("BNO L (raw packet)", &FontT24, 400, 275, "L DDDDDDDD DDDDDDDDDDDDDDDD", 1);
	add("BNO result", &FontT24, 500, 303, "BNO 4A product ID 255.255", 0);
	add("BNO detail", &FontT24, 500, 331, "PN FFFFFFFF B 4294967295", 0);
}

static void print_box(const char *name, const Box *b)
{
	printf("  %-30s cell x %3d..%3d y %3d..%3d   ink x %3d..%3d y %3d..%3d\n", name, b->x0, b->x1, b->y0, b->y1, b->ix0, b->ix1, b->iy0, b->iy1);
}

/* ---- helpers to build an info ---- */

static SBnoProbeInfo make_info(uint8_t state, uint8_t probed, const uint8_t *addresses, unsigned n)
{
	SBnoProbeInfo info;

	memset(&info, 0, sizeof(info));
	info.recordsSeen = (uint16_t)(1u | BNO_SCAN_RECORDS_SEEN);
	info.scanState = state;
	info.scanProbed = probed;
	info.scanFaultAddress = 0x5C;
	for (unsigned i = 0; i < n; i++)
		BnoScan_SetBit(info.scanBitmap, addresses[i]);
	info.scanCount = (uint8_t)n;
	return info;
}

static const uint8_t knownSet[] = {0x19, 0x1C, 0x1E, 0x4A, 0x4B, 0x64, 0x68, 0x76, 0x77};

/* ---- tests ---- */

static void t_text(void)
{
	char text[BNO_VIEW_TEXT_SIZE];
	char lines[BNO_VIEW_LIST_LINES][BNO_VIEW_TEXT_SIZE];
	uint8_t unknown[BNO_VIEW_LIST_LINES];
	SBnoProbeInfo info;
	static const uint8_t typical[] = {0x19, 0x1E, 0x64, 0x76};
	static const uint8_t withUnknown[] = {0x19, 0x1E, 0x5C, 0x64, 0x76, 0x6D};
	static const uint8_t manyUnknown[] = {0x09, 0x0A, 0x0B, 0x0D, 0x0F, 0x10, 0x11, 0x12, 0x13};
	uint8_t all[BNO_SCAN_ADDR_CNT];

	currentTest = "texts";
	printf("texts\n");

	info = make_info(BNO_SCAN_DONE, 112, typical, 4);
	CHECK(BnoView_ListLines(&info, lines, unknown) == 2);
	CHECK(strcmp(lines[0], "19 1E 64") == 0 && strcmp(lines[1], "76") == 0);
	CHECK(!unknown[0] && !unknown[1]);
	CHECK(!BnoView_StateText(&info, text) && strcmp(text, "done 4") == 0);
	CHECK(BnoView_GuessText(&info, text) && strcmp(text, "guess: 19 acc 1E mag 64 gau 76 prs") == 0);

	info = make_info(BNO_SCAN_DONE, 112, withUnknown, 6);
	CHECK(BnoView_ListLines(&info, lines, unknown) == 3);
	CHECK(strcmp(lines[0], "?5C ?6D") == 0 && unknown[0] == 1);		/* not in the table: shown first, with a "?" */
	CHECK(strcmp(lines[1], "19 1E 64") == 0 && unknown[1] == 0);
	CHECK(strcmp(lines[2], "76") == 0);
	CHECK(BnoView_GuessText(&info, text) && strcmp(text, "guess: 19 acc 1E mag 64 gau 76 prs") == 0);	/* the unknown ones are not guessed */

	info = make_info(BNO_SCAN_DONE, 112, knownSet, 9);
	CHECK(BnoView_ListLines(&info, lines, unknown) == 3);
	CHECK(strcmp(lines[0], "19 1C 1E") == 0 && strcmp(lines[1], "4A 4B 64") == 0 && strcmp(lines[2], "68 76 77") == 0);
	CHECK(BnoView_GuessText(&info, text) && strcmp(text, "guess: 19 acc 1C acc 1E mag +") == 0);

	info = make_info(BNO_SCAN_DONE, 112, manyUnknown, 9);
	CHECK(BnoView_ListLines(&info, lines, unknown) == 4);				/* 5 lines would be needed: 3 lines and "+3" */
	CHECK(strcmp(lines[0], "?09 ?0A") == 0 && strcmp(lines[1], "?0B ?0D") == 0 && strcmp(lines[2], "?0F ?10") == 0 && strcmp(lines[3], "+3") == 0);
	CHECK(unknown[0] && unknown[1] && unknown[2] && !unknown[3]);
	CHECK(!BnoView_GuessText(&info, text));

	for (unsigned i = 0; i < BNO_SCAN_ADDR_CNT; i++)
		all[i] = (uint8_t)(BNO_SCAN_FIRST_ADDR + i);
	info = make_info(BNO_SCAN_DONE, 112, all, BNO_SCAN_ADDR_CNT);
	CHECK(BnoView_ListLines(&info, lines, unknown) == 4);
	CHECK(strcmp(lines[3], "+106") == 0);								/* everything answers: 6 of the 112 are shown */

	info = make_info(BNO_SCAN_DONE, 112, typical, 4);
	info.recordsSeen &= (uint16_t)~(1u << BNO_REC_SCAN_B);				/* a record of the bitmap is missing: no list, no guess */
	CHECK(BnoView_ListLines(&info, lines, unknown) == 0);
	CHECK(!BnoView_GuessText(&info, text));

	info = make_info(BNO_SCAN_NONE, 0, typical, 0);
	CHECK(BnoView_ListLines(&info, lines, unknown) == 0);
	CHECK(!BnoView_StateText(&info, text) && strcmp(text, "scan -") == 0);
	info = make_info(BNO_SCAN_RUNNING, 56, typical, 2);
	CHECK(!BnoView_StateText(&info, text) && strcmp(text, "scan 50%") == 0);
	info = make_info(BNO_SCAN_ABORTED, 77, typical, 2);
	CHECK(!BnoView_StateText(&info, text) && strcmp(text, "abort 2") == 0);
	info = make_info(BNO_SCAN_BUS_FAULT, 20, typical, 1);
	CHECK(BnoView_StateText(&info, text) == 1 && strcmp(text, "FAULT 5C") == 0);
	info = make_info(9, 0, typical, 0);
	CHECK(!BnoView_StateText(&info, text) && strcmp(text, "scan ?") == 0);
}

static unsigned long long rng = 12345;

static unsigned next_random(void)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33);
}

static void t_layout(void)
{
	char text[BNO_VIEW_TEXT_SIZE];
	char lines[BNO_VIEW_LIST_LINES][BNO_VIEW_TEXT_SIZE];
	uint8_t unknown[BNO_VIEW_LIST_LINES];
	SBnoProbeInfo info;
	Box measured;
	int stateRight = 0, listRight = 0, guessRight = 0, legendRight;
	int widest = 0;
	Box strip[BNO_VIEW_LIST_LINES + 1];
	Box guess, legend;
	unsigned scenarios = 0;

	currentTest = "layout";
	printf("layout, measured with the fonts of the firmware\n");
	build_elements();

	/* the text of the state line, for every state (and one which does not exist) and every value of the count and the progress (0 to 112) and of the fault address (0x08 to 0x77) */
	for (unsigned state = 0; state <= 9; state++) {
		for (unsigned value = 0; value <= BNO_SCAN_ADDR_CNT; value++) {
			info = make_info((uint8_t)state, (uint8_t)value, NULL, 0);
			info.scanCount = (uint8_t)value;
			info.scanFaultAddress = (uint8_t)(BNO_SCAN_FIRST_ADDR + value % BNO_SCAN_ADDR_CNT);
			BnoView_StateText(&info, text);
			measured = measure(&FontT24, BNO_VIEW_STRIP_X, BNO_VIEW_STRIP_Y, text);
			if (measured.ix1 > stateRight)
				stateRight = measured.ix1;
			CHECK(measured.x1 <= BNO_VIEW_RIGHT);
		}
	}

	/* the guess for every combination of the known addresses, and the list and the guess for random bitmaps with every kind of address */
	for (unsigned subset = 0; subset < 1u << sizeof(knownSet); subset++) {
		uint8_t set[sizeof(knownSet)];
		unsigned n = 0;

		for (unsigned i = 0; i < sizeof(knownSet); i++)
			if (subset >> i & 1u)
				set[n++] = knownSet[i];
		info = make_info(BNO_SCAN_DONE, 112, set, n);
		BnoView_GuessText(&info, text);
		measured = measure(&FontT24, BNO_VIEW_WIDE_X, BNO_VIEW_GUESS_Y, text);
		if (measured.ix1 > guessRight)
			guessRight = measured.ix1;
		CHECK(measured.x1 <= BNO_VIEW_RIGHT);
		scenarios++;
	}
	for (unsigned round = 0; round < 6000; round++) {
		uint8_t set[BNO_SCAN_ADDR_CNT];
		unsigned n = 0;
		unsigned density = 1 + next_random() % 40;
		unsigned count;

		for (unsigned i = 0; i < BNO_SCAN_ADDR_CNT; i++)
			if (next_random() % 100 < density)
				set[n++] = (uint8_t)(BNO_SCAN_FIRST_ADDR + i);
		info = make_info(BNO_SCAN_DONE, 112, set, n);
		count = BnoView_ListLines(&info, lines, unknown);
		CHECK(count <= BNO_VIEW_LIST_LINES);
		for (unsigned i = 0; i < count; i++) {
			measured = measure(&FontT24, BNO_VIEW_STRIP_X, BNO_VIEW_STRIP_Y + (int)(i + 1) * BNO_VIEW_LINE_PITCH, lines[i]);
			if (measured.ix1 > listRight)
				listRight = measured.ix1;
			CHECK(measured.x1 <= BNO_VIEW_RIGHT);
		}
		BnoView_GuessText(&info, text);
		measured = measure(&FontT24, BNO_VIEW_WIDE_X, BNO_VIEW_GUESS_Y, text);
		CHECK(measured.x1 <= BNO_VIEW_RIGHT);
		scenarios++;
	}
	/* the widest list lines of all: the same widest address 2 times (unknown) or 3 times (known) in a line, for every address */
	for (unsigned a = BNO_SCAN_FIRST_ADDR; a <= BNO_SCAN_LAST_ADDR; a++) {
		if (BnoScan_GuessName((uint8_t)a) == 0)
			snprintf(text, sizeof(text), "?%02X ?%02X", a, a);
		else
			snprintf(text, sizeof(text), "%02X %02X %02X", a, a, a);
		measured = measure(&FontT24, BNO_VIEW_STRIP_X, 0, text);
		if (measured.x1 > widest)
			widest = measured.x1;
	}
	CHECK(widest <= BNO_VIEW_RIGHT);
	legendRight = measure(&FontT24, BNO_VIEW_WIDE_X, BNO_VIEW_LEGEND_Y, BNO_VIEW_LEGEND).x1;
	CHECK(legendRight <= BNO_VIEW_RIGHT);
	printf("  %u scenarios: the state line ends at x = %d, a list line at x = %d (at most %d), the guess line at x = %d, the legend at x = %d, the screen at x = %d\n", scenarios,
	       stateRight, listRight, widest, guessRight, legendRight, BNO_VIEW_RIGHT);

	/* the places: every line of the strip, the guess and the legend, against every element of the page */
	for (unsigned i = 0; i <= BNO_VIEW_LIST_LINES; i++)
		strip[i] = measure(&FontT24, BNO_VIEW_STRIP_X, BNO_VIEW_STRIP_Y + (int)i * BNO_VIEW_LINE_PITCH, "DD DD DD");
	guess = measure(&FontT24, BNO_VIEW_WIDE_X, BNO_VIEW_GUESS_Y, "guess: 1C acc 1E mag 4A bno 4B bno");		/* the widest of the guess lines (all subsets are measured above) */
	legend = measure(&FontT24, BNO_VIEW_WIDE_X, BNO_VIEW_LEGEND_Y, BNO_VIEW_LEGEND);

	printf("  new elements (the longest text, the cell is what the glyphs write):\n");
	for (unsigned i = 0; i <= BNO_VIEW_LIST_LINES; i++) {
		char name[40];

		snprintf(name, sizeof(name), i == 0 ? "scan state" : "scan list line %u", i);
		print_box(name, &strip[i]);
		CHECK(strip[i].x0 >= 0 && strip[i].x1 <= BNO_VIEW_RIGHT && strip[i].y1 <= 479);
		for (unsigned e = 0; e < numElements; e++)
			CHECK(!overlap(&strip[i], &elements[e].box));
		if (i)
			CHECK(!overlap(&strip[i], &strip[i - 1]));
	}
	print_box("scan guess", &guess);
	print_box("scan legend", &legend);
	CHECK(guess.x1 <= BNO_VIEW_RIGHT && legend.x1 <= BNO_VIEW_RIGHT);
	CHECK(!overlap(&guess, &legend));
	/* the guess and the legend are drawn after all of these. The lines of the raw packets of the BNO08x are not drawn when they are. The existing elements have blank rows at the bottom
	 * of their cell, which is why the cells of the existing page overlap already (the first line of the probe with the cell of the battery in percent) and the ink is what counts */
	for (unsigned e = 0; e < numElements; e++) {
		CHECK(!overwrites_ink(&legend, &elements[e].box) || elements[e].exclusive);
		CHECK(!overwrites_ink(&guess, &elements[e].box) || elements[e].exclusive);
	}
	for (unsigned i = 0; i <= BNO_VIEW_LIST_LINES; i++) {
		CHECK(!overlap(&guess, &strip[i]));
		CHECK(!overlap(&legend, &strip[i]));
	}

	printf("  elements which were there (the longest text which they can show):\n");
	for (unsigned e = 0; e < numElements; e++)
		print_box(elements[e].name, &elements[e].box);

	printf("  strip: x %d..%d, y %d..%d (cells), the ink of its lowest line ends at y = %d, the cell of the first line of the BNO08x probe starts at y = 248\n", BNO_VIEW_STRIP_X,
	       BNO_VIEW_RIGHT, strip[0].y0, strip[BNO_VIEW_LIST_LINES].y1, strip[BNO_VIEW_LIST_LINES].iy1);
	CHECK(strip[BNO_VIEW_LIST_LINES].y1 < 248);
}

/* the conditions of the drawing in t7.c are the ones which keep the guess and the legend apart from the raw packets of the BNO08x */
static void t_source(void)
{
	static char text[600000];
	FILE *f = fopen("../../Discovery/Src/t7.c", "rb");
	size_t n;

	currentTest = "t7.c";
	printf("t7.c: the guess and the legend are drawn only where the raw packets of the BNO08x are not\n");
	CHECK(f != NULL);
	if (!f)
		return;
	n = fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	text[n] = 0;
	CHECK(strstr(text, "if (info->firstKind != BNO_KIND_NONE)\n        t7_showBnoRaw('F'") != NULL);
	CHECK(strstr(text, "if (info->lastRead)\n        t7_showBnoRaw('L'") != NULL);
	CHECK(strstr(text, "if (info->firstKind == BNO_KIND_NONE && info->lastRead == 0) {\n        if (BnoView_GuessText") != NULL);
	CHECK(strstr(text, "BNO_VIEW_GUESS_Y") != NULL && strstr(text, "BNO_VIEW_LEGEND_Y") != NULL);
	CHECK(strstr(text, "#define T7_BNO_Y_FIRST		247") != NULL && strstr(text, "#define T7_BNO_Y_LAST		275") != NULL);
	CHECK(BNO_VIEW_GUESS_Y == 247 && BNO_VIEW_LEGEND_Y == 275);
}

int main(void)
{
	t_text();
	t_layout();
	t_source();

	printf("\n%u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
