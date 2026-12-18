#include <stdint.h>
#include <string.h>

#include "bazo/alloc/alloc.h"

char *bazo_strdup(const char *s)
{
	size_t len = strlen(s) + 1;
	char *p = bazo_malloc(len);

	if (p)
		memcpy(p, s, len);
	return p;
}

void *bazo_alloc_grow(void *p, size_t nr, size_t *alloc, size_t size)
{
	size_t n;
	void *q;

	if (nr <= *alloc)
		return p;
	n = *alloc + *alloc / 2 + 16;
	/* n < *alloc only when the sum overflowed. */
	if (n < nr || n < *alloc)
		n = nr;
	if (n > SIZE_MAX / size)
		return p;
	q = bazo_realloc(p, n * size);
	if (!q)
		return p;
	*alloc = n;
	return q;
}
