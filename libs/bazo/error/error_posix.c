/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>

#include "bazo/error/internal.h"

void bazo_error_write(const char *buf, size_t len)
{
	fwrite(buf, 1, len, stderr);
	fflush(stderr);
}
