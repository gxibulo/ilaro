#include <stdint.h>
#include <string.h>

#include "bazo/pool/pool.h"
#include "test.h"

/* Have the first len bytes at p this value? */
static int all(const unsigned char *p, size_t len, int val)
{
	while (len && p[len - 1] == val)
		len--;
	return !len;
}

static void alloc(void)
{
	struct bazo_pool pool = BAZO_POOL_INIT;
	unsigned char *v[1000];
	size_t i;

	/* The pieces take several blocks, and none is in another one. */
	for (i = 0; i < 1000; i++) {
		v[i] = bazo_pool_calloc(&pool, i, 3);
		check(v[i] && all(v[i], 3 * i, 0));
		if (v[i])
			memset(v[i], (int)(i % 255) + 1, 3 * i);
	}
	for (i = 0; i < 1000; i++)
		check(v[i] && all(v[i], 3 * i, (int)(i % 255) + 1));
	bazo_pool_release(&pool);
	check(!pool.blocks);
	/* The pool can be used again. */
	check(bazo_pool_calloc(&pool, 1, 1) && pool.blocks);
	bazo_pool_release(&pool);
}

static void large(void)
{
	struct bazo_pool pool = BAZO_POOL_INIT;
	unsigned char *small = bazo_pool_calloc(&pool, 1, 1);
	unsigned char *p = bazo_pool_calloc(&pool, 1000, 1000);

	check(small && p && all(p, 1000000, 0));
	/* A size that does not fit in size_t. */
	check(!bazo_pool_calloc(&pool, SIZE_MAX / 2, 3));
	check(!bazo_pool_calloc(&pool, SIZE_MAX, 1));
	check(!bazo_pool_calloc(&pool, 1, SIZE_MAX));
	bazo_pool_release(&pool);
}

static void copy(void)
{
	struct bazo_pool pool = BAZO_POOL_INIT;
	char s[] = "abc";
	const char *a = bazo_pool_strdup(&pool, s);
	const char *b = bazo_pool_strndup(&pool, s, 2);
	const char *c = bazo_pool_strndup(&pool, s, 0);

	s[0] = 'x';	/* The pool has its own copies. */
	check(a && !strcmp(a, "abc"));
	check(b && !strcmp(b, "ab"));
	check(c && !*c);
	bazo_pool_release(&pool);
}

static void nomem(void)
{
	struct bazo_pool pool = BAZO_POOL_INIT;
	char *s;

	test_fail_alloc(1);
	check(!bazo_pool_calloc(&pool, 1, 1) && !pool.blocks);
	test_fail_alloc(1);
	check(!bazo_pool_strdup(&pool, "a") && !pool.blocks);
	/* The old memory stays valid. */
	s = bazo_pool_strdup(&pool, "abc");
	test_fail_alloc(1);
	check(!bazo_pool_calloc(&pool, 100000, 1));
	check(s && !strcmp(s, "abc"));
	bazo_pool_release(&pool);
}

void test_pool(void)
{
	test("pool/alloc", alloc);
	test("pool/large", large);
	test("pool/copy", copy);
	test("pool/nomem", nomem);
}
