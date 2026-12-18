#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"

const char *bazo_svec_empty[] = { NULL };

void bazo_svec_init(struct bazo_svec *sv)
{
	sv->v = bazo_svec_empty;
	sv->nr = 0;
	sv->alloc = 0;
}

void bazo_svec_release(struct bazo_svec *sv)
{
	size_t i;

	if (sv->alloc) {
		for (i = 0; i < sv->nr; i++)
			free((char *)sv->v[i]);
		free(sv->v);
	}
	bazo_svec_init(sv);
}

/* Make room for n strings and the NULL after them. */
static int grow(struct bazo_svec *sv, size_t n)
{
	const char **v = sv->alloc ? sv->v : NULL;

	if (BAZO_ALLOC_GROW(v, n + 1, sv->alloc))
		return BAZO_ENOMEM;
	sv->v = v;
	sv->v[sv->nr] = NULL;
	return 0;
}

/* Add s at the end. grow() made room for it. The array owns s after it. */
static void append(struct bazo_svec *sv, char *s)
{
	sv->v[sv->nr++] = s;
	sv->v[sv->nr] = NULL;
}

int bazo_svec_push(struct bazo_svec *sv, const char *s)
{
	char *copy;
	int err = grow(sv, sv->nr + 1);

	if (err)
		return err;
	copy = bazo_strdup(s);
	if (!copy)
		return BAZO_ENOMEM;
	append(sv, copy);
	return 0;
}

int bazo_svec_pushf(struct bazo_svec *sv, const char *fmt, ...)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	va_list ap;
	char *s;
	int err = grow(sv, sv->nr + 1);

	if (err)
		return err;
	va_start(ap, fmt);
	err = bazo_sbuf_vaddf(&sb, fmt, ap);
	va_end(ap);
	if (err) {
		bazo_sbuf_release(&sb);
		return err;
	}
	s = bazo_sbuf_detach(&sb);
	if (!s)
		return BAZO_ENOMEM;
	append(sv, s);
	return 0;
}

void bazo_svec_pop(struct bazo_svec *sv)
{
	if (!sv->nr)
		return;
	free((char *)sv->v[--sv->nr]);
	sv->v[sv->nr] = NULL;
}

static int compare(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

void bazo_svec_sort(struct bazo_svec *sv)
{
	qsort(sv->v, sv->nr, sizeof(*sv->v), compare);
}

const char **bazo_svec_detach(struct bazo_svec *sv)
{
	const char **v;

	if (grow(sv, sv->nr))
		return NULL;
	v = sv->v;
	bazo_svec_init(sv);
	return v;
}
