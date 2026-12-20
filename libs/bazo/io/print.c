#include <stdarg.h>
#include <stdio.h>

#include "bazo/io/io.h"

int bazo_printf(const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = bazo_vfprintf(stdout, fmt, ap);
	va_end(ap);
	return ret;
}

int bazo_fprintf(FILE *fp, const char *fmt, ...)
{
	va_list ap;
	int ret;

	va_start(ap, fmt);
	ret = bazo_vfprintf(fp, fmt, ap);
	va_end(ap);
	return ret;
}
