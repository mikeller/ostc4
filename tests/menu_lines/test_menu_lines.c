/*
 * Host check of the line selection of the menu pages (Discovery/Src/tMenu.c).
 *
 * disableLineOfMenu(), findValidPosition() and tM_setLinesForPage() are the
 * functions of the firmware, cut out of tMenu.c by the Makefile. Only the
 * data around them (menu memory, state ID split, page text line counting) is
 * rebuilt here.
 *
 * The page under test is the custom view options page (StMOption). Its text
 * always has MAXLINES lines, the lines behind the used ones are empty, and
 * tMCvOption_BuildDynamicContentList() marks them as not selectable.
 *
 * Exit status 1 if a check fails.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "tStructure.h"

#define MAXPAGES 12
#define MAXLINES 6

typedef struct
{
#include "members.inc"
} SMenuMemory;

static SMenuMemory menu;

static void get_idSpecificStateList(uint32_t id, SStateList *output)
{
	output->base  = (uint8_t)((id >> 28) & 0x0F);
	output->page  = (uint8_t)((id >> 24) & 0x0F);
	output->line  = (uint8_t)((id >> 16) & 0xFF);
	output->field = (uint8_t)((id >> 8) & 0xFF);
	output->mode  = (uint8_t)((id     ) & 0xFF);
}

#include "tmenu_extract.inc"

static int failures;
static int checks;

#define CHECK(cond, ...) do { checks++; if(!(cond)) { failures++; printf("FAIL line %d: %s: ", __LINE__, #cond); printf(__VA_ARGS__); printf("\n"); } } while(0)

/* The page as it is built: the text of tMCvOption_refresh() has an item or an empty line for each of the
 * MAXLINES lines, tM_build_page() counts the lines of that text, and the unused lines are disabled like in the
 * last loop of tMCvOption_BuildDynamicContentList(). nextButton: the last line is the NEXT line. */
static void buildPage(uint8_t items, int nextButton, int setLines)
{
	char text[64];
	unsigned tp = 0, i;
	uint8_t idx, lines = 1;

	memset(&menu, 0, sizeof(menu));
	menu.pagesAvailable = 1;
	for(idx = 1; idx <= MAXLINES; idx++)
	{
		if((idx <= items) || (nextButton && (idx == MAXLINES)))
		{
			text[tp++] = 'X';
		}
		text[tp++] = '\n';
		text[tp++] = '\r';
	}
	text[tp] = 0;
	for(i = 0; text[i]; i++)					/* as in tM_build_page() */
	{
		if((text[i] == '\n') && text[i + 1] && text[i + 2])
		{
			lines++;
		}
	}
	menu.pageCountNumber[PAGE_SURF_CUST_OPT] = 1;
	menu.StartAddressForPage[PAGE_SURF_CUST_OPT] = 1;
	menu.linesAvailableForPage[PAGE_SURF_CUST_OPT] = lines;
	menu.pageMemoryForNavigation = PAGE_SURF_CUST_OPT;

	for(idx = items; idx < MAXLINES; idx++)
	{
		if((idx != MAXLINES - 1) || !nextButton)
		{
			disableLineOfMenu(StMOption, (uint8_t)(idx + 1));
		}
	}
	if(setLines)
	{
		tM_setLinesForPage(StMOption, nextButton ? MAXLINES : items);
	}
}

/* pressing NEXT in the menu: nextLine() */
static uint8_t pressNext(void)
{
	uint8_t page, line;

	menu.lineMemoryForNavigationForPage[PAGE_SURF_CUST_OPT] += 1;
	findValidPosition(&page, &line);
	menu.lineMemoryForNavigationForPage[page] = line;
	return line;
}

static void testSelectableLines(void)
{
	uint8_t items;
	int nextButton, setLines;

	for(nextButton = 0; nextButton < 2; nextButton++)
	{
		for(setLines = 0; setLines < 2; setLines++)
		{
			for(items = 1; items <= (nextButton ? MAXLINES - 1 : MAXLINES); items++)
			{
				int seen[MAXLINES + 2];
				unsigned step;
				uint8_t expectedLines = nextButton ? MAXLINES : items;
				uint8_t first = 0, line, n;

				memset(seen, 0, sizeof(seen));
				buildPage(items, nextButton, setLines);
				for(step = 0; step < 3u * MAXLINES; step++)
				{
					line = pressNext();
					if(step == 0)
					{
						first = line;
					}
					CHECK((line >= 1) && (line <= MAXLINES), "items %u: line %u out of range", items, line);
					seen[line]++;
					/* every line is a used line or the NEXT line */
					CHECK((line <= items) || (nextButton && (line == MAXLINES)), "items %u next %d setLines %d: empty line %u selected", items, nextButton, setLines, line);
				}
				CHECK(first == 1, "items %u: the cursor starts at line %u", items, first);
				for(n = 1; n <= expectedLines; n++)
				{
					if((n <= items) || (nextButton && (n == MAXLINES)))
					{
						CHECK(seen[n] >= 2, "items %u next %d: line %u reached %d times", items, nextButton, n, seen[n]);	/* wraps around */
					}
				}
			}
		}
	}
}

/* The order is that of the lines, and the cursor wraps from the last used line to the first */
static void testWrap(void)
{
	uint8_t expected[] = {1, 2, 3, 1, 2, 3};
	unsigned i;

	buildPage(3, 0, 0);
	for(i = 0; i < sizeof(expected); i++)
	{
		uint8_t line = pressNext();

		CHECK(line == expected[i], "step %u: line %u instead of %u", i, line, expected[i]);
	}
	buildPage(3, 1, 0);			/* with the NEXT line */
	{
		uint8_t expectedNext[] = {1, 2, 3, 6, 1, 2, 3, 6};

		for(i = 0; i < sizeof(expectedNext); i++)
		{
			uint8_t line = pressNext();

			CHECK(line == expectedNext[i], "with NEXT, step %u: line %u instead of %u", i, line, expectedNext[i]);
		}
	}
}

/* Every line of the range can be disabled, and lines outside of it are ignored */
static void testDisableRange(void)
{
	uint8_t line;

	memset(&menu, 0, sizeof(menu));
	for(line = 1; line <= MAXLINES; line++)
	{
		disableLineOfMenu(StMOption, line);
		CHECK(menu.disableLineMask[PAGE_SURF_CUST_OPT] & (1u << line), "line %u not disabled", line);
	}
	disableLineOfMenu(StMOption, MAXLINES + 1);
	CHECK(menu.disableLineMask[PAGE_SURF_CUST_OPT] == 0x7E, "mask %02x", menu.disableLineMask[PAGE_SURF_CUST_OPT]);
}

/* A page which has no selectable line must not hang the cursor */
static void testAllDisabled(void)
{
	uint8_t page, line;

	buildPage(0, 0, 0);
	menu.lineMemoryForNavigationForPage[PAGE_SURF_CUST_OPT] = 1;
	findValidPosition(&page, &line);			/* returns at all */
	CHECK(page == PAGE_SURF_CUST_OPT, "page %u", page);
}

int main(void)
{
	testSelectableLines();
	testWrap();
	testDisableRange();
	testAllDisabled();
	printf("menu lines: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
