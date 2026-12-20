#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/smap/smap.h"

void bazo_smap_init(struct bazo_smap *m)
{
	m->entries = NULL;
	m->nr = 0;
	m->alloc = 0;
}

/* FNV-1a, 32 bits. */
static uint32_t hash(const char *s)
{
	const unsigned char *u = (const unsigned char *)s;
	uint32_t h = 0x811c9dc5u;

	while (*u) {
		h ^= *u++;
		h *= 0x01000193u;
	}
	return h;
}

/* Return the slot that holds key, or the empty slot where it would go. */
static size_t slot(const struct bazo_smap *m, const char *key, uint32_t h)
{
	size_t mask = m->alloc - 1;
	size_t i = h & mask;

	while (m->entries[i].key &&
	       (m->entries[i].hash != h || strcmp(m->entries[i].key, key)))
		i = (i + 1) & mask;
	return i;
}

/* Put key, which is not in m, into a slot. The map owns key after it. */
static void insert(struct bazo_smap *m, char *key, void *val, uint32_t h)
{
	struct bazo_smap_entry *e = &m->entries[slot(m, key, h)];

	e->key = key;
	e->val = val;
	e->hash = h;
	m->nr++;
}

static int resize(struct bazo_smap *m, size_t alloc)
{
	struct bazo_smap_entry *old = m->entries;
	struct bazo_smap_entry *entries = bazo_calloc(alloc, sizeof(*entries));
	size_t n = m->alloc;
	size_t i;

	if (!entries)
		return BAZO_ENOMEM;
	m->entries = entries;
	m->alloc = alloc;
	m->nr = 0;
	for (i = 0; i < n; i++)
		if (old[i].key)
			insert(m, old[i].key, old[i].val, old[i].hash);
	free(old);
	return 0;
}

void bazo_smap_release(struct bazo_smap *m)
{
	size_t i;

	for (i = 0; i < m->alloc; i++)
		free(m->entries[i].key);
	free(m->entries);
	bazo_smap_init(m);
}

int bazo_smap_put(struct bazo_smap *m, const char *key, void *val, void **old)
{
	uint32_t h = hash(key);
	struct bazo_smap_entry *e;
	char *copy;
	int err = 0;

	if (m->alloc) {
		e = &m->entries[slot(m, key, h)];
		if (e->key) {
			if (old)
				*old = e->val;
			e->val = val;
			return 0;
		}
	}
	copy = bazo_strdup(key);
	if (!copy)
		return BAZO_ENOMEM;
	/* Keep more than 30% of the slots empty, so a search ends soon. */
	if (!m->alloc)
		err = resize(m, 16);
	else if ((m->nr + 1) * 10 > m->alloc * 7)
		err = resize(m, m->alloc * 2);
	if (err) {
		free(copy);
		return err;
	}
	insert(m, copy, val, h);
	if (old)
		*old = NULL;
	return 0;
}

void *bazo_smap_get(const struct bazo_smap *m, const char *key)
{
	const struct bazo_smap_entry *e;

	if (!m->alloc)
		return NULL;
	e = &m->entries[slot(m, key, hash(key))];
	return e->key ? e->val : NULL;
}

void *bazo_smap_remove(struct bazo_smap *m, const char *key)
{
	struct bazo_smap_entry e;
	size_t mask;
	size_t i;
	void *val;

	if (!m->alloc)
		return NULL;
	mask = m->alloc - 1;
	i = slot(m, key, hash(key));
	if (!m->entries[i].key)
		return NULL;
	val = m->entries[i].val;
	free(m->entries[i].key);
	m->entries[i].key = NULL;
	m->nr--;
	/*
	 * A search stops at the first empty slot, so it could now stop at
	 * this slot before it reaches a key after it. Insert the keys up to
	 * the next empty slot again.
	 */
	for (i = (i + 1) & mask; m->entries[i].key; i = (i + 1) & mask) {
		e = m->entries[i];
		m->entries[i].key = NULL;
		m->nr--;
		insert(m, e.key, e.val, e.hash);
	}
	return val;
}

int bazo_smap_iter(const struct bazo_smap *m, size_t *cursor, const char **key,
		   void **val)
{
	const struct bazo_smap_entry *e;

	while (*cursor < m->alloc) {
		e = &m->entries[(*cursor)++];
		if (e->key) {
			*key = e->key;
			*val = e->val;
			return 1;
		}
	}
	return 0;
}
