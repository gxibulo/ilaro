#include <stdio.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/smap/smap.h"
#include "test.h"

static void put(void)
{
	struct bazo_smap m = BAZO_SMAP_INIT;
	char key[] = "k";
	void *old;
	int a;
	int b;

	old = &a;
	check(!bazo_smap_put(&m, key, &a, &old));
	check(!old && m.nr == 1);
	key[0] = 'x';	/* The map has its own copy. */
	check(bazo_smap_get(&m, "k") == &a && !bazo_smap_get(&m, "x"));
	check(!bazo_smap_put(&m, "k", &b, &old));
	check(old == &a && m.nr == 1 && bazo_smap_get(&m, "k") == &b);
	bazo_smap_release(&m);
	check(!m.entries && m.nr == 0 && m.alloc == 0);
}

static void remove_key(void)
{
	struct bazo_smap m = BAZO_SMAP_INIT;
	int a;

	check(!bazo_smap_remove(&m, "k"));
	check(!bazo_smap_put(&m, "k", &a, NULL));
	check(bazo_smap_remove(&m, "k") == &a);
	check(m.nr == 0 && !bazo_smap_get(&m, "k"));
	check(!bazo_smap_remove(&m, "k"));
	bazo_smap_release(&m);
}

/*
 * The slots grow from 16 to 2048. A removed key leaves an empty slot in a
 * row of used slots, and the keys after it must still be found.
 */
static void many(void)
{
	struct bazo_smap m = BAZO_SMAP_INIT;
	int vals[1000];
	char key[16];
	int i;

	for (i = 0; i < 1000; i++) {
		snprintf(key, sizeof(key), "k%d", i);
		check(!bazo_smap_put(&m, key, &vals[i], NULL));
	}
	for (i = 0; i < 1000; i += 2) {
		snprintf(key, sizeof(key), "k%d", i);
		check(bazo_smap_remove(&m, key) == &vals[i]);
	}
	check(m.nr == 500);
	for (i = 0; i < 1000; i++) {
		snprintf(key, sizeof(key), "k%d", i);
		check(bazo_smap_get(&m, key) == (i % 2 ? &vals[i] : NULL));
	}
	bazo_smap_release(&m);
}

static void iter(void)
{
	struct bazo_smap m = BAZO_SMAP_INIT;
	size_t cursor = 0;
	const char *key;
	void *val;
	int a;
	int b;
	int n = 0;

	check(!bazo_smap_iter(&m, &cursor, &key, &val));
	check(!bazo_smap_put(&m, "a", &a, NULL) &&
	      !bazo_smap_put(&m, "b", &b, NULL));
	cursor = 0;
	while (bazo_smap_iter(&m, &cursor, &key, &val)) {
		check((!strcmp(key, "a") && val == &a) ||
		      (!strcmp(key, "b") && val == &b));
		n++;
	}
	check(n == 2);
	bazo_smap_release(&m);
}

static void nomem(void)
{
	struct bazo_smap m = BAZO_SMAP_INIT;
	void *old;
	int a;
	int b;

	old = &a;
	/* The copy of the key fails. */
	test_fail_alloc(1);
	check(bazo_smap_put(&m, "k", &b, &old) == BAZO_ENOMEM);
	check(old == &a && m.nr == 0 && m.alloc == 0);
	/* The slots cannot grow, and the copy of the key is freed. */
	test_fail_alloc(2);
	check(bazo_smap_put(&m, "k", &b, &old) == BAZO_ENOMEM);
	check(old == &a && m.nr == 0 && m.alloc == 0);
	/* A key that is in the map gets its new value without memory. */
	check(!bazo_smap_put(&m, "k", &a, NULL));
	test_fail_alloc(1);
	check(!bazo_smap_put(&m, "k", &b, NULL));
	check(bazo_smap_get(&m, "k") == &b);
	bazo_smap_release(&m);
}

void test_smap(void)
{
	test("smap/put", put);
	test("smap/remove_key", remove_key);
	test("smap/many", many);
	test("smap/iter", iter);
	test("smap/nomem", nomem);
}
