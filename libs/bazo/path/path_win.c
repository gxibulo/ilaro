/*
 * This file calls no Windows function, so the tests can use it on every
 * system. See t/README.md.
 */
#include "bazo/path/internal.h"

int bazo_path_is_sep(int c)
{
	return c == '/' || c == '\\';
}

size_t bazo_path_root_len(const char *path)
{
	size_t n = 2;

	if (!bazo_path_is_sep(path[0])) {
		if (!path[0] || path[1] != ':')
			return 0;
		return bazo_path_is_sep(path[2]) ? 3 : 2;
	}
	if (!bazo_path_is_sep(path[1]))
		return 1;
	/* "//server/share/": the server, the separators and the share. */
	while (path[n] && !bazo_path_is_sep(path[n]))
		n++;
	while (bazo_path_is_sep(path[n]))
		n++;
	while (path[n] && !bazo_path_is_sep(path[n]))
		n++;
	return bazo_path_is_sep(path[n]) ? n + 1 : n;
}
