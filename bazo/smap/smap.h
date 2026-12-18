#ifndef BAZO_SMAP_H
#define BAZO_SMAP_H

#include <stddef.h>
#include <stdint.h>

#include "bazo/compiler/compiler.h"

/**
 * struct bazo_smap_entry - One slot of a map.
 * @key:  Copy of the key, owned by the map, or NULL in an empty slot.
 * @val:  The value. The caller owns what it points to.
 * @hash: Hash of @key.
 */
struct bazo_smap_entry {
	char *key;
	void *val;
	uint32_t hash;
};

/**
 * struct bazo_smap - A hash map from a string to a pointer.
 * @entries: The slots, or NULL when @alloc is 0.
 * @nr:      Number of keys.
 * @alloc:   Number of slots: 0 or a power of two.
 */
struct bazo_smap {
	struct bazo_smap_entry *entries;
	size_t nr;
	size_t alloc;
};

/**
 * define BAZO_SMAP_INIT - Initializer for an empty struct bazo_smap.
 */
#define BAZO_SMAP_INIT { .entries = NULL, .nr = 0, .alloc = 0 }

/**
 * bazo_smap_init() - Make a map empty, without freeing anything.
 * @m: The map.
 *
 * Same as BAZO_SMAP_INIT, for a map that cannot use an initializer.
 */
void bazo_smap_init(struct bazo_smap *m);

/**
 * bazo_smap_release() - Free the keys and the slots, and make a map empty.
 * @m: The map. The values are not freed.
 */
void bazo_smap_release(struct bazo_smap *m);

/**
 * bazo_smap_put() - Set the value of a key.
 * @m:   The map. On an error, its keys and values do not change.
 * @key: The key. The map stores a copy when the key is new.
 * @val: The value.
 * @old: Set to the old value of @key, or to NULL when @key is new. It
 *       may be NULL. Not changed on an error.
 *
 * A new key needs memory. A key that is already in @m gets the new value
 * without any memory, so then the call does not fail.
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_smap_put(struct bazo_smap *m, const char *key, void *val, void **old)
	BAZO_MUST_CHECK;

/**
 * bazo_smap_get() - Get the value of a key.
 * @m:   The map.
 * @key: The key.
 *
 * Return: the value, or NULL when @key is not in @m.
 */
void *bazo_smap_get(const struct bazo_smap *m, const char *key);

/**
 * bazo_smap_remove() - Remove a key.
 * @m:   The map.
 * @key: The key.
 *
 * Return: the value of @key, or NULL when @key is not in @m.
 */
void *bazo_smap_remove(struct bazo_smap *m, const char *key);

/**
 * bazo_smap_iter() - Get the next key and value.
 * @m:      The map. It must not change during the iteration.
 * @cursor: Position. Set it to 0 before the first call.
 * @key:    Set to the key.
 * @val:    Set to the value.
 *
 * Return: 1 when @key and @val are set, 0 after the last key.
 */
int bazo_smap_iter(const struct bazo_smap *m, size_t *cursor, const char **key,
		   void **val);

#endif
