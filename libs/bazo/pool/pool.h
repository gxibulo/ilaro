#ifndef BAZO_POOL_H
#define BAZO_POOL_H

#include <stddef.h>

#include "bazo/compiler/compiler.h"

struct bazo_pool_block;

/**
 * struct bazo_pool - Memory that is freed all at once.
 * @blocks: The blocks of memory, the newest one first, or NULL.
 */
struct bazo_pool {
	struct bazo_pool_block *blocks;
};

/**
 * define BAZO_POOL_INIT - Initializer for an empty struct bazo_pool.
 */
#define BAZO_POOL_INIT { .blocks = NULL }

/**
 * bazo_pool_init() - Make a pool empty, without freeing anything.
 * @pool: The pool.
 *
 * Same as BAZO_POOL_INIT, for a pool that cannot use an initializer.
 */
void bazo_pool_init(struct bazo_pool *pool);

/**
 * bazo_pool_release() - Free all memory of a pool, and make it empty.
 * @pool: The pool.
 */
void bazo_pool_release(struct bazo_pool *pool);

/**
 * bazo_pool_calloc() - Allocate an array filled with zero bytes.
 * @pool: The pool.
 * @n:    Number of elements.
 * @size: Size of one element.
 *
 * Like bazo_calloc(), but the memory belongs to @pool. Do not free() it.
 *
 * Return: the memory, or NULL when memory runs out or @n * @size does not
 * fit in size_t.
 */
void *bazo_pool_calloc(struct bazo_pool *pool, size_t n, size_t size)
	BAZO_MUST_CHECK;

/**
 * bazo_pool_strndup() - Copy the start of a string.
 * @pool: The pool.
 * @s:    The string. It has at least @len bytes.
 * @len:  Number of bytes.
 *
 * Return: the copy, with a 0 byte after its @len bytes, or NULL when memory
 * runs out. It belongs to @pool. Do not free() it.
 */
char *bazo_pool_strndup(struct bazo_pool *pool, const char *s, size_t len)
	BAZO_MUST_CHECK;

/**
 * bazo_pool_strdup() - Copy a string.
 * @pool: The pool.
 * @s:    The string.
 *
 * Return: the copy, as bazo_pool_strndup() for the whole string.
 */
char *bazo_pool_strdup(struct bazo_pool *pool, const char *s) BAZO_MUST_CHECK;

#endif
