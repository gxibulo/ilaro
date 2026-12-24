#ifndef BAZO_PATH_H
#define BAZO_PATH_H

#include <stddef.h>

#include "bazo/compiler/compiler.h"
#include "bazo/sbuf/sbuf.h"

/**
 * bazo_path_is_abs() - Test if a path is absolute.
 * @path: Path in UTF-8.
 *
 * An absolute path starts with a separator. On Windows, a path that starts
 * with a drive is absolute too: "C:/a.c", and also "C:a.c".
 *
 * Return: 1 when @path is absolute, or 0.
 */
int bazo_path_is_abs(const char *path);

/**
 * bazo_path_dir_len() - Get the length of the directory part of a path.
 * @path: Path in UTF-8.
 *
 * The directory part is the start of @path, up to the separator before the
 * last name: "a/b" for "a/b/c.o". A separator at the end of @path does not
 * count, so "a/b/" gives "a". The root is never cut: "/c.o" and "/" give
 * "/", and on Windows "C:/c.o" gives "C:/".
 *
 * Return: the number of bytes. 0 when @path has no directory part, for
 * example "c.o".
 */
size_t bazo_path_dir_len(const char *path);

/**
 * bazo_path_join() - Add a path to a directory.
 * @sb:   The directory, which becomes the whole path. On an error, it does
 *        not change.
 * @path: The path to add. It must not be in @sb->buf, because it may move.
 *
 * Writes "/" between the two when it is needed: "a" and "b.c" give
 * "a/b.c". When @path is absolute, @sb becomes @path. When @sb is empty, it
 * becomes @path too. An empty @path adds nothing.
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_path_join(struct bazo_sbuf *sb, const char *path) BAZO_MUST_CHECK;

/**
 * bazo_path_normalize() - Write a path in its normal form.
 * @sb: The path. It changes in place and never gets longer.
 *
 * The normal form has one "/" between two names, and none at the end,
 * except in a root. It has no name ".": "./a//b/./c.o" becomes "a/b/c.o",
 * "a/" becomes "a", and "./" becomes ".". On Windows, "\" becomes "/", and
 * the letter of the drive becomes upper case: "c:\src\a.c" becomes
 * "C:/src/a.c".
 *
 * ".." stays. When "a" is a symbolic link, "a/../b" can be another file
 * than "b". The names do not change: "a.c" and "A.c" are two paths on every
 * system.
 *
 * Two paths are the same when their normal forms have the same bytes. So
 * use it before strcmp(), and for the key of a map.
 */
void bazo_path_normalize(struct bazo_sbuf *sb);

/**
 * bazo_path_shorten() - Write a path without "a/..".
 * @sb: The path. It changes in place and never gets longer.
 *
 * Writes the normal form, and removes each ".." with the name before it:
 * "a/../b/c.o" becomes "b/c.o", and "a/.." becomes ".". A ".." without a
 * name before it stays: "../a/../b" becomes "../b".
 *
 * When "a" is a symbolic link, the new path can be another file. So compare
 * the two paths with bazo_same_file() or bazo_file_id() before you use the
 * new one.
 */
void bazo_path_shorten(struct bazo_sbuf *sb);

#endif
