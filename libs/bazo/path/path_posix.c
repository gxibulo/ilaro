/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include "bazo/path/internal.h"

int bazo_path_is_sep(int c)
{
	return c == '/';
}

size_t bazo_path_root_len(const char *path)
{
	return path[0] == '/' ? 1 : 0;
}
