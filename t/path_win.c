#include <string.h>

#include "bazo/path/path.h"
#include "path.h"
#include "test.h"

/*
 * The tests for the path rules of Windows: "\" separates names too, and a
 * path can start with a drive or with a share on a server. They run only on
 * Windows. path_posix.c has the same paths with the results of the other
 * systems.
 */

static void is_abs(void)
{
	check(bazo_path_is_abs("C:/a"));
	check(bazo_path_is_abs("C:a"));
	check(bazo_path_is_abs("\\a"));
	check(bazo_path_is_abs("\\\\server\\share"));
}

static void dir_len(void)
{
	/* The bytes of the path do not change. */
	check(!strcmp(test_path_dir_of("a\\b/c.o"), "a\\b"));
	check(!strcmp(test_path_dir_of("a\\c.o"), "a"));
	check(!strcmp(test_path_dir_of("a\\b\\"), "a"));
	/* A drive. */
	check(!strcmp(test_path_dir_of("C:\\a\\c.o"), "C:\\a"));
	check(!strcmp(test_path_dir_of("C:\\c.o"), "C:\\"));
	check(!strcmp(test_path_dir_of("C:/c.o"), "C:/"));
	check(!strcmp(test_path_dir_of("C://c.o"), "C:/"));
	check(!strcmp(test_path_dir_of("C:/"), "C:/"));
	check(!strcmp(test_path_dir_of("C:c.o"), "C:"));
	check(!strcmp(test_path_dir_of("C:a/c.o"), "C:a"));
	/* A share on a server. */
	check(!strcmp(test_path_dir_of("//server/share/a/c.o"),
		      "//server/share/a"));
	check(!strcmp(test_path_dir_of("//server/share/c.o"),
		      "//server/share/"));
	check(!strcmp(test_path_dir_of("//server/share"), "//server/share"));
	check(!strcmp(test_path_dir_of("\\\\server\\\\share\\\\c.o"),
		      "\\\\server\\\\share\\"));
	check(!strcmp(test_path_dir_of("//server"), "//server"));
	check(!strcmp(test_path_dir_of("//"), "//"));
}

static void join(void)
{
	check(!strcmp(test_path_joined("a\\", "b"), "a\\b"));
	check(!strcmp(test_path_joined("a", "\\b"), "\\b"));
	check(!strcmp(test_path_joined("a", "C:/b"), "C:/b"));
	check(!strcmp(test_path_joined("a", "C:b"), "C:b"));
	check(!strcmp(test_path_joined("C:/", "b"), "C:/b"));
	/* "C:" is the current directory of the drive, not its root. */
	check(!strcmp(test_path_joined("C:", "b"), "C:b"));
	check(!strcmp(test_path_joined("C:a", "b"), "C:a/b"));
	check(!strcmp(test_path_joined("//server/share", "b"),
		      "//server/share/b"));
}

static void normalize(void)
{
	check(!strcmp(test_path_normal("c:\\src\\A.c"), "C:/src/A.c"));
	check(!strcmp(test_path_normal(".\\a\\.\\b\\"), "a/b"));
	/* A drive. */
	check(!strcmp(test_path_normal("a:b"), "A:b"));
	check(!strcmp(test_path_normal("z:./b"), "Z:b"));
	check(!strcmp(test_path_normal("C:."), "C:"));
	check(!strcmp(test_path_normal("C:/./"), "C:/"));
	check(!strcmp(test_path_normal("C://a/"), "C:/a"));
	check(!strcmp(test_path_normal("ab:/c"), "ab:/c"));
	/* "c:a" is on a drive, but "./c:a" is not. */
	check(!strcmp(test_path_normal("./c:a"), "./c:a"));
	check(!strcmp(test_path_normal(".//./c:/a/."), "./c:/a"));
	check(!strcmp(test_path_normal("./c/a"), "c/a"));
	check(!strcmp(test_path_normal("a/c:b"), "a/c:b"));
	/* A share on a server, and a device. */
	check(!strcmp(test_path_normal("\\\\server\\share\\.\\a"),
		      "//server/share/a"));
	check(!strcmp(test_path_normal("//server//share/a/b"),
		      "//server/share/a/b"));
	check(!strcmp(test_path_normal("//server///share//"),
		      "//server/share/"));
	check(!strcmp(test_path_normal("//server/share//./a"),
		      "//server/share/a"));
	check(!strcmp(test_path_normal("//./pipe/./a"), "//./pipe/a"));
	/* No server. It must not become the server "a". */
	check(!strcmp(test_path_normal("///a/b"), "///a/b"));
	check(!strcmp(test_path_normal("////a//b"), "///a/b"));
}

static void shorten(void)
{
	check(!strcmp(test_path_shorter("a\\..\\b"), "b"));
	/* The root stays. */
	check(!strcmp(test_path_shorter("C:/a/../b"), "C:/b"));
	check(!strcmp(test_path_shorter("C:/a/.."), "C:/"));
	check(!strcmp(test_path_shorter("C:a/../b"), "C:b"));
	check(!strcmp(test_path_shorter("//server/share/a/../b"),
		      "//server/share/b"));
	check(!strcmp(test_path_shorter("//server/share/a/.."),
		      "//server/share/"));
	/* "C:b" is on a drive, but "a/../C:b" is not. */
	check(!strcmp(test_path_shorter("a/../C:b"), "./C:b"));
	check(!strcmp(test_path_shorter("./C:a/../b"), "b"));
	check(!strcmp(test_path_shorter("./C:a/../../b"), "../b"));
	check(!strcmp(test_path_shorter("./C:a/../C:b"), "./C:b"));
}

void test_path_sys(void)
{
	test("path/is_abs_win", is_abs);
	test("path/dir_len_win", dir_len);
	test("path/join_win", join);
	test("path/normalize_win", normalize);
	test("path/shorten_win", shorten);
}
