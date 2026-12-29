#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/path/path.h"
#include "bazo/proc/internal.h"
#include "bazo/proc/proc.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "test.h"

/* The arguments of a child, see test_proc_child(). */
#define CHILD(...) { test_program, "--child", __VA_ARGS__, NULL }

/* 1 on Windows. path can have the Windows rules on Linux, so ask proc. */
static int win(void)
{
	return bazo_proc_path_sep == ';';
}

/* Run a child with some changes, and with the streams of the caller. */
static int again(char **argv, const char *change)
{
	const char *args[16] = CHILD(NULL);
	const char *env[] = { change, NULL };
	struct bazo_proc proc = BAZO_PROC_INIT;
	int st = 99;
	int i;

	for (i = 0; argv[i] && i < 13; i++)
		args[i + 2] = argv[i];
	proc.argv = args;
	proc.env = env;
	return bazo_proc_run(&proc, &st) ? 98 : st;
}

/* A program with many commands. argv[0] is the command. */
int test_proc_child(int argc, char **argv)
{
	const char *cmd = argc ? argv[0] : "";
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_svec sv = BAZO_SVEC_INIT;
	const char *both[] = CHILD("both");
	char path[32];
	size_t n;
	int same;
	int st = 99;
	int c;
	int i;

	if (!strcmp(cmd, "exit"))
		return atoi(argv[1]);
	if (!strcmp(cmd, "raise"))
		return raise(SIGTERM);
	/* Print the arguments. */
	if (!strcmp(cmd, "args")) {
		for (i = 1; i < argc; i++)
			printf("[%s]", argv[i]);
		return 0;
	}
	/* Print the values of variables. */
	if (!strcmp(cmd, "env")) {
		for (i = 1; i < argc; i++)
			printf("%s;", getenv(argv[i]) ? getenv(argv[i]) : "-");
		return 0;
	}
	/* Print the entries of the environment that start with "BAZO_". */
	if (!strcmp(cmd, "entries")) {
		i = bazo_proc_environ(&sv);
		for (n = 0; n < sv.nr; n++)
			if (!strncmp(sv.v[n], "BAZO_", 5))
				printf("%s;", sv.v[n]);
		bazo_svec_release(&sv);
		return i != 0;
	}
	/* Copy stdin to stdout. */
	if (!strcmp(cmd, "cat")) {
		while ((c = getchar()) != EOF)
			putchar(c);
		return 0;
	}
	/* Copy a file to stdout. */
	if (!strcmp(cmd, "file")) {
		i = bazo_read_file(argv[1], &sb);
		fwrite(sb.buf, 1, sb.len, stdout);
		bazo_sbuf_release(&sb);
		return i != 0;
	}
	/* Write N bytes. */
	if (!strcmp(cmd, "many")) {
		for (i = 0; i < atoi(argv[1]); i++)
			putchar('a' + i % 26);
		return 0;
	}
	if (!strcmp(cmd, "both")) {
		fputs("out\n", stdout);
		fflush(stdout);
		fputs("err\n", stderr);
		return 0;
	}
	/* Fail when this program has the file open. Linux has /dev/fd. */
	if (!strcmp(cmd, "isopen")) {
		for (i = 3; i < 64; i++) {
			snprintf(path, sizeof(path), "/dev/fd/%d", i);
			if (!bazo_same_file(path, argv[1], &same) && same)
				return 1;
		}
		return 0;
	}
	/* Run a child with a change of the environment, in "<" and ">". */
	if (!strcmp(cmd, "with")) {
		printf("<");
		i = again(argv + 2, argv[1]);
		printf(">");
		return i;
	}
	/* Print the exit code of a child. */
	if (!strcmp(cmd, "status")) {
		printf("%d", again(argv + 1, "BAZO_A"));
		return 0;
	}
	/* Ignore SIGCHLD and run a child. Its exit code is lost. */
	if (!strcmp(cmd, "nochld")) {
#ifdef SIGCHLD
		signal(SIGCHLD, SIG_IGN);
#endif
		again(argv + 1, "BAZO_A");
		return 0;
	}
	/* Run "both" with stdout and stderr in the wrong places. */
	if (!strcmp(cmd, "swap")) {
		proc.argv = both;
		proc.out = stderr;
		proc.err = stdout;
		return bazo_proc_run(&proc, &st) ? 98 : st;
	}
	return 97;
}

/*
 * Run a program and get its stdout in sb. Return its exit code, or an error
 * code, which is negative.
 */
static int get(struct bazo_proc *proc, const char *const *argv,
	       struct bazo_sbuf *sb)
{
	int st = 99;
	int err;

	bazo_sbuf_setlen(sb, 0);
	proc->argv = argv;
	err = bazo_proc_capture(proc, sb, &st);
	/* On an error, the status does not change. */
	check(!err || st == 99);
	return err ? err : st;
}

/* Run a program without any stream. */
static int run(struct bazo_proc *proc, const char *const *argv)
{
	int st = 99;
	int err;

	proc->argv = argv;
	proc->in = BAZO_PROC_DEVNULL;
	proc->out = BAZO_PROC_DEVNULL;
	proc->err = BAZO_PROC_DEVNULL;
	err = bazo_proc_run(proc, &st);
	check(!err || st == 99);
	return err ? err : st;
}

static void status(void)
{
	const char *zero[] = CHILD("exit", "0");
	const char *seven[] = CHILD("exit", "7");
	const char *max[] = CHILD("exit", "255");
	const char *sig[] = CHILD("raise");
	struct bazo_proc proc = BAZO_PROC_INIT;

	check(run(&proc, zero) == 0);
	check(run(&proc, seven) == 7);
	check(run(&proc, max) == 255);
	/* 128 + SIGTERM. Windows has no signals: raise() exits with 3. */
	check(run(&proc, sig) == (win() ? 3 : 143));
}

/* A caller that ignores SIGCHLD starts a program that starts a program. */
static void sigchld(void)
{
	const char *argv[] = CHILD("nochld", "status", "exit", "7");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(get(&proc, argv, &sb) == 0 && !strcmp(sb.buf, "7"));
	bazo_sbuf_release(&sb);
}

static void errors(void)
{
	const char *zero[] = CHILD("exit", "0");
	const char *none[] = { NULL };
	const char *empty[] = { "", NULL };
	const char *name[] = { "test-proc.missing", NULL };
	const char *path[] = { "./test-proc.missing", NULL };
	const char *batch[] = { "./test-proc.missing.bat", NULL };
	const char *dir[] = { "./test-proc.dir", NULL };
	const char *text[] = { "test-proc.dir/x.bat", NULL };
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int st = 99;
	int i;

	check(run(&proc, empty) == BAZO_ENOENT);
	check(run(&proc, name) == BAZO_ENOENT);
	check(run(&proc, path) == BAZO_ENOENT);
	check(run(&proc, batch) == BAZO_ENOENT);
	/* Files that are not programs. */
	check(!bazo_mkdirs("test-proc.dir"));
	check(!bazo_write_file("test-proc.dir/x.bat", "exit\n", 5));
	check(run(&proc, dir) < 0);
	check(run(&proc, text) == (win() ? BAZO_ENOEXEC : BAZO_EACCES));
	/*
	 * A start that fails closes its pipes. No system lets a program have
	 * as many files open as these are, except when its user changed it.
	 */
	proc.argv = path;
	for (i = 0; i < 400; i++) {
		proc.in = BAZO_PROC_PIPE;
		proc.out = BAZO_PROC_PIPE;
		proc.err = BAZO_PROC_PIPE;
		if (bazo_proc_start(&proc) != BAZO_ENOENT)
			break;
	}
	check(i == 400 && proc.in == BAZO_PROC_PIPE);
	/* The directory of the program has another code than the program. */
	proc.dir = "test-proc.missing";
	check(run(&proc, zero) == BAZO_ENOTDIR);
	check(run(&proc, name) == BAZO_ENOTDIR);
	proc.dir = "test-proc.dir/x.bat";
	check(run(&proc, zero) == BAZO_ENOTDIR);
	proc.dir = NULL;
	/* Wrong use. */
	check(run(&proc, NULL) == BAZO_EINVAL);
	check(run(&proc, none) == BAZO_EINVAL);
	proc.argv = zero;
	proc.in = BAZO_PROC_STDOUT;
	check(bazo_proc_start(&proc) == BAZO_EINVAL);
	proc.in = NULL;
	proc.out = BAZO_PROC_STDOUT;
	check(bazo_proc_start(&proc) == BAZO_EINVAL);
	/* Nobody would read the pipe. */
	proc.out = BAZO_PROC_PIPE;
	check(bazo_proc_run(&proc, &st) == BAZO_EINVAL);
	proc.out = NULL;
	proc.err = BAZO_PROC_PIPE;
	check(bazo_proc_capture(&proc, &sb, &st) == BAZO_EINVAL);
	proc.err = NULL;
	/* Not started, and started twice. */
	check(bazo_proc_wait(&proc, &st) == BAZO_EINVAL);
	check(!bazo_proc_start(&proc));
	check(bazo_proc_start(&proc) == BAZO_EINVAL);
	check(st == 99 && !bazo_proc_wait(&proc, &st) && st == 0);
	check(bazo_proc_wait(&proc, &st) == BAZO_EINVAL);
	bazo_sbuf_release(&sb);
	remove("test-proc.dir/x.bat");
	check(!bazo_remove("test-proc.dir"));
}

static void args(void)
{
	static const char *const list[] = {
		"", " ", "a b", "\t", "a\nb", "\xC5\xA1",
		/* What is special in a command line of Windows. */
		"\"", "\"\"", "a\"b", "a \"b\" c", "-DNAME=\"a b\"",
		"\\", "\\\\", "a\\b", "a\\", "a b\\", "a b\\\\", "\\\"",
		"a\\\"b", "a \\\\\"b", "C:\\a b\\", "\\\\server\\share",
		/* What is special in a shell. */
		"*", "?", "*.c", "'", "$HOME", "%PATH%", "^&|<>()", "{a,b}",
		"~", "#", ";", "`", "!",
	};
	const char *argv[] = CHILD("args", NULL, "end");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_sbuf want = BAZO_SBUF_INIT;
	size_t i;

	for (i = 0; i < sizeof(list) / sizeof(*list); i++) {
		argv[3] = list[i];
		bazo_sbuf_setlen(&want, 0);
		check(!bazo_sbuf_addf(&want, "[%s][end]", list[i]));
		check(get(&proc, argv, &sb) == 0);
		check(!strcmp(sb.buf, want.buf));
	}
	bazo_sbuf_release(&want);
	bazo_sbuf_release(&sb);
}

static void args_long(void)
{
	static char big[3000001];
	const char *argv[] = CHILD("args", big);
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* Windows takes 32766 characters for the whole line. */
	memset(big, 'x', 30000);
	check(get(&proc, argv, &sb) == 0 && sb.len == 30002);
	memset(big, 'x', sizeof(big) - 1);
	check(get(&proc, argv, &sb) == BAZO_E2BIG);
	bazo_sbuf_release(&sb);
}

static void env(void)
{
	const char *show[] = CHILD("env", "BAZO_A", "BAZO_B");
	const char *entries[] = CHILD("entries");
	const char *with[] = CHILD("with", NULL, "env", "BAZO_A", "BAZO_B");
	const char *last[] = { "BAZO_A", "BAZO_B", "BAZO_A=1", "BAZO_A=2",
			       "BAZO_B=1", "BAZO_B", NULL };
	const char *two[] = { "BAZO_A=1", "BAZO_B=a b=c", NULL };
	const char *order[] = { "BAZO_B=1", "BAZO_AB=2", "BAZO_A=3", NULL };
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(get(&proc, show, &sb) == 0 && !strcmp(sb.buf, "-;-;"));
	proc.env = two;
	check(get(&proc, show, &sb) == 0 && !strcmp(sb.buf, "1;a b=c;"));
	/* The last change of a variable wins. */
	proc.env = last;
	check(get(&proc, show, &sb) == 0 && !strcmp(sb.buf, "2;-;"));
	check(get(&proc, entries, &sb) == 0 && !strcmp(sb.buf, "BAZO_A=2;"));
	/* Windows wants them sorted by name, and not by the whole text. */
	proc.env = order;
	check(get(&proc, entries, &sb) == 0);
	check(!strcmp(sb.buf, win() ? "BAZO_A=3;BAZO_AB=2;BAZO_B=1;" :
				      "BAZO_B=1;BAZO_AB=2;BAZO_A=3;"));
	/* It has variables such as "=C:", for the directory of a drive. */
	check(!bazo_proc_env_cmp("=C:=C:\\a", "=C:=C:\\b"));
	check((bazo_proc_env_cmp("=C:=C:\\a", "=D:=D:\\a") != 0) == win());
	/* The caller itself does not change. */
	check(!getenv("BAZO_A"));
	proc.env = NULL;
	check(get(&proc, show, &sb) == 0 && !strcmp(sb.buf, "-;-;"));

	/* A program gives its environment to the programs that it starts. */
	proc.env = two;
	with[3] = "BAZO_C";
	check(get(&proc, with, &sb) == 0 && !strcmp(sb.buf, "<1;a b=c;>"));
	with[3] = "BAZO_A=";
	check(get(&proc, with, &sb) == 0 && !strcmp(sb.buf, "<;a b=c;>"));
	with[3] = "BAZO_A";
	check(get(&proc, with, &sb) == 0 && !strcmp(sb.buf, "<-;a b=c;>"));
	with[3] = "BAZO_";
	check(get(&proc, with, &sb) == 0 && !strcmp(sb.buf, "<1;a b=c;>"));
	/* On Windows, the names are the same without case. */
	with[3] = "Bazo_a=3";
	check(get(&proc, with, &sb) == 0);
	check(!strcmp(sb.buf, win() ? "<3;a b=c;>" : "<1;a b=c;>"));
	bazo_sbuf_release(&sb);
}

/* Set sb to the test program or its directory, as seen from test-proc.dir. */
static void from_dir(struct bazo_sbuf *sb, size_t len)
{
	bazo_sbuf_setlen(sb, 0);
	if (!bazo_path_is_abs(test_program))
		check(!bazo_sbuf_addstr(sb, "../"));
	check(!bazo_sbuf_add(sb, test_program, len));
}

static void dir(void)
{
	const char *mark[] = CHILD("file", "mark");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_sbuf prog = BAZO_SBUF_INIT;

	check(!bazo_mkdirs("test-proc.dir"));
	check(!bazo_write_file("test-proc.dir/mark", "in", 2));
	check(get(&proc, mark, &sb) == 1);
	/* A relative path of the program starts at the directory too. */
	from_dir(&prog, strlen(test_program));
	mark[0] = prog.buf;
	proc.dir = "test-proc.dir";
	check(get(&proc, mark, &sb) == 0 && !strcmp(sb.buf, "in"));
	proc.dir = "./test-proc.dir/";
	check(get(&proc, mark, &sb) == 0 && !strcmp(sb.buf, "in"));
	/* An empty path is the current directory. */
	mark[0] = test_program;
	mark[3] = "test-proc.dir/mark";
	proc.dir = "";
	check(get(&proc, mark, &sb) == 0 && !strcmp(sb.buf, "in"));
	bazo_sbuf_release(&prog);
	bazo_sbuf_release(&sb);
	remove("test-proc.dir/mark");
	check(!bazo_remove("test-proc.dir"));
}

static void search(void)
{
	const char *zero[] = CHILD("exit", "0");
	const char *change[] = { NULL, NULL };
	size_t len = bazo_path_dir_len(test_program);
	size_t skip = strspn(test_program + len, "/\\");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf name = BAZO_SBUF_INIT;
	struct bazo_sbuf home = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf dir = BAZO_SBUF_INIT;

	/* The name without the directory, and on Windows without ".exe". */
	check(len && !bazo_sbuf_addstr(&name, test_program + len + skip));
	if (win() && name.len > 4 && strchr(name.buf + name.len - 4, '.'))
		bazo_sbuf_setlen(&name, name.len - 4);
	check(!bazo_sbuf_add(&home, test_program, len));
	zero[0] = name.buf;
	proc.env = change;

	check(!bazo_sbuf_addf(&path, "PATH=test-proc.missing%c%s",
			      bazo_proc_path_sep, home.buf));
	change[0] = path.buf;
	check(run(&proc, zero) == 0);
	/* A directory with the name of the file is not the program. */
	check(!bazo_sbuf_addf(&dir, "test-proc.dir/%s",
			      test_program + len + skip));
	check(!bazo_mkdirs(dir.buf));
	bazo_sbuf_setlen(&path, 0);
	check(!bazo_sbuf_addf(&path, "PATH=test-proc.dir%c%s",
			      bazo_proc_path_sep, home.buf));
	change[0] = path.buf;
	check(run(&proc, zero) == 0);
	check(!bazo_remove(dir.buf));
	/* A text file is not either. On Windows, it has no ".exe" here. */
	bazo_sbuf_setlen(&dir, 0);
	check(!bazo_sbuf_addf(&dir, "test-proc.dir/%s", name.buf));
	check(!bazo_write_file(dir.buf, "text\n", 5));
	check(run(&proc, zero) == 0);
	check(!bazo_remove(dir.buf));
	/* A relative directory in PATH starts at the directory. */
	from_dir(&path, len);
	check(!bazo_sbuf_addch(&path, bazo_proc_path_sep));
	bazo_sbuf_setlen(&home, 0);
	check(!bazo_sbuf_addf(&home, "PATH=%s", path.buf));
	change[0] = home.buf;
	proc.dir = "test-proc.dir";
	check(run(&proc, zero) == 0);
	check(!bazo_remove("test-proc.dir"));
	/* The program is in its current directory, but not in PATH. */
	bazo_sbuf_setlen(&home, 0);
	check(!bazo_sbuf_add(&home, test_program, len));
	proc.dir = home.buf;
	bazo_sbuf_setlen(&path, 0);
	check(!bazo_sbuf_addf(&path, "PATH=%c%ctest-proc.missing",
			      bazo_proc_path_sep, bazo_proc_path_sep));
	change[0] = path.buf;
	check(run(&proc, zero) == BAZO_ENOENT);
	change[0] = "PATH=";
	check(run(&proc, zero) == BAZO_ENOENT);
	change[0] = "PATH";
	check(run(&proc, zero) == BAZO_ENOENT);
	change[0] = "PATH=.";
	check(run(&proc, zero) == 0);
	/* An empty name is no program, also when PATH has a program in it. */
	bazo_sbuf_setlen(&path, 0);
	check(!bazo_sbuf_addf(&path, "PATH=%s", name.buf));
	change[0] = path.buf;
	zero[0] = "";
	check(run(&proc, zero) == BAZO_ENOENT);
	bazo_sbuf_release(&dir);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&home);
	bazo_sbuf_release(&name);
}

static void pipes(void)
{
	const char *cat[] = CHILD("cat");
	const char *both[] = CHILD("both");
	struct bazo_proc proc = BAZO_PROC_INIT;
	char line[16];
	int st = 99;
	int i;

	/* bazo_proc_wait() puts the pipes back, so it works twice. */
	proc.argv = cat;
	proc.in = BAZO_PROC_PIPE;
	proc.out = BAZO_PROC_PIPE;
	for (i = 0; i < 2; i++) {
		check(!bazo_proc_start(&proc));
		/* No byte changes, also not one that Windows uses in text. */
		check(fputs("a\r\nb\x1A\n", proc.in) >= 0 && !fclose(proc.in));
		proc.in = NULL;
		check(fgets(line, sizeof(line), proc.out) != NULL);
		check(!strcmp(line, "a\r\n"));
		check(fgets(line, sizeof(line), proc.out) != NULL);
		check(!strcmp(line, "b\x1A\n") && fgetc(proc.out) == EOF);
		check(!bazo_proc_wait(&proc, &st) && !st);
		check(proc.in == BAZO_PROC_PIPE && proc.out == BAZO_PROC_PIPE);
	}
	/* stdout and stderr, each in its own pipe. */
	proc.argv = both;
	proc.in = NULL;
	proc.err = BAZO_PROC_PIPE;
	check(!bazo_proc_start(&proc));
	check(fgets(line, sizeof(line), proc.err) && !strcmp(line, "err\n"));
	check(fgets(line, sizeof(line), proc.out) && !strcmp(line, "out\n"));
	check(!bazo_proc_wait(&proc, &st) && !st);
}

static void files(void)
{
	const char *cat[] = CHILD("cat");
	const char *both[] = CHILD("both");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int st = 99;
	FILE *fp;

	/* Both streams in one file, between the text of the caller. */
	check(!bazo_fopen(&fp, "test-proc.tmp", "w"));
	check(!bazo_fputs(fp, "start\n"));
	proc.argv = both;
	proc.out = fp;
	proc.err = BAZO_PROC_STDOUT;
	check(!bazo_proc_run(&proc, &st) && !st);
	proc.err = fp;
	check(!bazo_proc_run(&proc, &st) && !st);
	check(proc.out == fp && proc.err == fp);
	check(!bazo_fputs(fp, "end\n") && !fclose(fp));
	check(!bazo_read_file("test-proc.tmp", &sb));
	check(!strcmp(sb.buf, "start\nout\nerr\nout\nerr\nend\n"));
	/* stdin from a file, and also the wait closes a pipe. */
	proc.err = NULL;
	check(!bazo_fopen(&fp, "test-proc.tmp", "r"));
	proc.in = fp;
	check(get(&proc, cat, &sb) == 0);
	check(!strcmp(sb.buf, "start\nout\nerr\nout\nerr\nend\n"));
	fclose(fp);
	check(!bazo_fopen(&fp, "test-proc.tmp", "w"));
	proc.argv = cat;
	proc.in = BAZO_PROC_PIPE;
	proc.out = fp;
	check(!bazo_proc_start(&proc) && !bazo_fputs(proc.in, "pipe"));
	check(!bazo_proc_wait(&proc, &st) && !st);
	fclose(fp);
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-proc.tmp", &sb) && !strcmp(sb.buf, "pipe"));
	bazo_sbuf_release(&sb);
	remove("test-proc.tmp");
}

static void devnull(void)
{
	const char *cat[] = CHILD("cat");
	const char *both[] = CHILD("both");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	proc.in = BAZO_PROC_DEVNULL;
	check(get(&proc, cat, &sb) == 0 && !sb.len);
	proc.err = BAZO_PROC_DEVNULL;
	check(get(&proc, both, &sb) == 0 && !strcmp(sb.buf, "out\n"));
	/* run() uses the null device for all three. */
	check(run(&proc, both) == 0 && run(&proc, cat) == 0);
	bazo_sbuf_release(&sb);
}

/* The streams of the caller. For this, the caller is a child too. */
static void inherit(void)
{
	const char *with[] = CHILD("with", "BAZO_A", "both");
	const char *swap[] = CHILD("swap");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* The "<" of the caller comes first. */
	proc.err = BAZO_PROC_STDOUT;
	check(get(&proc, with, &sb) == 0 && !strcmp(sb.buf, "<out\nerr\n>"));
	/* The stderr of "swap" gets the stdout of "both". */
	check(!bazo_fopen(&proc.err, "test-proc.tmp", "w"));
	check(get(&proc, swap, &sb) == 0 && !strcmp(sb.buf, "err\n"));
	fclose(proc.err);
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-proc.tmp", &sb));
	check(!strcmp(sb.buf, "out\n"));
	bazo_sbuf_release(&sb);
	remove("test-proc.tmp");
}

static void capture(void)
{
	const char *args[] = CHILD("args", "a");
	const char *many[] = CHILD("many", "1000000");
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int st = 99;
	size_t i;

	/* The bytes are added at the end, and proc->out is not used. */
	check(!bazo_sbuf_addstr(&sb, "old:"));
	proc.argv = args;
	proc.out = BAZO_PROC_DEVNULL;
	check(!bazo_proc_capture(&proc, &sb, &st) && !st);
	check(!strcmp(sb.buf, "old:[a]") && proc.out == BAZO_PROC_DEVNULL);
	/* More than a pipe can hold. */
	check(get(&proc, many, &sb) == 0 && sb.len == 1000000);
	for (i = 0; i < sb.len && sb.buf[i] == (char)('a' + i % 26); i++)
		;
	check(i == 1000000);
	bazo_sbuf_release(&sb);
}

/* A program gets only its streams, and no other pipe or file. */
static void others(void)
{
	const char *cat[] = CHILD("cat");
	const char *isopen[] = CHILD("isopen", "test-proc.tmp");
	struct bazo_proc a = BAZO_PROC_INIT;
	struct bazo_proc b = BAZO_PROC_INIT;
	int st = 99;
	FILE *fp;

	a.argv = cat;
	a.in = BAZO_PROC_PIPE;
	a.out = BAZO_PROC_PIPE;
	b = a;
	check(!bazo_fopen(&fp, "test-proc.tmp", "w"));
	check(!bazo_proc_start(&a) && !bazo_proc_start(&b));
	/* The first one waits here for ever when the second has its pipe. */
	fclose(a.in);
	a.in = NULL;
	check(fgetc(a.out) == EOF);
	check(!bazo_proc_wait(&a, &st) && !st);
	check(run(&a, isopen) == 0);
	/* Also when the file is stdout: the program has it only once. */
	a.out = fp;
	check(!bazo_proc_run(&a, &st) && !st);
	/* Windows does not remove a file that a program has open. */
	fclose(fp);
	check(!bazo_remove("test-proc.tmp"));
	check(!bazo_proc_wait(&b, &st) && !st);
}

/* The programs in wait_any(). Windows can wait for 64 in one call. */
#define NR 70

static void wait_any(void)
{
	const char *cat[] = CHILD("cat");
	struct bazo_proc procs[NR] = { BAZO_PROC_INIT };
	size_t which = 99;
	int st = 99;
	size_t i;
	size_t k;

	check(bazo_proc_wait_any(NULL, 0, &which, &st) == BAZO_EINVAL);
	check(bazo_proc_wait_any(procs, NR, &which, &st) == BAZO_EINVAL);
	check(which == 99 && st == 99);
	/* One entry does not run. */
	for (i = 0; i < NR; i++) {
		procs[i].argv = cat;
		procs[i].in = BAZO_PROC_PIPE;
		check(i == 5 || !bazo_proc_start(&procs[i]));
	}
	/* A program ends when its stdin is closed. Each k comes once. */
	for (i = 0; i < NR; i++) {
		k = i * 37 % NR;
		if (k == 5)
			continue;
		fclose(procs[k].in);
		procs[k].in = NULL;
		st = 99;
		check(!bazo_proc_wait_any(procs, NR, &which, &st));
		check(which == k && !st && procs[k].in == BAZO_PROC_PIPE);
	}
	check(bazo_proc_wait_any(procs, NR, &which, &st) == BAZO_EINVAL);
}

/* The caller has other programs, which are not in the list. */
static void wait_others(void)
{
	const char *five[] = CHILD("exit", "5");
	const char *many[] = CHILD("many", "3000000");
	const char *cat[] = CHILD("cat");
	struct bazo_proc ended = BAZO_PROC_INIT;
	struct bazo_proc slow = BAZO_PROC_INIT;
	struct bazo_proc proc = BAZO_PROC_INIT;
	size_t which = 99;
	int st = 99;

	/* It has ended, but nobody has waited for it. */
	ended.argv = five;
	ended.out = BAZO_PROC_PIPE;
	check(!bazo_proc_start(&ended) && fgetc(ended.out) == EOF);
	/* `proc` reads what `slow` writes, so it ends later. */
	slow.argv = many;
	slow.out = BAZO_PROC_PIPE;
	check(!bazo_proc_start(&slow));
	proc.argv = cat;
	proc.in = slow.out;
	proc.out = BAZO_PROC_DEVNULL;
	check(!bazo_proc_start(&proc));
	check(!bazo_proc_wait_any(&proc, 1, &which, &st) && !which && !st);
	/* The others still have their status. */
	check(!bazo_proc_wait(&ended, &st) && st == 5);
	check(!bazo_proc_wait(&slow, &st) && !st);
#ifdef SIGCHLD
	/* The system forgets the status of the program. */
	signal(SIGCHLD, SIG_IGN);
	proc.argv = five;
	proc.in = NULL;
	which = 99;
	check(!bazo_proc_start(&proc));
	check(bazo_proc_wait_any(&proc, 1, &which, &st) == BAZO_EIO);
	check(!which && !st);
	signal(SIGCHLD, SIG_DFL);
#endif
}

static void nr_cpus(void)
{
	check(bazo_proc_nr_cpus() >= 1);
}

static void nomem(void)
{
	const char *args[] = CHILD("args", "a b");
	const char *change[] = { "BAZO_A=1", NULL };
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int st = 99;
	int good = 0;
	int err;
	int n;

	proc.argv = args;
	proc.env = change;
	proc.dir = ".";
	/*
	 * Fail the first allocation, then the second, and so on. After the
	 * last one, every run is good. A good run before that is a bug, so
	 * go on for more runs than a search for the program has allocations.
	 */
	for (n = 1; good < 20; n++) {
		bazo_sbuf_release(&sb);
		check(!bazo_sbuf_addstr(&sb, "old"));
		test_fail_alloc(n);
		err = bazo_proc_capture(&proc, &sb, &st);
		test_fail_alloc(0);
		if (err) {
			check(err == BAZO_ENOMEM && st == 99 && !good);
			check(!proc.out && !strcmp(sb.buf, "old"));
			if (err != BAZO_ENOMEM)
				break;
		} else {
			check(!st && !strcmp(sb.buf, "old[a b]"));
			good++;
			st = 99;
		}
	}
	check(n > 20);
	bazo_sbuf_release(&sb);
}

void test_proc(void)
{
	test("proc/status", status);
	test("proc/sigchld", sigchld);
	test("proc/errors", errors);
	test("proc/args", args);
	test("proc/args_long", args_long);
	test("proc/env", env);
	test("proc/dir", dir);
	test("proc/search", search);
	test("proc/pipes", pipes);
	test("proc/files", files);
	test("proc/devnull", devnull);
	test("proc/inherit", inherit);
	test("proc/capture", capture);
	test("proc/others", others);
	test("proc/wait_any", wait_any);
	test("proc/wait_others", wait_others);
	test("proc/nr_cpus", nr_cpus);
	test("proc/nomem", nomem);
}
