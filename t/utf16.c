#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "test.h"
#include "bazo/utf16/utf16.h"

/* Convert s to UTF-16 and return the units as text, as "FFFD 0041". */
static const char *units(const char *s)
{
	static char text[128];
	uint16_t w[16];
	size_t n = bazo_utf16_from_utf8(w, 16, s, strlen(s));
	size_t len = 0;
	size_t i;

	text[0] = '\0';
	for (i = 0; i < n && i < 16; i++)
		len += (size_t)snprintf(text + len, sizeof(text) - len,
					i ? " %04X" : "%04X", (unsigned)w[i]);
	return text;
}

static void from_utf8(void)
{
	check(!strcmp(units("A\xC5\xA1\xE2\x82\xAC\xF0\x9F\x98\x80"),
		      "0041 0161 20AC D83D DE00"));
	/* WTF-8: an unpaired surrogate. */
	check(!strcmp(units("\xED\xA0\x80"), "D800"));
}

static void invalid(void)
{
	/* A byte that cannot start a sequence. */
	check(!strcmp(units("\xFF"), "FFFD"));
	/* Cut by a byte that does not fit, which is then read again. */
	check(!strcmp(units("\xE2\x82" "A"), "FFFD 0041"));
	/* Cut by the end. */
	check(!strcmp(units("\xE2\x82"), "FFFD"));
	/* More bytes than needed: U+0000 in 3 bytes. */
	check(!strcmp(units("\xE0\x80\x80"), "FFFD FFFD FFFD"));
	/* Above U+10FFFF. */
	check(!strcmp(units("\xF4\x90\x80\x80"), "FFFD FFFD FFFD FFFD"));
}

static void to_utf8(void)
{
	static const uint16_t text[] = { 'A', 0x161, 0x20AC, 0xD83D, 0xDE00 };
	/* Unpaired: a low one alone, a high one before 'A' and at the end. */
	static const uint16_t lone[] = { 0xDC00, 0xD800, 'A', 0xD800 };
	char d[16];

	check(bazo_utf16_to_utf8(d, sizeof(d), text, 5) == 10 &&
	      !memcmp(d, "A\xC5\xA1\xE2\x82\xAC\xF0\x9F\x98\x80", 10));
	check(bazo_utf16_to_utf8(d, sizeof(d), lone, 4) == 10 &&
	      !memcmp(d, "\xED\xB0\x80\xED\xA0\x80" "A\xED\xA0\x80", 10));
}

static void size(void)
{
	static const uint16_t pair[] = { 0xD83D, 0xDE00 };
	uint16_t w[2] = { 0, 0x1234 };
	char d[4] = { 'x', 'x', 'x', 'x' };

	/* Without a buffer: the size of the result. */
	check(bazo_utf16_from_utf8(NULL, 0, "\xF0\x9F\x98\x80", 4) == 2);
	check(bazo_utf16_to_utf8(NULL, 0, pair, 2) == 4);
	/* A buffer that is too small: nothing is written after its end. */
	check(bazo_utf16_from_utf8(w, 1, "ab", 2) == 2 && w[1] == 0x1234);
	check(bazo_utf16_from_utf8(w, 1, "\xF0\x9F\x98\x80", 4) == 2 &&
	      w[1] == 0x1234);
	check(bazo_utf16_to_utf8(d, 3, pair, 2) == 4 && d[3] == 'x');
}

void test_utf16(void)
{
	test("utf16/from_utf8", from_utf8);
	test("utf16/invalid", invalid);
	test("utf16/to_utf8", to_utf8);
	test("utf16/size", size);
}
