/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include <string.h>

#include "bazo/path/path.h"
#include "path.h"
#include "test.h"

/*
 * The tests for the paths that Windows reads in another way. On the other
 * systems, "\" and ":" are bytes of a name, and "//" at the start is the
 * root "/". path_win.c has the same paths with the results of Windows.
 */

static void is_abs(void)
{
	check(!bazo_path_is_abs("C:/a"));
	check(!bazo_path_is_abs("C:a"));
	check(!bazo_path_is_abs("\\a"));
	check(!bazo_path_is_abs("\\\\server\\share"));
}

static void dir_len(void)
{
	/* "\" does not separate names. */
	check(!strcmp(test_path_dir_of("a\\b/c.o"), "a\\b"));
	check(!strcmp(test_path_dir_of("a\\c.o"), ""));
	check(!strcmp(test_path_dir_of("a\\b\\"), ""));
	/* "C:" is a name, not a drive. */
	check(!strcmp(test_path_dir_of("C:\\a\\c.o"), ""));
	check(!strcmp(test_path_dir_of("C:\\c.o"), ""));
	check(!strcmp(test_path_dir_of("C:/c.o"), "C:"));
	check(!strcmp(test_path_dir_of("C://c.o"), "C:"));
	check(!strcmp(test_path_dir_of("C:/"), ""));
	check(!strcmp(test_path_dir_of("C:c.o"), ""));
	check(!strcmp(test_path_dir_of("C:a/c.o"), "C:a"));
	/* "//server/share" is the directory "share" in "/server". */
	check(!strcmp(test_path_dir_of("//server/share/a/c.o"),
		      "//server/share/a"));
	check(!strcmp(test_path_dir_of("//server/share/c.o"),
		      "//server/share"));
	check(!strcmp(test_path_dir_of("//server/share"), "//server"));
	check(!strcmp(test_path_dir_of("\\\\server\\\\share\\\\c.o"), ""));
	check(!strcmp(test_path_dir_of("//server"), "/"));
	check(!strcmp(test_path_dir_of("//"), "/"));
}

static void join(void)
{
	check(!strcmp(test_path_joined("a\\", "b"), "a\\/b"));
	check(!strcmp(test_path_joined("a", "\\b"), "a/\\b"));
	check(!strcmp(test_path_joined("a", "C:/b"), "a/C:/b"));
	check(!strcmp(test_path_joined("a", "C:b"), "a/C:b"));
	check(!strcmp(test_path_joined("C:/", "b"), "C:/b"));
	check(!strcmp(test_path_joined("C:", "b"), "C:/b"));
	check(!strcmp(test_path_joined("C:a", "b"), "C:a/b"));
	check(!strcmp(test_path_joined("//server/share", "b"),
		      "//server/share/b"));
}

static void normalize(void)
{
	check(!strcmp(test_path_normal("c:\\src\\A.c"), "c:\\src\\A.c"));
	check(!strcmp(test_path_normal(".\\a\\.\\b\\"), ".\\a\\.\\b\\"));
	/* "a:" is a part of a name, not a drive. */
	check(!strcmp(test_path_normal("a:b"), "a:b"));
	check(!strcmp(test_path_normal("z:./b"), "z:./b"));
	check(!strcmp(test_path_normal("C:."), "C:."));
	check(!strcmp(test_path_normal("C:/./"), "C:"));
	check(!strcmp(test_path_normal("C://a/"), "C:/a"));
	check(!strcmp(test_path_normal("ab:/c"), "ab:/c"));
	check(!strcmp(test_path_normal("./c:a"), "c:a"));
	check(!strcmp(test_path_normal(".//./c:/a/."), "c:/a"));
	check(!strcmp(test_path_normal("./c/a"), "c/a"));
	check(!strcmp(test_path_normal("a/c:b"), "a/c:b"));
	/* The root is "/", also with more than one "/". */
	check(!strcmp(test_path_normal("\\\\server\\share\\.\\a"),
		      "\\\\server\\share\\.\\a"));
	check(!strcmp(test_path_normal("//server//share/a/b"),
		      "/server/share/a/b"));
	check(!strcmp(test_path_normal("//server///share//"),
		      "/server/share"));
	check(!strcmp(test_path_normal("//server/share//./a"),
		      "/server/share/a"));
	check(!strcmp(test_path_normal("//./pipe/./a"), "/pipe/a"));
	check(!strcmp(test_path_normal("///a/b"), "/a/b"));
	check(!strcmp(test_path_normal("////a//b"), "/a/b"));
}

static void shorten(void)
{
	check(!strcmp(test_path_shorter("a\\..\\b"), "a\\..\\b"));
	/* "C:" and "C:a" are names, and a ".." removes them. */
	check(!strcmp(test_path_shorter("C:/a/../b"), "C:/b"));
	check(!strcmp(test_path_shorter("C:/a/.."), "C:"));
	check(!strcmp(test_path_shorter("C:a/../b"), "b"));
	check(!strcmp(test_path_shorter("//server/share/a/../b"),
		      "/server/share/b"));
	check(!strcmp(test_path_shorter("//server/share/a/.."),
		      "/server/share"));
	check(!strcmp(test_path_shorter("a/../C:b"), "C:b"));
	check(!strcmp(test_path_shorter("./C:a/../b"), "b"));
	check(!strcmp(test_path_shorter("./C:a/../../b"), "../b"));
	check(!strcmp(test_path_shorter("./C:a/../C:b"), "C:b"));
}

void test_path_sys(void)
{
	test("path/is_abs_posix", is_abs);
	test("path/dir_len_posix", dir_len);
	test("path/join_posix", join);
	test("path/normalize_posix", normalize);
	test("path/shorten_posix", shorten);
}
