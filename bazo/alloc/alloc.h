#ifndef BAZO_ALLOC_H
#define BAZO_ALLOC_H

#include <stddef.h>

#include "bazo/compiler/compiler.h"
#include "bazo/error/error.h"

/**
 * bazo_malloc() - Allocate memory.
 * @size: Number of bytes. 0 allocates 1 byte.
 *
 * Like malloc(), but NULL means only that memory ran out.
 *
 * Return: the memory, not initialized, or NULL. Free it with free().
 */
void *bazo_malloc(size_t size) BAZO_MUST_CHECK;

/**
 * bazo_calloc() - Allocate an array filled with zero bytes.
 * @n:    Number of elements.
 * @size: Size of one element.
 *
 * Like calloc(), but NULL means only that memory ran out or @n * @size
 * does not fit in size_t. When @n or @size is 0, it allocates 1 byte.
 *
 * Return: the memory, or NULL. Free it with free().
 */
void *bazo_calloc(size_t n, size_t size) BAZO_MUST_CHECK;

/**
 * bazo_realloc() - Change the size of memory.
 * @p:    Memory from these functions, or NULL.
 * @size: New size in bytes. 0 makes it 1 byte.
 *
 * Like realloc(), but NULL means only that memory ran out. Then @p does
 * not change, and the caller still owns it.
 *
 * Return: the memory, which may have moved, or NULL.
 */
void *bazo_realloc(void *p, size_t size) BAZO_MUST_CHECK;

/**
 * bazo_strdup() - Copy a string.
 * @s: The string.
 *
 * Return: the copy, or NULL when memory runs out. Free it with free().
 */
char *bazo_strdup(const char *s) BAZO_MUST_CHECK;

/**
 * BAZO_ALLOC_GROW() - Make an array large enough for @nr elements.
 * @p:     Pointer variable that holds the array, or NULL.
 * @nr:    Number of elements the array must hold.
 * @alloc: size_t variable with the number of elements @p has room for.
 *
 * When @alloc is less than @nr, the array grows to @alloc + @alloc / 2 +
 * 16 elements, or to @nr if that is more, and @p and @alloc change. On an
 * error, they do not change. The arguments are used more than once, so
 * they must not have side effects.
 *
 * Return: 0, or BAZO_ENOMEM when memory runs out or the size in bytes does
 * not fit in size_t.
 */
#define BAZO_ALLOC_GROW(p, nr, alloc) \
	((p) = bazo_alloc_grow((p), (nr), &(alloc), sizeof(*(p))), \
	 (alloc) < (nr) ? BAZO_ENOMEM : 0)

/**
 * bazo_alloc_grow() - Do the work of BAZO_ALLOC_GROW().
 * @p:     The array, or NULL.
 * @nr:    Number of elements the array must hold.
 * @alloc: Number of elements @p has room for. Updated when it grows.
 * @size:  Size of one element.
 *
 * Do not call it directly. Use BAZO_ALLOC_GROW(), which fills in @size.
 *
 * Return: the array, which may have moved. On an error, it returns @p
 * and does not change *@alloc.
 */
void *bazo_alloc_grow(void *p, size_t nr, size_t *alloc, size_t size)
	BAZO_MUST_CHECK;

#endif
