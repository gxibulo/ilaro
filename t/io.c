#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"
#include "test.h"

/* Write s to the file test-io.tmp in the current directory. */
static void make(const char *s)
{
	FILE *fp;

	check(!bazo_fopen(&fp, "test-io.tmp", "w"));
	check(!bazo_fputs(fp, s));
	fclose(fp);
}

static void print(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	FILE *fp;

	check(!bazo_fopen(&fp, "test-io.tmp", "w"));
	check(!bazo_fprintf(fp, "%s=%d\n", "x", 42));
	check(!bazo_fputs(fp, "\xC5\xA1\n"));
	fclose(fp);
	/* Binary mode: "\n" is not written as "\r\n" on Windows. */
	check(!bazo_read_file("test-io.tmp", &sb));
	check(!strcmp(sb.buf, "x=42\n\xC5\xA1\n"));
	bazo_sbuf_release(&sb);
	remove("test-io.tmp");
}

static void read_file(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	char big[10001];

	make("abc");
	/* The bytes are added at the end. */
	check(!bazo_sbuf_addstr(&sb, "old:"));
	check(!bazo_read_file("test-io.tmp", &sb));
	check(sb.len == 7 && !strcmp(sb.buf, "old:abc"));
	/* On an error, the buffer keeps its length. */
	check(bazo_read_file("test-io.missing", &sb) == BAZO_ENOENT);
	check(sb.len == 7 && !strcmp(sb.buf, "old:abc"));
	/* A directory: fread() fails on Linux, and _wfopen() on Windows. */
	check(bazo_read_file(".", &sb) < 0);
	check(sb.len == 7 && !strcmp(sb.buf, "old:abc"));
	/*
	 * Memory runs out after the bytes of a large file were read. On
	 * Windows, it runs out already for the path.
	 */
	memset(big, 'x', 10000);
	big[10000] = '\0';
	make(big);
	test_fail_alloc(1);
	check(bazo_read_file("test-io.tmp", &sb) == BAZO_ENOMEM);
	check(sb.len == 7 && !strcmp(sb.buf, "old:abc"));
	bazo_sbuf_release(&sb);
	remove("test-io.tmp");
}

static void read_stream(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	FILE *fp;

	make("one\ntwo\n");
	check(!bazo_fopen(&fp, "test-io.tmp", "r"));
	check(!bazo_sbuf_addstr(&sb, "rest:"));
	test_fail_alloc(1);
	check(bazo_read_stream(fp, &sb) == BAZO_ENOMEM);
	check(!strcmp(sb.buf, "rest:"));
	/* Only what the caller did not read yet. The stream stays open. */
	check(fgetc(fp) == 'o');
	check(!bazo_read_stream(fp, &sb) && !strcmp(sb.buf, "rest:ne\ntwo\n"));
	check(!bazo_read_stream(fp, &sb) && !strcmp(sb.buf, "rest:ne\ntwo\n"));
	fclose(fp);
	bazo_sbuf_release(&sb);
	remove("test-io.tmp");
}

static void write_file(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!bazo_write_file("test-io.tmp", "a\nb\0c", 5));
	/* Binary mode: "\n" is not written as "\r\n" on Windows. */
	check(!bazo_read_file("test-io.tmp", &sb));
	check(sb.len == 5 && !memcmp(sb.buf, "a\nb\0c", 5));
	/* The file is replaced, also by a file without bytes. */
	check(!bazo_write_file("test-io.tmp", "x", 1));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-io.tmp", &sb) && !strcmp(sb.buf, "x"));
	check(!bazo_write_file("test-io.tmp", NULL, 0));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-io.tmp", &sb) && !sb.len);
	/* A directory that does not exist, and a path that is a directory. */
	check(bazo_write_file("test-io.missing/x", "x", 1) == BAZO_ENOENT);
	check(bazo_write_file(".", "x", 1) < 0);
	bazo_sbuf_release(&sb);
	remove("test-io.tmp");
}

static void stat_file(void)
{
	time_t now = time(NULL);
	struct bazo_stat st;

	make("abc");
	check(!bazo_stat("test-io.tmp", &st));
	check(st.type == BAZO_STAT_FILE && st.size == 3);
	/* Within a day of now: checks the 1601 start of Windows file times. */
	check(st.mtime.sec > now - 86400 && st.mtime.sec < now + 86400);
	check(st.mtime.nsec >= 0 && st.mtime.nsec <= 999999999);
	check(!bazo_stat(".", &st) && st.type == BAZO_STAT_DIR);
	check(bazo_stat("test-io.missing", &st) == BAZO_ENOENT);
	remove("test-io.tmp");
}

/* The result of bazo_same_file(): 1 or 0, or its error. */
static int is_same(const char *a, const char *b)
{
	int same = 7;
	int err = bazo_same_file(a, b, &same);

	/* On an error, the result does not change. */
	check(err ? same == 7 : same == 0 || same == 1);
	return err ? err : same;
}

static void same_file(void)
{
	int n;
	int ret;

	make("abc");
	check(!bazo_mkdir("test-io.dir"));
	check(!bazo_write_file("test-io.dir/f", "abc", 3));
	/* One file, with the same path and with other paths. */
	check(is_same("test-io.tmp", "test-io.tmp") == 1);
	check(is_same("test-io.tmp", ".//test-io.tmp") == 1);
	check(is_same("test-io.dir/../test-io.tmp", "test-io.tmp") == 1);
	/* Two files with the same content, and a file and a directory. */
	check(is_same("test-io.tmp", "test-io.dir/f") == 0);
	check(is_same("test-io.dir", "test-io.dir/f") == 0);
	/* Directories. */
	check(is_same(".", "test-io.dir/..") == 1);
	check(is_same("test-io.dir", ".") == 0);
	/* One of the two does not exist. */
	check(is_same("test-io.missing", "test-io.tmp") == BAZO_ENOENT);
	check(is_same("test-io.tmp", "test-io.missing") == BAZO_ENOENT);
	/* Only Windows needs memory: one block for each path. */
	for (n = 1; n <= 2; n++) {
		test_fail_alloc(n);
		ret = is_same("test-io.tmp", "test-io.tmp");
		test_fail_alloc(0);
		check(ret == 1 || ret == BAZO_ENOMEM);
	}
	check(!bazo_remove("test-io.dir/f"));
	check(!bazo_remove("test-io.dir"));
	remove("test-io.tmp");
}

static void file_id(void)
{
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	int err = 0;
	int n;

	make("abc");
	check(!bazo_mkdir("test-io.dir"));
	check(!bazo_write_file("test-io.dir/f", "abc", 3));
	/* The text is added at the end. */
	check(!bazo_sbuf_addstr(&a, "id "));
	check(!bazo_file_id("test-io.tmp", &a));
	check(a.len > 3 && !strncmp(a.buf, "id ", 3));
	/* Another path of the same file. */
	check(!bazo_file_id("test-io.dir/..//test-io.tmp", &b));
	check(!strcmp(a.buf + 3, b.buf));
	/* Another file with the same content, and a directory. */
	bazo_sbuf_setlen(&b, 0);
	check(!bazo_file_id("test-io.dir/f", &b) && b.len);
	check(strcmp(a.buf + 3, b.buf));
	bazo_sbuf_setlen(&a, 0);
	check(!bazo_file_id("test-io.dir", &a) && strcmp(a.buf, b.buf));
	bazo_sbuf_setlen(&b, 0);
	check(!bazo_file_id("test-io.dir/../test-io.dir/", &b));
	check(!strcmp(a.buf, b.buf));
	/* On an error, the buffer does not change. */
	check(bazo_file_id("test-io.missing", &a) == BAZO_ENOENT);
	check(!strcmp(a.buf, b.buf));
	/* Windows also needs memory for the path. */
	bazo_sbuf_release(&a);
	for (n = 1; n < 10; n++) {
		test_fail_alloc(n);
		err = bazo_file_id("test-io.dir", &a);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == BAZO_ENOMEM && !a.len);
	}
	check(n > 1 && !err && !strcmp(a.buf, b.buf));
	check(!bazo_remove("test-io.dir/f"));
	check(!bazo_remove("test-io.dir"));
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
	remove("test-io.tmp");
}

static int is_dir(const char *path)
{
	struct bazo_stat st;

	return !bazo_stat(path, &st) && st.type == BAZO_STAT_DIR;
}

static void make_dir(void)
{
	check(!bazo_mkdir("test-io.dir"));
	check(is_dir("test-io.dir"));
	check(bazo_mkdir("test-io.dir") == BAZO_EEXIST);
	/* The parent does not exist. */
	check(bazo_mkdir("test-io.dir/a/b") == BAZO_ENOENT);
	check(!bazo_remove("test-io.dir"));
}

static void make_dirs(void)
{
	struct bazo_stat st;

	check(!bazo_mkdirs("test-io.dir/a//b/./c/"));
	check(is_dir("test-io.dir/a/b/c"));
	/* The directory exists already. */
	check(!bazo_mkdirs("test-io.dir/a/b/c"));
	check(!bazo_mkdirs("test-io.dir/a"));
	check(!bazo_mkdirs("."));
	check(!bazo_mkdirs("/"));
	check(!bazo_mkdirs(""));
	/* A file is in the way. */
	check(!bazo_write_file("test-io.dir/f", "x", 1));
	check(bazo_mkdirs("test-io.dir/f") == BAZO_EEXIST);
	check(bazo_mkdirs("test-io.dir/f/a") == BAZO_ENOTDIR);
	check(bazo_mkdirs("test-io.dir/f/a/b") == BAZO_ENOTDIR);
	/* Memory runs out before the first directory is made. */
	test_fail_alloc(1);
	check(bazo_mkdirs("test-io.dir/m/n") == BAZO_ENOMEM);
	check(bazo_stat("test-io.dir/m", &st) == BAZO_ENOENT);

	check(!bazo_remove("test-io.dir/f"));
	check(!bazo_remove("test-io.dir/a/b/c"));
	check(!bazo_remove("test-io.dir/a/b"));
	check(!bazo_remove("test-io.dir/a"));
	check(!bazo_remove("test-io.dir"));
}

static void remove_path(void)
{
	struct bazo_stat st;

	make("abc");
	check(!bazo_remove("test-io.tmp"));
	check(bazo_stat("test-io.tmp", &st) == BAZO_ENOENT);
	check(bazo_remove("test-io.tmp") == BAZO_ENOENT);
	/* A directory must be empty. */
	check(!bazo_mkdir("test-io.dir"));
	check(!bazo_write_file("test-io.dir/f", "x", 1));
	check(bazo_remove("test-io.dir") == BAZO_ENOTEMPTY);
	check(!bazo_remove("test-io.dir/f"));
	check(!bazo_remove("test-io.dir"));
	check(bazo_stat("test-io.dir", &st) == BAZO_ENOENT);
}

void test_io(void)
{
	test("io/print", print);
	test("io/read_stream", read_stream);
	test("io/read_file", read_file);
	test("io/write_file", write_file);
	test("io/stat_file", stat_file);
	test("io/same_file", same_file);
	test("io/file_id", file_id);
	test("io/mkdir", make_dir);
	test("io/mkdirs", make_dirs);
	test("io/remove", remove_path);
}
