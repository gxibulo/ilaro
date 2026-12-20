#include <stdlib.h>

#include "bazo/alloc/alloc.h"

void *bazo_malloc(size_t size)
{
	return malloc(size ? size : 1);
}

void *bazo_calloc(size_t n, size_t size)
{
	return n && size ? calloc(n, size) : calloc(1, 1);
}

void *bazo_realloc(void *p, size_t size)
{
	return realloc(p, size ? size : 1);
}
