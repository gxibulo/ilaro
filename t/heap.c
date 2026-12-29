/*
 * The functions of libs/bazo/alloc/heap.c, for the tests:
 * test_fail_alloc() can make a call return NULL.
 */
#include <stdlib.h>

#include "bazo/alloc/alloc.h"
#include "test.h"

static int fail_in;	/* > 0: the fail_in-th call from now fails */

int test_fail_alloc(int n)
{
	int left = fail_in;

	fail_in = n;
	return left;
}

static int fail(void)
{
	return fail_in > 0 && --fail_in == 0;
}

void *bazo_malloc(size_t size)
{
	return fail() ? NULL : malloc(size ? size : 1);
}

void *bazo_calloc(size_t n, size_t size)
{
	if (fail())
		return NULL;
	return n && size ? calloc(n, size) : calloc(1, 1);
}

void *bazo_realloc(void *p, size_t size)
{
	return fail() ? NULL : realloc(p, size ? size : 1);
}
