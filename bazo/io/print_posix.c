/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"

int bazo_vfprintf(FILE *fp, const char *fmt, va_list ap)
{
	return vfprintf(fp, fmt, ap) < 0 ? bazo_error_from_errno(errno) : 0;
}

int bazo_fputs(FILE *fp, const char *s)
{
	return fputs(s, fp) == EOF ? bazo_error_from_errno(errno) : 0;
}
