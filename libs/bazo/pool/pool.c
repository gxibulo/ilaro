#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "bazo/pool/pool.h"

/* A block of memory. The bytes for the callers are after it. */
struct bazo_pool_block {
	struct bazo_pool_block *next;
	size_t used;
	size_t size;
};

/* Each address is a multiple of this, counted from the start of a block. */
#define ALIGN 16u
#define HEAD ((sizeof(struct bazo_pool_block) + ALIGN - 1) / ALIGN * ALIGN)
/* With the bytes that malloc() adds, a block has 64 KiB. */
#define BLOCK_SIZE ((size_t)65536 - HEAD - 64)

void bazo_pool_init(struct bazo_pool *pool)
{
	pool->blocks = NULL;
}

void bazo_pool_release(struct bazo_pool *pool)
{
	struct bazo_pool_block *b;

	while ((b = pool->blocks)) {
		pool->blocks = b->next;
		free(b);
	}
}

void *bazo_pool_calloc(struct bazo_pool *pool, size_t n, size_t size)
{
	struct bazo_pool_block *b = pool->blocks;
	void *p;

	if (size && n > (SIZE_MAX - HEAD - ALIGN) / size)
		return NULL;
	size = (n * size + ALIGN - 1) / ALIGN * ALIGN;
	if (!b || b->size - b->used < size) {
		n = size > BLOCK_SIZE ? size : BLOCK_SIZE;
		b = bazo_malloc(HEAD + n);
		if (!b)
			return NULL;
		b->next = pool->blocks;
		b->used = 0;
		b->size = n;
		pool->blocks = b;
	}
	p = (char *)b + HEAD + b->used;
	b->used += size;
	return memset(p, 0, size);
}

char *bazo_pool_strndup(struct bazo_pool *pool, const char *s, size_t len)
{
	char *copy = len < SIZE_MAX ? bazo_pool_calloc(pool, len + 1, 1) : NULL;

	return copy ? memcpy(copy, s, len) : NULL;
}

char *bazo_pool_strdup(struct bazo_pool *pool, const char *s)
{
	return bazo_pool_strndup(pool, s, strlen(s));
}
