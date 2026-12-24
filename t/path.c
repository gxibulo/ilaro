#include <stdio.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/path/path.h"
#include "bazo/sbuf/sbuf.h"
#include "test.h"

/*
 * 1 when the program has path_win.c, or 0 when it has path_posix.c. The
 * build can use path_win.c on every system, see README.md. So the tests
 * ask the module, not the system.
 */
static int win(void)
{
	return bazo_path_is_abs("C:");
}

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
	check(bazo_path_is_abs("C:/a") == win());
	check(bazo_path_is_abs("C:a") == win());
	check(bazo_path_is_abs("\\a") == win());
	check(bazo_path_is_abs("\\\\server\\share") == win());
}

/* Return the directory part of path. */
static const char *dir_of(const char *path)
{
	static char text[64];

	snprintf(text, sizeof(text), "%.*s", (int)bazo_path_dir_len(path),
		 path);
	return text;
}

static void dir_len(void)
{
	check(!strcmp(dir_of("a/b/c.o"), "a/b"));
	check(!strcmp(dir_of("./c.o"), "."));
	check(!strcmp(dir_of("a//c.o"), "a"));
	/* No directory part. */
	check(!strcmp(dir_of("c.o"), ""));
	check(!strcmp(dir_of(""), ""));
	/* A separator at the end does not count. */
	check(!strcmp(dir_of("a/b/"), "a"));
	check(!strcmp(dir_of("a//b//"), "a"));
	check(!strcmp(dir_of("a/"), ""));
	/* The root stays. */
	check(!strcmp(dir_of("/c.o"), "/"));
	check(!strcmp(dir_of("/a/c.o"), "/a"));
	check(!strcmp(dir_of("/a/"), "/"));
	check(!strcmp(dir_of("/"), "/"));
}

static void dir_len_win(void)
{
	/* The bytes of the path do not change. */
	check(!strcmp(dir_of("a\\b/c.o"), "a\\b"));
	check(!strcmp(dir_of("a\\c.o"), win() ? "a" : ""));
	check(!strcmp(dir_of("a\\b\\"), win() ? "a" : ""));
	/* A drive. */
	check(!strcmp(dir_of("C:\\a\\c.o"), win() ? "C:\\a" : ""));
	check(!strcmp(dir_of("C:\\c.o"), win() ? "C:\\" : ""));
	check(!strcmp(dir_of("C:/c.o"), win() ? "C:/" : "C:"));
	check(!strcmp(dir_of("C://c.o"), win() ? "C:/" : "C:"));
	check(!strcmp(dir_of("C:/"), win() ? "C:/" : ""));
	check(!strcmp(dir_of("C:c.o"), win() ? "C:" : ""));
	check(!strcmp(dir_of("C:a/c.o"), "C:a"));
	/* A share on a server. */
	check(!strcmp(dir_of("//server/share/a/c.o"), "//server/share/a"));
	check(!strcmp(dir_of("//server/share/c.o"),
		      win() ? "//server/share/" : "//server/share"));
	check(!strcmp(dir_of("//server/share"),
		      win() ? "//server/share" : "//server"));
	check(!strcmp(dir_of("\\\\server\\\\share\\\\c.o"),
		      win() ? "\\\\server\\\\share\\" : ""));
	check(!strcmp(dir_of("//server"), win() ? "//server" : "/"));
	check(!strcmp(dir_of("//"), win() ? "//" : "/"));
}

/* Return the path that bazo_path_join() makes from dir and path. */
static const char *joined(const char *dir, const char *path)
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
	check(!strcmp(joined("a", "b/c.o"), "a/b/c.o"));
	check(!strcmp(joined("a/", "b"), "a/b"));
	check(!strcmp(joined("/", "b"), "/b"));
	check(!strcmp(joined("a", "../b"), "a/../b"));
	check(!strcmp(joined("/:", "b"), "/:/b"));
	/* An empty directory, and an empty path. */
	check(!strcmp(joined("", "b"), "b"));
	check(!strcmp(joined("a", ""), "a"));
	check(!strcmp(joined("a/", ""), "a/"));
	check(!strcmp(joined("", ""), ""));
	/* An absolute path does not depend on the directory. */
	check(!strcmp(joined("a", "/b"), "/b"));
	check(!strcmp(joined("a/long/directory", "/"), "/"));
}

static void join_win(void)
{
	check(!strcmp(joined("a\\", "b"), win() ? "a\\b" : "a\\/b"));
	check(!strcmp(joined("a", "\\b"), win() ? "\\b" : "a/\\b"));
	check(!strcmp(joined("a", "C:/b"), win() ? "C:/b" : "a/C:/b"));
	check(!strcmp(joined("a", "C:b"), win() ? "C:b" : "a/C:b"));
	check(!strcmp(joined("C:/", "b"), "C:/b"));
	/* "C:" is the current directory of the drive, not its root. */
	check(!strcmp(joined("C:", "b"), win() ? "C:b" : "C:/b"));
	check(!strcmp(joined("C:a", "b"), "C:a/b"));
	check(!strcmp(joined("//server/share", "b"), "//server/share/b"));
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

/* Return the normal form of path. */
static const char *normal(const char *path)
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

/* The path without "a/..". It is valid until the next call. */
static const char *shorter(const char *path)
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
	check(!strcmp(normal("a/B.c"), "a/B.c"));
	check(!strcmp(normal("\xC5\xA1/a\xC5\xA0"), "\xC5\xA1/a\xC5\xA0"));
	/* One separator between two names, and none at the end. */
	check(!strcmp(normal("a//b///c"), "a/b/c"));
	check(!strcmp(normal("a/"), "a"));
	check(!strcmp(normal("a/b//"), "a/b"));
	/* No name ".". */
	check(!strcmp(normal("./a.c"), "a.c"));
	check(!strcmp(normal(".//././/a.c"), "a.c"));
	check(!strcmp(normal("a/./b/.//c"), "a/b/c"));
	check(!strcmp(normal("a/."), "a"));
	check(!strcmp(normal("a/./"), "a"));
	/* The path does not become empty. */
	check(!strcmp(normal("."), "."));
	check(!strcmp(normal(".//."), "."));
	check(!strcmp(normal(""), ""));
	/* The root stays. */
	check(!strcmp(normal("/"), "/"));
	check(!strcmp(normal("/./"), "/"));
	check(!strcmp(normal("/.//a/"), "/a"));
	/* Names that only start or end with ".", and "..". */
	check(!strcmp(normal(".a/b./..c/..."), ".a/b./..c/..."));
	check(!strcmp(normal("./../a/../b/.."), "../a/../b/.."));

	/* The bytes of an empty buffer are shared, so nothing is written. */
	bazo_path_normalize(&sb);
	check(sb.buf == bazo_sbuf_empty && !sb.len && !sb.buf[0]);
}

static void normalize_win(void)
{
	check(!strcmp(normal("c:\\src\\A.c"),
		      win() ? "C:/src/A.c" : "c:\\src\\A.c"));
	check(!strcmp(normal(".\\a\\.\\b\\"),
		      win() ? "a/b" : ".\\a\\.\\b\\"));
	/* A drive. */
	check(!strcmp(normal("a:b"), win() ? "A:b" : "a:b"));
	check(!strcmp(normal("z:./b"), win() ? "Z:b" : "z:./b"));
	check(!strcmp(normal("C:."), win() ? "C:" : "C:."));
	check(!strcmp(normal("C:/./"), win() ? "C:/" : "C:"));
	check(!strcmp(normal("C://a/"), "C:/a"));
	check(!strcmp(normal("ab:/c"), "ab:/c"));
	/* "c:a" is on a drive, but "./c:a" is not. */
	check(!strcmp(normal("./c:a"), win() ? "./c:a" : "c:a"));
	check(!strcmp(normal(".//./c:/a/."), win() ? "./c:/a" : "c:/a"));
	check(!strcmp(normal("./c/a"), "c/a"));
	check(!strcmp(normal("a/c:b"), "a/c:b"));
	/* A share on a server, and a device. */
	check(!strcmp(normal("\\\\server\\share\\.\\a"),
		      win() ? "//server/share/a" :
			      "\\\\server\\share\\.\\a"));
	check(!strcmp(normal("//server//share/a/b"),
		      win() ? "//server/share/a/b" : "/server/share/a/b"));
	check(!strcmp(normal("//server///share//"),
		      win() ? "//server/share/" : "/server/share"));
	check(!strcmp(normal("//server/share//./a"),
		      win() ? "//server/share/a" : "/server/share/a"));
	check(!strcmp(normal("//./pipe/./a"),
		      win() ? "//./pipe/a" : "/pipe/a"));
	/* No server. It must not become the server "a". */
	check(!strcmp(normal("///a/b"), win() ? "///a/b" : "/a/b"));
	check(!strcmp(normal("////a//b"), win() ? "///a/b" : "/a/b"));
}

static void shorten(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* A name goes away with the ".." after it. */
	check(!strcmp(shorter("a/../b/c.o"), "b/c.o"));
	check(!strcmp(shorter("a/b/../c"), "a/c"));
	check(!strcmp(shorter("a/b/../../c"), "c"));
	check(!strcmp(shorter("a/../b/../c"), "c"));
	check(!strcmp(shorter("ab/cd/ef/../../gh"), "ab/gh"));
	/* Also in a path that is not in its normal form. */
	check(!strcmp(shorter(".//a/.//..//./b/"), "b"));
	/* A ".." without a name before it stays. */
	check(!strcmp(shorter("../a"), "../a"));
	check(!strcmp(shorter("../a/../../b"), "../../b"));
	check(!strcmp(shorter("a/../../b"), "../b"));
	/* The path does not become empty. */
	check(!strcmp(shorter("a/.."), "."));
	check(!strcmp(shorter("a/../"), "."));
	check(!strcmp(shorter("a/b/.."), "a"));
	check(!strcmp(shorter(".."), ".."));
	check(!strcmp(shorter(""), ""));
	/* The root stays. */
	check(!strcmp(shorter("/a/../b"), "/b"));
	check(!strcmp(shorter("/a/.."), "/"));
	check(!strcmp(shorter("/../a"), "/../a"));
	/* Names that only start or end with "." are names. */
	check(!strcmp(shorter("..a/../b../../.../../c"), "c"));
	check(!strcmp(shorter("a/..b/.c"), "a/..b/.c"));

	/* The bytes of an empty buffer are shared, so nothing is written. */
	bazo_path_shorten(&sb);
	check(sb.buf == bazo_sbuf_empty && !sb.len && !sb.buf[0]);
}

static void shorten_win(void)
{
	check(!strcmp(shorter("a\\..\\b"), win() ? "b" : "a\\..\\b"));
	/* The root stays. */
	check(!strcmp(shorter("C:/a/../b"), "C:/b"));
	check(!strcmp(shorter("C:/a/.."), win() ? "C:/" : "C:"));
	check(!strcmp(shorter("C:a/../b"), win() ? "C:b" : "b"));
	check(!strcmp(shorter("//server/share/a/../b"),
		      win() ? "//server/share/b" : "/server/share/b"));
	check(!strcmp(shorter("//server/share/a/.."),
		      win() ? "//server/share/" : "/server/share"));
	/* "C:b" is on a drive, but "a/../C:b" is not. */
	check(!strcmp(shorter("a/../C:b"), win() ? "./C:b" : "C:b"));
	check(!strcmp(shorter("./C:a/../b"), "b"));
	check(!strcmp(shorter("./C:a/../../b"), "../b"));
	check(!strcmp(shorter("./C:a/../C:b"), win() ? "./C:b" : "C:b"));
}

void test_path(void)
{
	test("path/is_abs", is_abs);
	test("path/dir_len", dir_len);
	test("path/dir_len_win", dir_len_win);
	test("path/join", join);
	test("path/join_win", join_win);
	test("path/join_nomem", join_nomem);
	test("path/normalize", normalize);
	test("path/normalize_win", normalize_win);
	test("path/shorten", shorten);
	test("path/shorten_win", shorten_win);
}
