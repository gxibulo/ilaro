#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "test.h"

static void copy(void)
{
	const char *s = "abc";
	char *p = bazo_strdup(s);

	check(p && p != s && !strcmp(p, "abc"));
	free(p);

	test_fail_alloc(1);
	check(!bazo_strdup(s));
}

static void grow(void)
{
	int *p = NULL;
	size_t alloc = 0;

	/* 0 + 0 / 2 + 16 */
	check(!BAZO_ALLOC_GROW(p, 1, alloc));
	check(p && alloc == 16);
	/* 16 + 16 / 2 + 16 */
	check(!BAZO_ALLOC_GROW(p, 17, alloc));
	check(alloc == 40);
	/* 40 + 40 / 2 + 16 is less than 100, so 100. */
	check(!BAZO_ALLOC_GROW(p, 100, alloc));
	check(alloc == 100);
	p[99] = 1;	/* AddressSanitizer checks the size. */
	/* The array is large enough, so no memory is needed. */
	test_fail_alloc(1);
	check(!BAZO_ALLOC_GROW(p, 100, alloc));
	check(alloc == 100);
	free(p);
}

static void grow_error(void)
{
	int *p = NULL;
	int *q;
	size_t alloc = 0;

	check(!BAZO_ALLOC_GROW(p, 1, alloc));
	p[0] = 7;
	q = p;

	/* Memory runs out. */
	test_fail_alloc(1);
	check(BAZO_ALLOC_GROW(p, 17, alloc) == BAZO_ENOMEM);
	check(p == q && alloc == 16 && p[0] == 7);
	/* The size in bytes does not fit in size_t. */
	check(BAZO_ALLOC_GROW(p, SIZE_MAX / sizeof(*p) + 1, alloc) ==
	      BAZO_ENOMEM);
	check(p == q && alloc == 16 && p[0] == 7);
	free(p);
}

void test_alloc(void)
{
	test("alloc/copy", copy);
	test("alloc/grow", grow);
	test("alloc/grow_error", grow_error);
}
