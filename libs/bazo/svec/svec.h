#ifndef BAZO_SVEC_H
#define BAZO_SVEC_H

#include <stddef.h>

#include "bazo/compiler/compiler.h"

/**
 * struct bazo_svec - An array of strings that grows.
 * @v:     The strings, followed by NULL. Never NULL.
 * @nr:    Number of strings, without the NULL at the end.
 * @alloc: Number of slots in @v, or 0 when @v is bazo_svec_empty.
 */
struct bazo_svec {
	const char **v;
	size_t nr;
	size_t alloc;
};

/* The @v of every empty array: one NULL. Do not write to it. */
extern const char *bazo_svec_empty[];

/**
 * define BAZO_SVEC_INIT - Initializer for an empty struct bazo_svec.
 */
#define BAZO_SVEC_INIT { .v = bazo_svec_empty, .nr = 0, .alloc = 0 }

/**
 * bazo_svec_init() - Make an array empty, without freeing anything.
 * @sv: The array.
 *
 * Same as BAZO_SVEC_INIT, for an array that cannot use an initializer.
 */
void bazo_svec_init(struct bazo_svec *sv);

/**
 * bazo_svec_release() - Free the strings and the array, and make it empty.
 * @sv: The array.
 */
void bazo_svec_release(struct bazo_svec *sv);

/**
 * bazo_svec_push() - Add a copy of a string at the end.
 * @sv: The array. On an error, its strings do not change.
 * @s:  The string.
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_svec_push(struct bazo_svec *sv, const char *s) BAZO_MUST_CHECK;

/**
 * bazo_svec_pushf() - Add formatted text at the end.
 * @sv:  The array. On an error, its strings do not change.
 * @fmt: printf() format.
 * @...: Arguments for @fmt.
 *
 * Return: 0, BAZO_ENOMEM, or BAZO_EINVAL when vsnprintf() fails.
 */
int bazo_svec_pushf(struct bazo_svec *sv, const char *fmt, ...)
	BAZO_PRINTF(2, 3) BAZO_MUST_CHECK;

/**
 * bazo_svec_pop() - Free the last string and remove it.
 * @sv: The array. Nothing happens when it is empty.
 */
void bazo_svec_pop(struct bazo_svec *sv);

/**
 * bazo_svec_sort() - Sort the strings.
 * @sv: The array.
 *
 * Compares the strings with strcmp(), byte by byte, so the order does not
 * depend on the locale.
 */
void bazo_svec_sort(struct bazo_svec *sv);

/**
 * bazo_svec_detach() - Take the strings out of an array.
 * @sv: The array. It is empty after the call, or unchanged on an error.
 *
 * Return: the strings and the NULL after them. The caller frees each
 * string and then the array with free(). Also an empty @sv gives such
 * memory. NULL when memory runs out, which can happen only when
 * @sv->alloc is 0.
 */
const char **bazo_svec_detach(struct bazo_svec *sv) BAZO_MUST_CHECK;

#endif
