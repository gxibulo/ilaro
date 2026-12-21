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

void test_io(void)
{
	test("io/print", print);
	test("io/read_file", read_file);
	test("io/write_file", write_file);
	test("io/stat_file", stat_file);
}
