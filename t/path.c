#include <stdio.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/path/path.h"
#include "bazo/sbuf/sbuf.h"
#include "path.h"
#include "test.h"

/*
 * The tests in this file give the same results on every system. The tests
 * for the paths that the systems read in different ways are in path_posix.c
 * and path_win.c. The build compiles one of the two, as it does for bazo.
 */

static void is_abs(void)
{
	check(bazo_path_is_abs("/"));
	check(bazo_path_is_abs("/a"));
	check(bazo_path_is_abs("//a"));
	check(!bazo_path_is_abs(""));
	check(!bazo_path_is_abs("a/b"));
	check(!bazo_path_is_abs("./a"));
	check(!bazo_path_is_abs("ab:/c"));
	check(!bazo_path_is_abs(":"));
}

const char *test_path_dir_of(const char *path)
{
	static char text[64];

	snprintf(text, sizeof(text), "%.*s", (int)bazo_path_dir_len(path),
		 path);
	return text;
}

static void dir_len(void)
{
	check(!strcmp(test_path_dir_of("a/b/c.o"), "a/b"));
	check(!strcmp(test_path_dir_of("./c.o"), "."));
	check(!strcmp(test_path_dir_of("a//c.o"), "a"));
	/* No directory part. */
	check(!strcmp(test_path_dir_of("c.o"), ""));
	check(!strcmp(test_path_dir_of(""), ""));
	/* A separator at the end does not count. */
	check(!strcmp(test_path_dir_of("a/b/"), "a"));
	check(!strcmp(test_path_dir_of("a//b//"), "a"));
	check(!strcmp(test_path_dir_of("a/"), ""));
	/* The root stays. */
	check(!strcmp(test_path_dir_of("/c.o"), "/"));
	check(!strcmp(test_path_dir_of("/a/c.o"), "/a"));
	check(!strcmp(test_path_dir_of("/a/"), "/"));
	check(!strcmp(test_path_dir_of("/"), "/"));
}

const char *test_path_joined(const char *dir, const char *path)
{
	static char text[64];
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_sbuf_addstr(&sb, dir));
	check(!bazo_path_join(&sb, path));
	check(sb.len == strlen(sb.buf));
	snprintf(text, sizeof(text), "%s", sb.buf);
	bazo_sbuf_release(&sb);
	return text;
}

static void join(void)
{
	check(!strcmp(test_path_joined("a", "b/c.o"), "a/b/c.o"));
	check(!strcmp(test_path_joined("a/", "b"), "a/b"));
	check(!strcmp(test_path_joined("/", "b"), "/b"));
	check(!strcmp(test_path_joined("a", "../b"), "a/../b"));
	check(!strcmp(test_path_joined("/:", "b"), "/:/b"));
	/* An empty directory, and an empty path. */
	check(!strcmp(test_path_joined("", "b"), "b"));
	check(!strcmp(test_path_joined("a", ""), "a"));
	check(!strcmp(test_path_joined("a/", ""), "a/"));
	check(!strcmp(test_path_joined("", ""), ""));
	/* An absolute path does not depend on the directory. */
	check(!strcmp(test_path_joined("a", "/b"), "/b"));
	check(!strcmp(test_path_joined("a/long/directory", "/"), "/"));
}

static void join_nomem(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	char big[101];

	memset(big, 'x', 100);
	big[100] = '\0';
	check(!bazo_path_join(&sb, "a"));
	test_fail_alloc(1);
	check(bazo_path_join(&sb, big) == BAZO_ENOMEM);
	check(sb.len == 1 && !strcmp(sb.buf, "a"));
	/* An absolute path, which would become the whole path. */
	big[0] = '/';
	test_fail_alloc(1);
	check(bazo_path_join(&sb, big) == BAZO_ENOMEM);
	check(sb.len == 1 && !strcmp(sb.buf, "a"));
	/* There is room for the path, but not for the separator too. */
	big[0] = 'x';
	big[sb.alloc - sb.len - 1] = '\0';
	test_fail_alloc(1);
	check(bazo_path_join(&sb, big) == BAZO_ENOMEM);
	check(sb.len == 1 && !strcmp(sb.buf, "a"));
	bazo_sbuf_release(&sb);
}

const char *test_path_normal(const char *path)
{
	static char text[64];
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_sbuf_addstr(&sb, path));
	bazo_path_normalize(&sb);
	check(sb.len == strlen(sb.buf));
	snprintf(text, sizeof(text), "%s", sb.buf);
	bazo_sbuf_release(&sb);
	return text;
}

const char *test_path_shorter(const char *path)
{
	static char text[64];
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_sbuf_addstr(&sb, path));
	bazo_path_shorten(&sb);
	check(sb.len == strlen(sb.buf) && sb.len <= strlen(path));
	snprintf(text, sizeof(text), "%s", sb.buf);
	bazo_sbuf_release(&sb);
	return text;
}

static void normalize(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* Names stay as they are written, on every system. */
	check(!strcmp(test_path_normal("a/B.c"), "a/B.c"));
	check(!strcmp(test_path_normal("\xC5\xA1/a\xC5\xA0"),
		      "\xC5\xA1/a\xC5\xA0"));
	/* One separator between two names, and none at the end. */
	check(!strcmp(test_path_normal("a//b///c"), "a/b/c"));
	check(!strcmp(test_path_normal("a/"), "a"));
	check(!strcmp(test_path_normal("a/b//"), "a/b"));
	/* No name ".". */
	check(!strcmp(test_path_normal("./a.c"), "a.c"));
	check(!strcmp(test_path_normal(".//././/a.c"), "a.c"));
	check(!strcmp(test_path_normal("a/./b/.//c"), "a/b/c"));
	check(!strcmp(test_path_normal("a/."), "a"));
	check(!strcmp(test_path_normal("a/./"), "a"));
	/* The path does not become empty. */
	check(!strcmp(test_path_normal("."), "."));
	check(!strcmp(test_path_normal(".//."), "."));
	check(!strcmp(test_path_normal(""), ""));
	/* The root stays. */
	check(!strcmp(test_path_normal("/"), "/"));
	check(!strcmp(test_path_normal("/./"), "/"));
	check(!strcmp(test_path_normal("/.//a/"), "/a"));
	/* Names that only start or end with ".", and "..". */
	check(!strcmp(test_path_normal(".a/b./..c/..."), ".a/b./..c/..."));
	check(!strcmp(test_path_normal("./../a/../b/.."), "../a/../b/.."));

	/* The bytes of an empty buffer are shared, so nothing is written. */
	bazo_path_normalize(&sb);
	check(sb.buf == bazo_sbuf_empty && !sb.len && !sb.buf[0]);
}

static void shorten(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* A name goes away with the ".." after it. */
	check(!strcmp(test_path_shorter("a/../b/c.o"), "b/c.o"));
	check(!strcmp(test_path_shorter("a/b/../c"), "a/c"));
	check(!strcmp(test_path_shorter("a/b/../../c"), "c"));
	check(!strcmp(test_path_shorter("a/../b/../c"), "c"));
	check(!strcmp(test_path_shorter("ab/cd/ef/../../gh"), "ab/gh"));
	/* Also in a path that is not in its normal form. */
	check(!strcmp(test_path_shorter(".//a/.//..//./b/"), "b"));
	/* A ".." without a name before it stays. */
	check(!strcmp(test_path_shorter("../a"), "../a"));
	check(!strcmp(test_path_shorter("../a/../../b"), "../../b"));
	check(!strcmp(test_path_shorter("a/../../b"), "../b"));
	/* The path does not become empty. */
	check(!strcmp(test_path_shorter("a/.."), "."));
	check(!strcmp(test_path_shorter("a/../"), "."));
	check(!strcmp(test_path_shorter("a/b/.."), "a"));
	check(!strcmp(test_path_shorter(".."), ".."));
	check(!strcmp(test_path_shorter(""), ""));
	/* The root stays. */
	check(!strcmp(test_path_shorter("/a/../b"), "/b"));
	check(!strcmp(test_path_shorter("/a/.."), "/"));
	check(!strcmp(test_path_shorter("/../a"), "/../a"));
	/* Names that only start or end with "." are names. */
	check(!strcmp(test_path_shorter("..a/../b../../.../../c"), "c"));
	check(!strcmp(test_path_shorter("a/..b/.c"), "a/..b/.c"));

	/* The bytes of an empty buffer are shared, so nothing is written. */
	bazo_path_shorten(&sb);
	check(sb.buf == bazo_sbuf_empty && !sb.len && !sb.buf[0]);
}

void test_path(void)
{
	test("path/is_abs", is_abs);
	test("path/dir_len", dir_len);
	test("path/join", join);
	test("path/join_nomem", join_nomem);
	test("path/normalize", normalize);
	test("path/shorten", shorten);
	test_path_sys();
}
