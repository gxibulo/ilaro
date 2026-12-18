#include <stdlib.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/svec/svec.h"
#include "test.h"

static void push(void)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;
	char s[] = "a";

	check(!bazo_svec_push(&sv, s));
	s[0] = 'b';	/* The array has its own copy. */
	check(!bazo_svec_push(&sv, s));
	check(sv.nr == 2 && !strcmp(sv.v[0], "a") && !strcmp(sv.v[1], "b"));
	check(!sv.v[2]);
	bazo_svec_release(&sv);
	check(sv.v == bazo_svec_empty && sv.nr == 0 && sv.alloc == 0);
}

static void pushf(void)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;

	check(!bazo_svec_pushf(&sv, "%s-%d", "a", 1));
	check(sv.nr == 1 && !strcmp(sv.v[0], "a-1") && !sv.v[1]);
	bazo_svec_release(&sv);
}

static void pop(void)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;

	bazo_svec_pop(&sv);
	check(sv.v == bazo_svec_empty && sv.nr == 0);
	check(!bazo_svec_push(&sv, "a") && !bazo_svec_push(&sv, "b"));
	bazo_svec_pop(&sv);
	check(sv.nr == 1 && !strcmp(sv.v[0], "a") && !sv.v[1]);
	bazo_svec_release(&sv);
}

static void sort(void)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;

	check(!bazo_svec_push(&sv, "b") && !bazo_svec_push(&sv, "\xC5\xA1") &&
	      !bazo_svec_push(&sv, "a") && !bazo_svec_push(&sv, "B"));
	bazo_svec_sort(&sv);
	/* By bytes: 'B' is 0x42, 'a' 0x61, 'b' 0x62, and "š" 0xC5 0xA1. */
	check(!strcmp(sv.v[0], "B") && !strcmp(sv.v[1], "a") &&
	      !strcmp(sv.v[2], "b") && !strcmp(sv.v[3], "\xC5\xA1"));
	bazo_svec_release(&sv);
}

static void detach(void)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;
	const char **v;

	/* An empty array gives new memory with one NULL. */
	v = bazo_svec_detach(&sv);
	check(v && v != bazo_svec_empty && !v[0]);
	free(v);

	check(!bazo_svec_push(&sv, "a"));
	v = bazo_svec_detach(&sv);
	check(v && !strcmp(v[0], "a") && !v[1]);
	check(sv.v == bazo_svec_empty && sv.nr == 0 && sv.alloc == 0);
	free((char *)v[0]);
	free(v);
}

static void nomem(void)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;

	/* The array cannot grow. */
	test_fail_alloc(1);
	check(bazo_svec_push(&sv, "a") == BAZO_ENOMEM);
	check(sv.v == bazo_svec_empty && sv.nr == 0);
	/* The array grows, but the copy of the string fails. */
	test_fail_alloc(2);
	check(bazo_svec_push(&sv, "a") == BAZO_ENOMEM);
	check(sv.nr == 0 && !sv.v[0]);
	/* The formatted string fails. */
	test_fail_alloc(1);
	check(bazo_svec_pushf(&sv, "%d", 1) == BAZO_ENOMEM);
	check(sv.nr == 0 && !sv.v[0]);
	bazo_svec_release(&sv);
	/* The detach of an empty array needs memory too. */
	test_fail_alloc(1);
	check(!bazo_svec_detach(&sv));
	check(sv.v == bazo_svec_empty);
}

void test_svec(void)
{
	test("svec/push", push);
	test("svec/pushf", pushf);
	test("svec/pop", pop);
	test("svec/sort", sort);
	test("svec/detach", detach);
	test("svec/nomem", nomem);
}
