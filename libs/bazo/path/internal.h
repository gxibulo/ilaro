#ifndef BAZO_PATH_INTERNAL_H
#define BAZO_PATH_INTERNAL_H

#include <stddef.h>

/* What differs between the systems. It is not part of the API. */

/**
 * bazo_path_is_sep() - Test if a byte separates the names in a path.
 * @c: The byte.
 *
 * Return: 1 for "/", and on Windows also for "\". 0 for any other byte.
 */
int bazo_path_is_sep(int c);

/**
 * bazo_path_root_len() - Get the length of the root of a path.
 * @path: Path in UTF-8.
 *
 * The root is the start of an absolute path. It is "/" on every system. On
 * Windows, it can also be "C:/", "C:" or "//server/share/".
 *
 * Return: the number of bytes. 0 when @path is relative.
 */
size_t bazo_path_root_len(const char *path);

#endif
