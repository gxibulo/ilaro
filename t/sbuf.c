#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"
#include "test.h"

static void add(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_sbuf_addstr(&sb, "ab"));
	check(!bazo_sbuf_addch(&sb, 'c'));
	check(!bazo_sbuf_add(&sb, "d\0e", 3));
	/* The 0 byte inside, and the 0 byte after the end. */
	check(sb.len == 6 && !memcmp(sb.buf, "abcd\0e", 7));
	bazo_sbuf_release(&sb);
	check(sb.buf == bazo_sbuf_empty && sb.len == 0 && sb.alloc == 0);
}

static void addf(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_sbuf_addf(&sb, "%s=%d", "x", 42));
	check(!bazo_sbuf_addf(&sb, ", %s", "\xc5\xa1"));
	check(sb.len == 8 && !strcmp(sb.buf, "x=42, \xc5\xa1"));
	bazo_sbuf_release(&sb);
}

static void addf_room(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t len;
	int room;

	check(!bazo_sbuf_addstr(&sb, "abc"));
	len = sb.len;
	room = (int)(sb.alloc - sb.len - 1);

	/* One byte more than the room needs memory, which runs out. */
	test_fail_alloc(1);
	check(bazo_sbuf_addf(&sb, "%*s", room + 1, "") == BAZO_ENOMEM);
	check(sb.len == len && !strcmp(sb.buf, "abc"));

	/* Text that just fits needs no memory, so the call does not fail. */
	test_fail_alloc(1);
	check(!bazo_sbuf_addf(&sb, "%*s", room, ""));
	check(sb.len == len + (size_t)room && !sb.buf[sb.len]);
	bazo_sbuf_release(&sb);
}

static void setlen(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	bazo_sbuf_setlen(&sb, 0);
	check(sb.buf == bazo_sbuf_empty && sb.len == 0 && sb.alloc == 0);
	check(!bazo_sbuf_addstr(&sb, "abcdef"));
	bazo_sbuf_setlen(&sb, 3);
	check(sb.len == 3 && !strcmp(sb.buf, "abc"));
	bazo_sbuf_release(&sb);
}

static void detach(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	char *s;

	/* An empty buffer gives new memory with an empty string. */
	s = bazo_sbuf_detach(&sb);
	check(s && s != bazo_sbuf_empty && !s[0]);
	free(s);

	check(!bazo_sbuf_addstr(&sb, "abc"));
	s = bazo_sbuf_detach(&sb);
	check(s && !strcmp(s, "abc"));
	check(sb.buf == bazo_sbuf_empty && sb.len == 0 && sb.alloc == 0);
	free(s);
}

static void nomem(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* The first allocation fails, and the buffer stays empty. */
	test_fail_alloc(1);
	check(bazo_sbuf_addstr(&sb, "abc") == BAZO_ENOMEM);
	check(sb.buf == bazo_sbuf_empty && sb.len == 0 && sb.alloc == 0);
	test_fail_alloc(1);
	check(bazo_sbuf_addch(&sb, 'x') == BAZO_ENOMEM);
	check(sb.buf == bazo_sbuf_empty && sb.len == 0 && sb.alloc == 0);

	/* The detach of an empty buffer needs memory too. */
	test_fail_alloc(1);
	check(!bazo_sbuf_detach(&sb));
	check(sb.buf == bazo_sbuf_empty);

	/* A growth fails, and the bytes stay. */
	check(!bazo_sbuf_addstr(&sb, "abc"));
	test_fail_alloc(1);
	check(bazo_sbuf_grow(&sb, 100) == BAZO_ENOMEM);
	check(sb.len == 3 && !strcmp(sb.buf, "abc"));
	bazo_sbuf_release(&sb);
}

static void overflow(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_sbuf_addstr(&sb, "abc"));
	check(bazo_sbuf_grow(&sb, SIZE_MAX - 3) == BAZO_ENOMEM);
	check(sb.len == 3 && !strcmp(sb.buf, "abc"));
	bazo_sbuf_release(&sb);
}

void test_sbuf(void)
{
	test("sbuf/add", add);
	test("sbuf/addf", addf);
	test("sbuf/addf_room", addf_room);
	test("sbuf/setlen", setlen);
	test("sbuf/detach", detach);
	test("sbuf/nomem", nomem);
	test("sbuf/overflow", overflow);
}
