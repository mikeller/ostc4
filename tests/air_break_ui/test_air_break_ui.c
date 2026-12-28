/*
 * Host test of the air break texts of the dive screen (Discovery/Src/t7.c).
 *
 * - The five text tokens TXT3BYTE_AirBreak* exist in all five languages and
 *   resolve like the display routine resolves a 3 byte text: the first entry
 *   of text_array2 with that code (below TXT2BYTE_START) is the one drawn.
 * - The labels of the bottom left field (FontT24) and the quick action prompts
 *   (FontT48) fit their fields in every language, with the glyph widths of the
 *   real fonts (Discovery/Inc/Fonts), in the normal and the flipped layout.
 *
 * - The same for the big font dive screen (Discovery/Src/t3.c): the quick action
 *   prompt in the right half (t3r1 / tXr1, FontT42) and the labels that replace
 *   the "Gaslist" heading of the gas list (t3c1 / tXc1, FontT42).
 *
 * The field geometry below repeats the one of t7_init() in t7.c and t3_init()
 * in t3.c: keep them in step when the layout changes.
 *
 * Usage:
 *   test_air_break_ui    run the checks (exit status 1 on failure)
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* the texts and the fonts are compiled into this test */
#include "text_multilanguage.c"
#include "Fonts/font_T24.h"
#include "Fonts/font_T42.h"
#include "Fonts/font_T48_plus.h"

static unsigned checks = 0;
static unsigned failures = 0;

#define CHECK(cond, ...) \
	do { \
		checks++; \
		if(!(cond)) \
		{ \
			failures++; \
			printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while(0)

/* Field geometry of t7_init(), x [px] --------------------------------------------------*/

#define CUSTOMBOX_LINE_LEFT		(250)
#define CUSTOMBOX_LINE_RIGHT	(549)
#define CUSTOMBOX_INSIDE_OFFSET	(2)

#define T7C1_NORMAL_WIDTH		((CUSTOMBOX_LINE_RIGHT - CUSTOMBOX_INSIDE_OFFSET - (52 + 52) - 18) - (CUSTOMBOX_LINE_LEFT + CUSTOMBOX_INSIDE_OFFSET))
#define T7C1_FLIPPED_WIDTH		((CUSTOMBOX_LINE_RIGHT - CUSTOMBOX_INSIDE_OFFSET) - (CUSTOMBOX_LINE_LEFT + CUSTOMBOX_INSIDE_OFFSET + (18 * 3) + 9 + 52 + 18))
#define T7C2_WIDTH				((CUSTOMBOX_LINE_RIGHT - CUSTOMBOX_INSIDE_OFFSET) - (CUSTOMBOX_LINE_LEFT + CUSTOMBOX_INSIDE_OFFSET))

/* Field geometry of t3_init(), x [px]. The width of a window is WindowX1 - WindowX0, as for t7 above. ------*/

#define T3_SEPARATION_LEFT_RIGHT	(399)		/* BigFontSeperationLeftRight */
#define T3R1_NORMAL_WIDTH			(799 - (T3_SEPARATION_LEFT_RIGHT + 5))
#define T3R1_FLIPPED_WIDTH			((T3_SEPARATION_LEFT_RIGHT - 5) - 0)
/* t3c1 spans the display (WindowX0 = 0, WindowX1 = 799) in both layouts. The heading of the gas list is written
 * on its own line: '\f' aligns it to the top of the window (Y1 - font height), the gas entries are on the two
 * lines below it (line 0 and 1 of t3c1, WindowLineSpacing 89), so nothing else shares the line to the right of it. */
#define T3C1_WIDTH					(799 - 0)

/* Text ----------------------------------------------------------------------------------*/

static const uint8_t tokens[] =
{
	TXT3BYTE_AirBreak, TXT3BYTE_AirBreakRun, TXT3BYTE_AirBreakEnd, TXT3BYTE_AirBreakShort, TXT3BYTE_AirBreakEndShort
};

/* The lookup of GFX_write_substring() for a 3 byte text. Returns the entry or NULL. */
static const tText *lookup3(uint8_t code, unsigned *matches)
{
	const tText *found = NULL;
	uint16_t j;

	*matches = 0;
	for(j = 0; j < text_array2_count; j++)
	{
		if(((uint8_t)text_array2[j].code == code) && (code < (uint8_t)TXT2BYTE_START))
		{
			if(found == NULL)
			{
				found = &text_array2[j];
			}
			(*matches)++;
		}
	}
	return found;
}

/* The text of a 2 byte code (above TXT2BYTE_START) of a language, with the same fallback to English. */
static const char *textOf2(uint8_t code, unsigned language)
{
	uint16_t j;

	for(j = 0; j < text_array2_count; j++)
	{
		if((uint8_t)text_array2[j].code == code)
		{
			const uint8_t *s = text_array2[j].text[language];

			if((s == NULL) || (s[0] == 0))
			{
				s = text_array2[j].text[0];
			}
			return (const char *)s;
		}
	}
	return "";
}

/* The text as drawn: an empty text of a language falls back to English. */
static const char *textOf(uint8_t code, unsigned language)
{
	unsigned matches;
	const tText *t = lookup3(code, &matches);
	const uint8_t *s;

	if(t == NULL)
	{
		return "";
	}
	s = t->text[language];
	if((s == NULL) || (s[0] == 0))
	{
		s = t->text[0];
	}
	return (const char *)s;
}

/* Glyph widths ---------------------------------------------------------------------------*/

/* Width of the text in the font; a character without glyph counts as a failure. */
static unsigned textWidth(const tFont *font, const char *text)
{
	unsigned width = 0;

	for(; *text; text++)
	{
		bool found = false;
		uint32_t i;

		for(i = 0; i < font->length; i++)
		{
			if(font->chars[i].code == (unsigned char)*text)
			{
				width += font->chars[i].image->width;
				found = true;
				break;
			}
		}
		CHECK(found, "no glyph for 0x%02x", (unsigned char)*text);
	}
	return width;
}

/* Texts ----------------------------------------------------------------------------------*/

static void testTokens(void)
{
	unsigned i;
	unsigned l;
	unsigned matches;

	for(i = 0; i < sizeof(tokens); i++)
	{
		unsigned k;

		CHECK((tokens[i] > 0) && (tokens[i] < (uint8_t)TXT2BYTE_START), "token %u: code %u is a 3 byte code", i, tokens[i]);
		CHECK(tokens[i] != 16, "token %u: not the colour code that Gfx_colorsscheme_mod() rewrites", i);
		CHECK(lookup3(tokens[i], &matches) != NULL, "token %u: in text_array2", i);
		CHECK(matches == 1, "token %u: code %u is unique: %u entries", i, tokens[i], matches);
		for(k = i + 1; k < sizeof(tokens); k++)
		{
			CHECK(tokens[i] != tokens[k], "tokens %u and %u differ", i, k);
		}
		/* all five languages are filled: no fallback to English */
		for(l = 0; l < NUMBER_OF_LANGUAGES; l++)
		{
			const tText *t = lookup3(tokens[i], &matches);
			const uint8_t *s = (t != NULL) ? t->text[l] : NULL;

			CHECK((s != NULL) && (s[0] != 0), "token %u, language %u: text present", i, l);
		}
	}

	/* the English text and two translations, as agreed */
	CHECK(strcmp(textOf(TXT3BYTE_AirBreak, LANGUAGE_English), "Air break") == 0, "EN label");
	CHECK(strcmp(textOf(TXT3BYTE_AirBreak, LANGUAGE_German), "Luftpause") == 0, "DE label");
	CHECK(strcmp(textOf(TXT3BYTE_AirBreakEnd, LANGUAGE_Italian), "Fine pausa") == 0, "IT end label");
	CHECK(strcmp(textOf(TXT3BYTE_AirBreakShort, LANGUAGE_English), "Brk") == 0, "EN prompt prefix");
	CHECK(strcmp(textOf(TXT3BYTE_AirBreakEndShort, LANGUAGE_English), "End") == 0, "EN back prompt prefix");

	/* every 3 byte code of the table is unique (the first match is the one drawn) */
	{
		uint16_t j;

		for(j = 0; j < text_array2_count; j++)
		{
			if((uint8_t)text_array2[j].code < (uint8_t)TXT2BYTE_START)
			{
				lookup3((uint8_t)text_array2[j].code, &matches);
				CHECK(matches == 1, "3 byte code %u occurs %u times", (unsigned)text_array2[j].code, matches);
			}
		}
	}
}

/* Fit -----------------------------------------------------------------------------------*/

static void testLabelFit(void)
{
	unsigned l;
	unsigned maxWidth = 0;
	const unsigned fieldMin = (T7C1_NORMAL_WIDTH < T7C1_FLIPPED_WIDTH) ? T7C1_NORMAL_WIDTH : T7C1_FLIPPED_WIDTH;

	CHECK(T7C1_NORMAL_WIDTH == 173 && T7C1_FLIPPED_WIDTH == 162, "field widths: %d %d", T7C1_NORMAL_WIDTH, T7C1_FLIPPED_WIDTH);

	for(l = 0; l < NUMBER_OF_LANGUAGES; l++)
	{
		char text[64];
		unsigned w;

		w = textWidth(&FontT24, textOf(TXT3BYTE_AirBreak, l));
		CHECK(w <= fieldMin, "language %u: label 'break due' %u px > %u", l, w, fieldMin);
		if(w > maxWidth) maxWidth = w;

		w = textWidth(&FontT24, textOf(TXT3BYTE_AirBreakEnd, l));
		CHECK(w <= fieldMin, "language %u: label 'back due' %u px > %u", l, w, fieldMin);
		if(w > maxWidth) maxWidth = w;

		/* longest countdown: the digits are all as wide, so "00:00" is the worst case; 15 min is the longest break */
		snprintf(text, sizeof(text), "%s 00:00", textOf(TXT3BYTE_AirBreakRun, l));
		w = textWidth(&FontT24, text);
		CHECK(w <= fieldMin, "language %u: label 'on break' %u px > %u", l, w, fieldMin);
		if(w > maxWidth) maxWidth = w;
	}
	printf("air break labels: widest %u px (FontT24) in a field of %u px (normal) / %u px (flipped)\n", maxWidth, T7C1_NORMAL_WIDTH, T7C1_FLIPPED_WIDTH);
}

static void testPromptFit(void)
{
	/* what tHome_gas_writer() writes, longest first; digits are all as wide, so 0 stands for any digit */
	static const char *gases[] = { "Oxy", "Air", "NX00", "HX00", "00/00" };
	static const unsigned char prefixTokens[] = { TXT3BYTE_AirBreakShort, TXT3BYTE_AirBreakEndShort };
	unsigned l;
	unsigned maxWidth = 0;
	unsigned digit;

	for(digit = 0; digit < 10; digit++)
	{
		char d[2] = { (char)('0' + digit), 0 };
		CHECK(textWidth(&FontT48, d) == textWidth(&FontT48, "0"), "digit %u as wide as 0", digit);
		CHECK(textWidth(&FontT24, d) == textWidth(&FontT24, "0"), "digit %u as wide as 0 (FontT24)", digit);
	}

	for(l = 0; l < NUMBER_OF_LANGUAGES; l++)
	{
		unsigned p;
		unsigned g;

		for(p = 0; p < sizeof(prefixTokens); p++)
		{
			char text[64];
			unsigned w;

			for(g = 0; g < sizeof(gases) / sizeof(gases[0]); g++)
			{
				snprintf(text, sizeof(text), " %s %s? ", textOf(prefixTokens[p], l), gases[g]);
				w = textWidth(&FontT48, text);
				CHECK(w <= T7C2_WIDTH, "language %u: prompt '%s' %u px > %u", l, text, w, T7C2_WIDTH);
				if(w > maxWidth) maxWidth = w;
			}
			/* loop: the setpoint short text is "SP", the value "0.00" */
			snprintf(text, sizeof(text), " %s SP0.00? ", textOf(prefixTokens[p], l));
			w = textWidth(&FontT48, text);
			CHECK(w <= T7C2_WIDTH, "language %u: prompt '%s' %u px > %u", l, text, w, T7C2_WIDTH);
			if(w > maxWidth) maxWidth = w;
		}
	}
	printf("air break prompts: widest %u px (FontT48) in a field of %u px\n", maxWidth, T7C2_WIDTH);
}

/* t3: quick action prompt in tXr1 (FontT42). The text is the one of tHome_airBreakPrompt(), which is shared with t7. */
static void testT3PromptFit(void)
{
	static const char *gases[] = { "Oxy", "Air", "NX00", "HX00", "00/00" };
	static const unsigned char prefixTokens[] = { TXT3BYTE_AirBreakShort, TXT3BYTE_AirBreakEndShort };
	const unsigned fieldMin = (T3R1_NORMAL_WIDTH < T3R1_FLIPPED_WIDTH) ? T3R1_NORMAL_WIDTH : T3R1_FLIPPED_WIDTH;
	unsigned l;
	unsigned maxWidth = 0;
	unsigned digit;

	CHECK(T3R1_NORMAL_WIDTH == 395 && T3R1_FLIPPED_WIDTH == 394, "t3r1 widths: %d %d", T3R1_NORMAL_WIDTH, T3R1_FLIPPED_WIDTH);

	for(digit = 0; digit < 10; digit++)
	{
		char d[2] = { (char)('0' + digit), 0 };
		CHECK(textWidth(&FontT42, d) == textWidth(&FontT42, "0"), "digit %u as wide as 0 (FontT42)", digit);
	}
	CHECK(textWidth(&FontT42, ":") <= textWidth(&FontT42, "0"), "':' not wider than a digit (FontT42)");

	for(l = 0; l < NUMBER_OF_LANGUAGES; l++)
	{
		unsigned p;
		unsigned g;

		for(p = 0; p < sizeof(prefixTokens); p++)
		{
			char text[64];
			unsigned w;

			for(g = 0; g < sizeof(gases) / sizeof(gases[0]); g++)
			{
				snprintf(text, sizeof(text), " %s %s? ", textOf(prefixTokens[p], l), gases[g]);
				w = textWidth(&FontT42, text);
				CHECK(w <= fieldMin, "language %u: t3 prompt '%s' %u px > %u", l, text, w, fieldMin);
				if(w > maxWidth) maxWidth = w;
			}
			/* loop: "SP" followed by the setpoint with two decimals, "SP0.00" and "SP1.30" are as wide as any other */
			snprintf(text, sizeof(text), " %s %s0.00? ", textOf(prefixTokens[p], l), textOf2(TXT2BYTE_SetpointShort, l));
			w = textWidth(&FontT42, text);
			CHECK(w <= fieldMin, "language %u: t3 prompt '%s' %u px > %u", l, text, w, fieldMin);
			if(w > maxWidth) maxWidth = w;
		}
	}
	printf("air break t3 prompts: widest %u px (FontT42) in a field of %u px (normal) / %u px (flipped)\n", maxWidth, T3R1_NORMAL_WIDTH, T3R1_FLIPPED_WIDTH);
}

/* t3: labels that replace the gas list heading (tXc1, FontT42). */
static void testT3LabelFit(void)
{
	unsigned l;
	unsigned maxWidth = 0;
	unsigned maxHeading = 0;

	for(l = 0; l < NUMBER_OF_LANGUAGES; l++)
	{
		char text[64];
		unsigned w;

		w = textWidth(&FontT42, textOf2(TXT2BYTE_Gaslist, l));
		if(w > maxHeading) maxHeading = w;
		w = textWidth(&FontT42, textOf2(TXT2BYTE_GasDemand, l));
		if(w > maxHeading) maxHeading = w;

		w = textWidth(&FontT42, textOf(TXT3BYTE_AirBreak, l));
		CHECK(w <= T3C1_WIDTH, "language %u: t3 label 'break due' %u px > %u", l, w, T3C1_WIDTH);
		if(w > maxWidth) maxWidth = w;

		w = textWidth(&FontT42, textOf(TXT3BYTE_AirBreakEnd, l));
		CHECK(w <= T3C1_WIDTH, "language %u: t3 label 'back due' %u px > %u", l, w, T3C1_WIDTH);
		if(w > maxWidth) maxWidth = w;

		/* the digits are all as wide, 15:00 is the longest break; a space precedes the time */
		snprintf(text, sizeof(text), "%s 15:00", textOf(TXT3BYTE_AirBreakRun, l));
		w = textWidth(&FontT42, text);
		CHECK(w <= T3C1_WIDTH, "language %u: t3 label 'on break' %u px > %u", l, w, T3C1_WIDTH);
		if(w > maxWidth) maxWidth = w;
	}
	CHECK(maxWidth <= maxHeading, "t3 labels (%u px) no wider than the widest existing heading (%u px)", maxWidth, maxHeading);
	/* the heading line has nothing to its right (see above), so t3c1 is the bound; this is only context */
	printf("air break t3 labels: widest %u px (FontT42) in a field of %u px; widest existing heading %u px\n", maxWidth, T3C1_WIDTH, maxHeading);
}

int main(void)
{
	testTokens();
	testLabelFit();
	testPromptFit();
	testT3PromptFit();
	testT3LabelFit();

	printf("air break ui: %u checks, %u failures\n", checks, failures);
	return (failures == 0) ? 0 : 1;
}
