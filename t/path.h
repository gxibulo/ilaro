#ifndef T_PATH_H
#define T_PATH_H

/*
 * What path.c shares with path_posix.c and path_win.c. The text that a
 * function returns is valid until the next call of this function.
 */

/**
 * test_path_dir_of() - Get the directory part of a path.
 * @path: The path.
 *
 * Return: the first bazo_path_dir_len() bytes of @path.
 */
const char *test_path_dir_of(const char *path);

/**
 * test_path_joined() - Join a directory and a path.
 * @dir:  The directory.
 * @path: The path.
 *
 * Return: the path that bazo_path_join() makes from @dir and @path.
 */
const char *test_path_joined(const char *dir, const char *path);

/**
 * test_path_normal() - Get the normal form of a path.
 * @path: The path.
 *
 * Return: what bazo_path_normalize() makes from @path.
 */
const char *test_path_normal(const char *path);

/**
 * test_path_shorter() - Get a path without the names that a ".." removes.
 * @path: The path.
 *
 * Return: what bazo_path_shorten() makes from @path.
 */
const char *test_path_shorter(const char *path);

/**
 * test_path_sys() - Run the tests for the path rules of this system.
 *
 * path_posix.c and path_win.c both have this function. The build compiles
 * one of them.
 */
void test_path_sys(void);

#endif
