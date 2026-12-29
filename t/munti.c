#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "arbo/arbo.h"
#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/path/path.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/internal.h"
#include "munti/munti.h"
#include "test.h"

/* All files of the tests are here. */
#define DIR "test-munti.dir/"
#define STATE DIR "build/munti.state"

/* The names of the files that a test made, one per line. */
#define LIST DIR "list.txt"

/* What every project in the tests has. */
#define BASE \
	"O ${S}/build\n" \
	"cc {\n" \
	"	tgt ${O}/${stem}.o\n" \
	"	dep ${S}/${stem}.c\n" \
	"	depfile ${O}/${stem}.d\n" \
	"	cmd ${T} cc ${depfile} ${tgt} ${dep}\n" \
	"}\n"

/* The commands of the last build(), and the message of its error. */
static struct bazo_sbuf cmds = BAZO_SBUF_INIT;
static struct bazo_sbuf msg = BAZO_SBUF_INIT;

/* The option `jobs` for build(). With 1, the order is always the same. */
static size_t nr_jobs = 1;

/* Remember the name of a file, for clean(). */
static void note(const char *path)
{
	FILE *fp;

	if (bazo_mkdirs("test-munti.dir") || bazo_fopen(&fp, LIST, "a"))
		return;
	bazo_fprintf(fp, "%s\n", path);
	fclose(fp);
}

/* Write a file from the content of others. */
static int cat(const char *out, char **in, struct bazo_sbuf *text)
{
	int err = 0;

	note(out);
	for (; !err && *in; in++)
		err = bazo_read_file(*in, text);
	return err ? err : bazo_write_file(out, text->buf, text->len);
}

/*
 * Write an empty file, and wait until the other files are there too. Fail
 * after some time.
 */
static int meet(const char *ms, const char *out, char **files)
{
	clock_t end = clock() + (clock_t)(atof(ms) * CLOCKS_PER_SEC / 1000);
	struct bazo_stat st;
	int err = bazo_write_file(out, "", 0);

	while (!err && *files) {
		if (!bazo_stat(*files, &st))
			files++;
		else if (clock() > end)
			err = -1;
	}
	return err;
}

/*
 * The program that the commands of the tests run:
 *
 *   cat OUT IN...      write OUT from the content of the IN files
 *   cc DEPFILE OUT C   the same, and write DEPFILE. The content of the C file
 *                      are the names of its header files.
 *   mkdir DIR
 *   mv OLD NEW         rename a file, which keeps its time
 *   meet MS OUT FILE...
 *                      write OUT, and wait until all FILEs are there, but not
 *                      longer than MS milliseconds
 *   exit STATUS
 */
int test_munti_child(int argc, char **argv)
{
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct bazo_sbuf deps = BAZO_SBUF_INIT;
	const char *cmd = argc ? argv[0] : "";
	int err = -1;

	if (!strcmp(cmd, "exit"))
		return atoi(argv[1]);
	if (!strcmp(cmd, "mkdir")) {
		note(argv[1]);
		err = bazo_mkdirs(argv[1]);
	} else if (!strcmp(cmd, "mv") && argc == 3) {
		note(argv[2]);
		err = rename(argv[1], argv[2]);
	} else if (!strcmp(cmd, "meet") && argc > 2) {
		err = meet(argv[1], argv[2], argv + 3);
	} else if (!strcmp(cmd, "cat")) {
		err = cat(argv[1], argv + 2, &text);
	} else if (!strcmp(cmd, "cc") && argc == 4) {
		note(argv[1]);
		err = cat(argv[2], argv + 3, &text);
		if (!err)
			err = bazo_sbuf_addf(&deps, "%s: %s %s\n", argv[2],
					     argv[3], text.buf);
		if (!err)
			err = bazo_write_file(argv[1], deps.buf, deps.len);
	}
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&deps);
	return err ? 1 : 0;
}

/* Is a newer than b? A file that is not there is the oldest one. */
static int newer(const char *a, const char *b)
{
	struct bazo_stat sa;
	struct bazo_stat sb;

	if (bazo_stat(a, &sa))
		return 0;
	if (bazo_stat(b, &sb))
		return 1;
	if (sa.mtime.sec != sb.mtime.sec)
		return sa.mtime.sec > sb.mtime.sec;
	return sa.mtime.nsec > sb.mtime.nsec;
}

/*
 * Write a file, and make its directory. After it, the file is newer than all
 * files of the last build, because the state file is the last one.
 */
static void put(const char *path, const char *text)
{
	struct bazo_sbuf dir = BAZO_SBUF_INIT;

	check(!bazo_sbuf_add(&dir, path, bazo_path_dir_len(path)));
	check(!bazo_mkdirs(dir.buf));
	bazo_sbuf_release(&dir);
	note(path);
	do
		check(!bazo_write_file(path, text, strlen(text)));
	while (!newer(path, STATE));
}

/* Is there a file with this content? */
static int has(const char *path, const char *text)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok = !bazo_read_file(path, &sb) && !strcmp(sb.buf, text);

	bazo_sbuf_release(&sb);
	return ok;
}

/* Remove the directory of a file, and the ones above it. */
static void remove_dirs(char *path)
{
	size_t len;

	while ((len = bazo_path_dir_len(path)) > strlen(DIR)) {
		path[len] = '\0';
		if (bazo_remove(path))
			return;
	}
}

/* Remove all files of a test. */
static void clean(void)
{
	struct bazo_sbuf list = BAZO_SBUF_INIT;
	struct bazo_stat st;
	size_t pass;
	char *line;
	char *end;

	note(DIR "out.txt");
	note(STATE);
	check(!bazo_read_file(LIST, &list));
	/* First the files, then their directories. */
	for (pass = 0; pass < 2; pass++)
		for (line = list.buf; (end = strchr(line, '\n'));
		     line = end + 1) {
			*end = '\0';
			if (pass)
				remove_dirs(line);
			else if (bazo_remove(line))
				(void)0;
			*end = '\n';
		}
	bazo_sbuf_release(&list);
	bazo_sbuf_release(&cmds);
	bazo_sbuf_release(&msg);
	check(!bazo_remove(LIST) && !bazo_remove("test-munti.dir"));
	check(bazo_stat("test-munti.dir", &st) == BAZO_ENOENT);
}

/* Replace a text, everywhere in the buffer. */
static void replace(struct bazo_sbuf *sb, const char *from, const char *to)
{
	struct bazo_sbuf out = BAZO_SBUF_INIT;
	const char *p = sb->buf;
	const char *at;

	for (; (at = strstr(p, from)); p = at + strlen(from)) {
		check(!bazo_sbuf_add(&out, p, (size_t)(at - p)));
		check(!bazo_sbuf_addstr(&out, to));
	}
	check(!bazo_sbuf_addstr(&out, p));
	bazo_sbuf_release(sb);
	*sb = out;
}

/*
 * Build with the name and the text of a project file. The other arguments are
 * "NAME=VALUE" or targets, and NULL at the end. cmds and msg do not have the
 * path of the test program and DIR, so that a test is easy to read.
 */
static int build_args(const char *name, const char *text, ...)
{
	struct munti_opts opts = MUNTI_OPTS_INIT;
	struct bazo_svec targets = BAZO_SVEC_INIT;
	struct bazo_svec values = BAZO_SVEC_INIT;
	struct bazo_sbuf file = BAZO_SBUF_INIT;
	struct bazo_sbuf prog = BAZO_SBUF_INIT;
	const char *arg;
	char *p;
	va_list ap;
	int err;

	va_start(ap, text);
	while ((arg = va_arg(ap, const char *)))
		check(!bazo_svec_push(strchr(arg, '=') ? &values : &targets,
				      arg));
	va_end(ap);
	opts.targets = targets.v;
	opts.values = values.v;
	opts.jobs = nr_jobs;
	/* `T` is at the end, so the lines have the same numbers as in text. */
	check(!bazo_sbuf_addf(&file, "%sT ", text));
	check(!arbo_quote(test_program, &file));
	check(!bazo_sbuf_addstr(&file, " --munti\n"));

	bazo_sbuf_release(&cmds);
	bazo_sbuf_release(&msg);
	check(!bazo_mkdirs("test-munti.dir"));
	check(!bazo_fopen(&opts.out, DIR "out.txt", "w"));
	err = munti_build_text(name, file.buf, file.len, &opts, &msg);
	fclose(opts.out);
	check(!bazo_read_file(DIR "out.txt", &cmds));

	/* The path of the program can be in quotes. */
	while ((p = strstr(cmds.buf, " --munti "))) {
		size_t end = (size_t)(p - cmds.buf);
		size_t start = end;

		while (start && cmds.buf[start - 1] != '\n')
			start--;
		check(!bazo_sbuf_add(&prog, cmds.buf + start, end - start));
		check(!bazo_sbuf_addstr(&prog, " --munti "));
		replace(&cmds, prog.buf, "");
		bazo_sbuf_release(&prog);
	}
	replace(&cmds, DIR, "");
	replace(&msg, test_program, "T");
	replace(&msg, DIR, "");
	bazo_svec_release(&targets);
	bazo_svec_release(&values);
	bazo_sbuf_release(&file);
	return err;
}

#define build(...) \
	build_args(DIR "build.arbo", __VA_ARGS__, (const char *)NULL)

/* Print the text that a test does not expect. */
static int same(const char *got, const char *want)
{
	if (!strcmp(got, want))
		return 1;
	for (printf("# "); *got; got++) {
		putchar(*got);
		if (*got == '\n')
			printf("# ");
	}
	printf("\n");
	return 0;
}

/* Did the last build() run these commands? */
#define ran(want) check(same(cmds.buf, want))

/* Is this the message of the last build()? */
#define says(want) check(same(msg.buf, want))

#define NOTHING "munti: nothing to do\n"

static void strerror_text(void)
{
	int data = ARBO_EDATA;

	check(data == MUNTI_EDATA);
	check(!strcmp(munti_strerror(MUNTI_ECMD), "Command failed"));
	check(!strcmp(munti_strerror(MUNTI_ENOENT),
		      bazo_strerror(BAZO_ENOENT)));
	check(!strcmp(munti_strerror(MUNTI_EDATA), arbo_strerror(ARBO_EDATA)));
}

/* Two programs that use the same component, each with its own `O`. */
static const char programs[] =
	BASE
	"ar {\n"
	"	tgt ${O}/${stem}.a\n"
	"	dep ${OBJS}\n"
	"	cmd ${T} cat ${tgt} ${dep}\n"
	"}\n"
	"elf {\n"
	"	tgt ${O}/${stem}.elf\n"
	"	dep ${LIBS}\n"
	"	cmd ${T} cat ${tgt} ${dep}\n"
	"}\n"
	"all {\n"
	"	dep ${app.tgt} ${boot.tgt}\n"
	"}\n"
	"app {\n"
	"	include main/main.arbo\n"
	"	LIBS ${*.LIB}\n"
	"	tgt ${O}/app.elf\n"
	"}\n"
	"boot {\n"
	"	include main/main.arbo\n"
	"	O ${S}/build/boot\n"
	"	LIBS ${*.LIB}\n"
	"	tgt ${O}/boot.elf\n"
	"}\n";

static void put_components(void)
{
	put(DIR "main/main.arbo",
	    "include ../log/log.arbo\n"
	    "main {\n"
	    "	O ${^O}/main\n"
	    "	objs {\n"
	    "		tgt ${O}/main.o\n"
	    "	}\n"
	    "	OBJS ${objs.tgt}\n"
	    "	tgt ${O}/main.a\n"
	    "	LIB ${tgt}\n"
	    "}\n");
	put(DIR "log/log.arbo",
	    "log {\n"
	    "	O ${^O}/log\n"
	    "	objs {\n"
	    "		tgt ${O}/log.o ${O}/lock.o\n"
	    "	}\n"
	    "	OBJS ${objs.tgt}\n"
	    "	tgt ${O}/log.a\n"
	    "	LIB ${tgt}\n"
	    "}\n");
	put(DIR "main/main.c", DIR "log/log.h");
	put(DIR "log/log.c", DIR "log/log.h");
	put(DIR "log/lock.c", "");
	put(DIR "log/log.h", "");
}

#define APP \
	"cc build/log/log.d build/log/log.o log/log.c\n" \
	"cc build/log/lock.d build/log/lock.o log/lock.c\n" \
	"cat build/log/log.a build/log/log.o build/log/lock.o\n" \
	"cc build/main/main.d build/main/main.o main/main.c\n" \
	"cat build/main/main.a build/main/main.o\n" \
	"cat build/app.elf build/log/log.a build/main/main.a\n"

#define BOOT \
	"cc build/boot/log/log.d build/boot/log/log.o log/log.c\n" \
	"cc build/boot/log/lock.d build/boot/log/lock.o log/lock.c\n" \
	"cat build/boot/log/log.a build/boot/log/log.o build/boot/log/lock.o\n" \
	"cc build/boot/main/main.d build/boot/main/main.o main/main.c\n" \
	"cat build/boot/main/main.a build/boot/main/main.o\n" \
	"cat build/boot/boot.elf build/boot/log/log.a build/boot/main/main.a\n"

static void two_programs(void)
{
	put_components();
	/* Without a target, the first rule: `all`. */
	check(!build(programs));
	ran(APP BOOT);
	check(has(DIR "build/app.elf", DIR "log/log.h" DIR "log/log.h"));
	check(!build(programs));
	ran(NOTHING);
	check(!build(programs, "all", "boot"));
	ran(NOTHING);
	/* Without a component, the lists of the program are empty. */
	put(DIR "main/main.arbo", "");
	check(!build(programs, "app"));
	ran("cat build/app.elf\n");
	/* The first rule can have its lines with a dot. */
	check(!build("O ${S}/build\nx.cmd ${T} exit 0\ny.cmd ${T} exit 1\n"));
	ran("exit 0\n");
	/* A rule in an included file and a stem rule are not the first rule. */
	put(DIR "first.arbo", "first {\n	cmd ${T} exit 1\n}\n"
			      "second {\n	tgt ${O}/second.o\n}\n");
	check(!build("include first.arbo\n" BASE
		     "x {\n	tgt ${O}/x\n	cmd ${T} cat ${tgt}\n}\n"));
	ran("cat build/x\n");
	clean();
}

static void goals(void)
{
	static const char text[] =
		"a {\n	tgt ${S}/b\n	cmd ${T} cat ${tgt}\n}\n"
		"b {\n	cmd ${T} exit 0\n}\n"
		"c {\n	cmd ${T} exit 0\n	cmd\n	cmd ${T} exit 0\n}\n"
		"d {\n	dep ${a.tgt} ${S}/b\n}\n"
		"O ${S}/build\n";

	put_components();
	/* A target is a file, or the name of a rule. */
	check(!build(programs, DIR "build/log/log.o"));
	ran("cc build/log/log.d build/log/log.o log/log.c\n");
	check(!build(programs, "app.log.objs"));
	ran("cc build/log/lock.d build/log/lock.o log/lock.c\n");
	check(!build(programs, "app.log"));
	ran("cat build/log/log.a build/log/log.o build/log/lock.o\n");
	check(!build(programs, "test-munti.dir//build/./log/log.a"));
	ran(NOTHING);
	check(!build(programs, "app.log.objs.MUNTI_log_o"));
	ran(NOTHING);
	/* A stem rule is no target, and a source file is none. */
	check(build(programs, "cc") == MUNTI_EDATA);
	says("no rule for 'cc'");
	check(build(programs, "log") == MUNTI_EDATA);
	says("no rule for 'log'");
	check(build(programs, DIR "log/log.c") == MUNTI_EDATA);
	says("no rule for 'log/log.c'");
	ran("");
	check(build("O ${S}/build\nX 1\n") == MUNTI_EDATA);
	says("no rule in the project file");
	/* A rule without `tgt` runs each time. */
	check(!build(text, "c"));
	ran("exit 0\nexit 0\n");
	check(!build(text, "c", "b"));
	ran("exit 0\nexit 0\nexit 0\n");
	check(!build(text, "d"));
	ran("cat b\n");
	clean();
}

/* First the file with this name, then the rule. */
static void file_first(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"a {\n	tgt test_munti\n	cmd ${T} exit 3\n}\n"
		"test_munti {\n	cmd ${T} exit 0\n}\n";

	check(build(text, "test_munti") == MUNTI_ECMD);
	says("build.arbo:4: 'T' failed with status 3\n  for 'a'");
	clean();
}

static void changes(void)
{
	static const char text[] =
		BASE
		"FLAG 1\n"
		"app {\n"
		"	objs {\n"
		"		tgt ${O}/a.o ${O}/b.o\n"
		"	}\n"
		"	tgt ${O}/app\n"
		"	dep ${objs.tgt}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n"
		"	cmd ${T} exit 0 ${FLAG}\n"
		"}\n";

	put(DIR "a.c", "");
	put(DIR "b.c", "");
	check(!build(text));
	/* A source file is newer. */
	put(DIR "b.c", "");
	check(!build(text));
	ran("cc build/b.d build/b.o b.c\n"
	    "cat build/app build/a.o build/b.o\nexit 0 1\n");
	/* A target is not there. */
	check(!bazo_remove(DIR "build/a.o"));
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\n"
	    "cat build/app build/a.o build/b.o\nexit 0 1\n");
	/* Another command. */
	check(!build(text, "FLAG=2"));
	ran("cat build/app build/a.o build/b.o\nexit 0 2\n");
	check(!build(text, "FLAG=2"));
	ran(NOTHING);
	/* Another program changed the target. */
	put(DIR "build/app", "x");
	check(!build(text, "FLAG=2"));
	ran("cat build/app build/a.o build/b.o\nexit 0 2\n");
	check(has(DIR "build/app", ""));
	/* The commands failed in the last build. */
	check(build(text, "FLAG=3", "app.cmd=${T} exit 5") == MUNTI_ECMD);
	says("the command line: 'T' failed with status 5\n  for 'app'");
	check(!build(text, "FLAG=2"));
	ran("cat build/app build/a.o build/b.o\nexit 0 2\n");
	clean();
}

/* A command can make a file that has an old time. */
static void old_time(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"FROM a\n"
		"x {\n	tgt ${O}/x\n	cmd ${T} mv ${S}/${FROM} ${tgt}\n}\n"
		"y {\n	tgt ${O}/y\n	dep ${x.tgt}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n}\n";

	put(DIR "a", "1");
	put(DIR "b", "2");
	check(!build(text, "y"));
	ran("mv a build/x\ncat build/y build/x\n");
	/* This x is older than y, but it is new for y. */
	check(!build(text, "y", "FROM=b"));
	ran("mv b build/x\ncat build/y build/x\n");
	check(has(DIR "build/y", "2"));
	check(!build(text, "y", "FROM=b"));
	ran(NOTHING);
	clean();
}

static void headers(void)
{
	static const char text[] =
		BASE "app {\n	tgt ${O}/a.o ${O}/b.o\n}\n";

	put(DIR "a.h", "");
	put(DIR "b.h", "");
	put(DIR "a.c", DIR "a.h " DIR "b.h");
	put(DIR "b.c", DIR "b.h");
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\ncc build/b.d build/b.o b.c\n");
	check(!build(text));
	ran(NOTHING);
	put(DIR "a.h", "");
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\n");
	/* The names are in the state file. */
	check(!bazo_remove(DIR "build/a.d") && !bazo_remove(DIR "build/b.d"));
	check(!build(text));
	ran(NOTHING);
	put(DIR "b.h", "");
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\ncc build/b.d build/b.o b.c\n");
	/* A header file that is not there is not an error of munti. */
	put(DIR "b.c", "");
	check(!bazo_remove(DIR "a.h"));
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\ncc build/b.d build/b.o b.c\n");
	clean();
}

/*
 * A rule makes a header file, but no `dep` names it. From the second build on,
 * munti knows it from the last build.
 */
static void made_headers(void)
{
	static const char text[] =
		BASE
		"MORE\n"
		"all.dep ${app.tgt} ${gen.tgt}\n"
		"app {\n"
		"	objs.tgt ${O}/a.o\n"
		"	tgt ${O}/app\n"
		"	dep ${objs.tgt}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n"
		"}\n"
		"gen {\n"
		"	tgt ${O}/a.h\n"
		"	dep ${S}/a.in ${MORE}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n"
		"}\n"
		"end.cmd ${T} exit 0\n";

	put(DIR "a.c", DIR "build/a.h");
	put(DIR "a.in", "");
	check(!build(text, "gen"));
	for (nr_jobs = 1; nr_jobs < 5; nr_jobs++) {
		check(!build(text));
		put(DIR "a.in", "");
		check(!build(text));
		ran("cat build/a.h a.in\n"
		    "cc build/a.d build/a.o a.c\n"
		    "cat build/app build/a.o\n");
		check(!build(text));
		ran(NOTHING);
	}
	nr_jobs = 1;
	/* This build does not make the header, so app.objs does not wait. */
	put(DIR "a.c", DIR "build/a.h");
	check(!build(text, "app", "end"));
	ran("cc build/a.d build/a.o a.c\ncat build/app build/a.o\nexit 0\n");
	/*
	 * Now the program is needed for the header, and a.c does not use it. So
	 * the name from the last build gives a loop, which does not count.
	 */
	put(DIR "a.c", "");
	check(!build(text, "MORE=" DIR "build/app"));
	ran("cc build/a.d build/a.o a.c\n"
	    "cat build/app build/a.o\n"
	    "cat build/a.h a.in build/app\n");
	check(!build(text, "MORE=" DIR "build/app"));
	ran(NOTHING);
	clean();
}

/* Read the names in a depfile, joined with '|'. */
static int read_names(const char *text, const char *want)
{
	struct bazo_svec names = BAZO_SVEC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t i;
	int ok;

	put(DIR "x.d", text);
	check(!munti_read_depfile(DIR "x.d", &names));
	for (i = 0; i < names.nr; i++)
		check(!bazo_sbuf_addf(&sb, "%s%s", i ? "|" : "", names.v[i]));
	ok = same(sb.buf, want);
	bazo_svec_release(&names);
	bazo_sbuf_release(&sb);
	return ok;
}

static void depfile(void)
{
	struct bazo_svec names = BAZO_SVEC_INIT;

	check(read_names("a.o: a.c a.h\n", "a.c|a.h"));
	check(read_names("a.o: a.c \\\n a.h \\\r\n\tb.h\r\n", "a.c|a.h|b.h"));
	check(read_names("a.o:\\\n a.c", "a.c"));
	/* The other rules that GCC writes with -MP. */
	check(read_names("a.o b.o: a.c a.h\n\na.h:\nb.h: \n", "a.c|a.h"));
	check(read_names("a.o : a.c", "a.c"));
	/* Characters that make needs in another form. */
	check(read_names("a.o: my\\ a.c \\#b $$c d\\:e", "my a.c|#b|$c|d:e"));
	/* Paths of Windows. */
	check(read_names("C:\\o\\a.o: C:\\src\\a.c c:/b.h",
			 "C:\\src\\a.c|c:/b.h"));
	check(read_names("", ""));
	check(read_names("a.o a.c\n", ""));
	check(munti_read_depfile(DIR "none.d", &names) == MUNTI_ENOENT);
	clean();
}

static void put_state(const char *text)
{
	check(!bazo_write_file(STATE, text, strlen(text)));
}

/* munti can stop after each line that it writes to the state file. */
static void state(void)
{
	static const char text[] =
		BASE "app {\n	tgt ${O}/a.o ${O}/b.o\n}\n";
	struct bazo_sbuf old = BAZO_SBUF_INIT;
	struct bazo_sbuf new = BAZO_SBUF_INIT;
	size_t nr = 0;
	size_t i;

	put(DIR "a.h", "");
	put(DIR "a.c", DIR "a.h");
	put(DIR "b.c", DIR "a.h");
	check(!build(text));
	check(!bazo_read_file(STATE, &old));
	check(!strncmp(old.buf, "munti 1\n", 8));
	/* Cut the file after each line, and at some places in a line. */
	for (i = 0; i <= old.len; i++) {
		if (i && old.buf[i - 1] != '\n' && i % 40)
			continue;
		nr++;
		check(!bazo_write_file(STATE, old.buf, i));
		check(!build(text));
		check(!build(text));
		ran(NOTHING);
		put(DIR "a.h", "");
		check(!build(text));
		ran("cc build/a.d build/a.o a.c\n"
		    "cc build/b.d build/b.o b.c\n");
	}
	check(nr > 10);
	/* The file does not grow: it has one record for each target. */
	check(!bazo_read_file(STATE, &new));
	check(new.len < 2 * old.len + 20);
	/* A file of another version, and wrong numbers. */
	put_state("munti 0\n");
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\ncc build/b.d build/b.o b.c\n");
	put_state("munti 1\nf a\no 1 2 3 1 2 " DIR "build/a.o\n"
		  "o 1 2 3 99999999999 1 " DIR "build/a.o\no x\no \nz\n"
		  "o 1 2 3 1 0 " DIR "build/b.o\n");
	check(!build(text));
	ran("cc build/a.d build/a.o a.c\ncc build/b.d build/b.o b.c\n");
	check(!build(text));
	ran(NOTHING);
	bazo_sbuf_release(&old);
	bazo_sbuf_release(&new);
	clean();
}

/* The state file is in the `O` of the root. */
static void state_path(void)
{
	struct bazo_stat st;

	check(!build("x {\n	O ${S}/x\n	tgt ${O}/y\n"
		     "	cmd ${T} cat ${tgt}\n}\nO ${S}/build\n"));
	check(!bazo_stat(STATE, &st) && !bazo_stat(DIR "x/y", &st));
	/* It cannot be written. */
	check(build("O ${S}/build/x\nMUNTI_state ${O}\n"
		    "x {\n	tgt ${O}/munti.state/y\n"
		    "	cmd ${T} cat ${tgt}\n}\n") < 0);
	check(!strncmp(msg.buf, "cannot write 'build/x/munti.state': ", 36));
	/* Without an `O`, it is `build`. This does not write a file. */
	check(!build("x {\n	cmd ${T} exit 0 ${O}\n}\n"));
	ran("exit 0 build\n");
	check(!build("x {\n	O ${^O}/x\n	cmd ${T} exit 0 ${O}\n}\n"));
	ran("exit 0 build/x\n");
	clean();
}

/* Without an `S` in the files, it is the directory of the file. */
static void source_dir(void)
{
	static const char log[] =
		"include ../base/base.arbo\n"
		"log {\n"
		"	tgt ${O}/log.o ${O}/log.g\n"
		"	sub {\n		S ${^S}/sub\n		tgt ${O}/sub.o\n	}\n"
		"	show.cmd ${T} exit 0 ${S}/x ${^S}/x ${.S}/x\n"
		"}\n";
	static const char shared[] =
		"a {\n	stem 1\n	include base/shared.arbo\n}\n"
		"b {\n	include base/shared.arbo\n	S ${^S}/b\n}\n";

	/* A stem rule gets the directory of the file with the `tgt`. */
	put(DIR "base/base.arbo",
	    "c {\n	tgt ${O}/${stem}.o\n	dep ${S}/${stem}.c\n"
	    "	cmd ${T} cat ${tgt} ${dep}\n}\n"
	    "g {\n	S ${^S}/src\n"
	    "	tgt ${O}/${stem}.g\n	dep ${S}/${stem}.h\n"
	    "	cmd ${T} cat ${tgt} ${dep}\n}\n");
	put(DIR "log/build.arbo", log);
	put(DIR "log/log.c", "");
	put(DIR "log/src/log.h", "");
	put(DIR "log/sub/sub.c", "");
	check(!build("O ${S}/build\ninclude log/build.arbo\n", "log", "log.sub",
		     "log.show"));
	ran("cat build/log.o log/log.c\n"
	    "cat build/log.g log/src/log.h\n"
	    "cat build/sub.o log/sub/sub.c\n"
	    "exit 0 log/x log/x log/x\n");
	/* The `S` of a block around counts. */
	check(!build("app {\n	include log/build.arbo\n	S ${^S}/app\n}\n",
		     "app.log.show"));
	ran("exit 0 app/x app/x log/x\n");
	/*
	 * A file that several blocks include has its own directory. An own value
	 * with the name `stem` does not change this.
	 */
	put(DIR "base/shared.arbo", "x.cmd ${T} exit 0 ${S}/x ${O}\n");
	check(!build(shared, "a.x", "b.x"));
	ran("exit 0 base/x build\nexit 0 b/x build\n");
	/* These names are only for munti, but they are no error. */
	check(!build("MUNTI_x {\n	cmd ${T} exit 0 ${S}/x\n"
		     "	stem {\n		a 1\n	}\n}\n", "MUNTI_x"));
	ran("exit 0 x\n");
	clean();
}

static void several_targets(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"all {\n	dep ${O}/c ${O}/a ${O}/b\n}\n"
		"ab {\n"
		"	tgt ${O}/a ${O}/b\n"
		"	dep ${S}/in\n"
		"	cmd ${T} cat ${O}/a ${dep}\n"
		"	cmd ${T} cat ${O}/b ${dep}\n"
		"}\n"
		"c {\n	tgt ${O}/c\n	dep ${ab.tgt}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n}\n"
		/* Another rule for the same file is not used. */
		"other {\n	tgt ${O}/c\n	cmd ${T} exit 1\n}\n";

	put(DIR "in", "1");
	check(!build(text));
	ran("cat build/a in\ncat build/b in\ncat build/c build/a build/b\n");
	check(!build(text, "other"));
	ran(NOTHING);
	check(!bazo_remove(DIR "build/b"));
	check(!build(text, "ab"));
	ran("cat build/a in\ncat build/b in\n");
	/* An old target is not there when the commands run. */
	check(build("O ${S}/build\nx {\n	tgt ${O}/a\n"
		    "	cmd ${T} cat ${O}/new ${tgt}\n}\n") == MUNTI_ECMD);
	says("build.arbo:4: 'T' failed with status 1\n  for 'x'");
	clean();
}

static void directories(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"MODE 1\n"
		"file {\n	tgt ${O}/d/file\n	dep ${d.tgt}\n"
		"	cmd ${T} cat ${tgt}\n}\n"
		"d {\n	tgt ${O}/d\n	cmd ${T} mkdir ${tgt} ${MODE}\n}\n";

	check(!build(text));
	ran("mkdir build/d 1\ncat build/d/file\n");
	/* A new file changes the time of the directory. */
	put(DIR "build/d/other", "");
	check(!build(text));
	ran(NOTHING);
	/* A directory with files stays. */
	check(!build(text, "MODE=2"));
	ran("mkdir build/d 2\ncat build/d/file\n");
	check(has(DIR "build/d/other", ""));
	check(!build(text, "MODE=2"));
	ran(NOTHING);
	/* A directory on the disk can be in `dep`. */
	put(DIR "src/a", "");
	check(!build("O ${S}/build\nx {\n	tgt ${O}/x\n"
		     "	dep ${S}/src\n	cmd ${T} cat ${tgt}\n}\n"));
	ran("cat build/x\n");
	/* A file is where the directory must be. */
	put(DIR "file", "");
	check(build("O ${S}/build\nx {\n	tgt ${S}/file/x\n"
		    "	cmd ${T} cat ${tgt}\n}\n") < 0);
	check(!strncmp(msg.buf, "cannot make the directory 'file/': ", 35) ||
	      !strncmp(msg.buf, "cannot make the directory 'file': ", 34));
	clean();
}

/* The directory is there, but the commands have failed. */
static void directory_failed(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"d {\n	tgt ${O}/d\n	cmd ${T} mkdir ${tgt}\n"
		"	cmd ${T} cat ${tgt}/file ${S}/in\n}\n";

	put(DIR "in", "");
	check(!build(text));
	ran("mkdir build/d\ncat build/d/file in\n");
	check(!bazo_remove(DIR "build/d/file") && !bazo_remove(DIR "build/d"));
	check(!bazo_remove(DIR "in"));
	check(build(text) == MUNTI_ECMD);
	put(DIR "in", "");
	check(!build(text));
	ran("mkdir build/d\ncat build/d/file in\n");
	check(!build(text));
	ran(NOTHING);
	clean();
}

/* Which stem rule makes a file. */
static void stem(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"one {\n	tgt ${O}/${stem}.x\n	cmd ${T} cat ${tgt}\n}\n"
		"two {\n	tgt ${O}/${stem}.x\n	cmd ${T} exit 1\n}\n"
		"sub {\n	tgt ${O}/sub/${stem}.x\n"
		"	cmd ${T} mkdir ${tgt} ${stem}\n}\n"
		"pair {\n	tgt ${O}/${stem}/${stem}.y ${O}/${stem}.z\n"
		"	cmd ${T} mkdir ${tgt}\n	cmd ${T} cat ${O}/${stem}.z\n"
		"}\n"
		"app {\n	tgt ${O}/a.x ${O}/sub/b.x ${O}/b/a.x\n}\n"
		"near {\n	tgt ${O}/c.x ${O}/sub/c.x ${in.tgt}\n"
		"	three {\n		tgt ${O}/${stem}.x\n"
		"		cmd ${T} cat ${tgt} ${S}/in\n	}\n"
		"	in {\n		tgt ${O}/d.x\n	}\n"
		"}\n"
		"twice {\n	tgt ${O}/q/r/q/r.y ${O}/s.z\n}\n"
		"no {\n	tgt ${O}/q/r.y\n}\n"
		"empty {\n	tgt ${O}/.x\n}\n"
		"text {\n	tgt ${S}/build/e.x\n"
		"	if 0\n		tgt ${O}/${NO}.x\n	endif\n}\n"
		"uses {\n	tgt ${O}/e.x\n}\n"
		"own {\n	tgt ${O}/e.x\n	cmd ${T} mkdir ${tgt}\n}\n"
		/* With a value for `stem`, a rule is not a stem rule. */
		"four {\n	stem f\n	in {\n		tgt ${O}/${stem}.w\n"
		"		cmd ${T} mkdir ${tgt}\n	}\n}\n"
		"value {\n	tgt ${O}/f.w\n}\n";

	put(DIR "in", "");
	/* The shortest text for the stem, then the first rule. */
	check(!build(text, "app"));
	ran("cat build/a.x\nmkdir build/sub/b.x b\ncat build/b/a.x\n");
	/* The nearest one. */
	check(!build(text, "near"));
	ran("cat build/c.x in\ncat build/sub/c.x in\ncat build/d.x in\n");
	/* The stem has always the same text, and at least one character. */
	check(!build(text, "twice"));
	ran("mkdir build/q/r/q/r.y build/q/r.z\ncat build/q/r.z\n"
	    "mkdir build/s/s.y build/s.z\ncat build/s.z\n");
	check(build(text, "no") == MUNTI_EDATA);
	says("build.arbo:36: no rule for 'build/q/r.y', and no such file\n"
	     "  for 'no'");
	check(build(text, "empty") == MUNTI_EDATA);
	says("build.arbo:39: no rule for 'build/.x', and no such file\n"
	     "  for 'empty'");
	/* The words are compared as they are written. */
	check(!build(text, "text"));
	ran("mkdir build/e.x\n");
	check(!build(text, "uses"));
	ran(NOTHING);
	check(!build(text, "value"));
	ran("mkdir build/f.w\n");
	clean();
}

/* Which files get a copy of a stem rule. */
static void stem_files(void)
{
	static const char text[] =
		BASE
		"ON 1\n"
		"in_dep {\n	dep ${O}/e.o\n}\n"
		"in_value {\n	objs ${O}/e.o\n	tgt ${objs}\n}\n"
		"has_cmd {\n	tgt ${O}/e.o\n"
		"	if 0\n		cmd ${T} exit 1\n	endif\n}\n"
		"cond {\n"
		"	if ${ON}\n		tgt ${O}/a.o ${O}/c.o\n"
		"	else\n		tgt ${O}/a.o ${O}/d.o\n	endif\n"
		"}\n"
		"names {\n	tgt ${O}/x-1.o ${O}/x_1.o ${O}/y/x_1.o\n}\n"
		"own {\n"
		"	if ${ON}\n		1 {\n			tgt ${O}/o.o\n"
		"			cmd ${T} cat ${tgt}\n		}\n"
		"	else\n		2 {\n			tgt ${O}/o.o\n"
		"			cmd ${T} cat ${tgt} ${S}/a.c\n"
		"		}\n	endif\n"
		"	if ${ON}\n		tgt ${O}/o.o\n	endif\n"
		"	if !${ON}\n		tgt ${O}/o.o\n	endif\n"
		"}\n"
		"link {\n	tgt ${O}/l\n	objs ${O}/z.o\n"
		"	cmd ${T} cat ${tgt} ${objs}\n}\n";

	put(DIR "a.c", "");
	put(DIR "c.c", "");
	put(DIR "d.c", "");
	put(DIR "e.c", "");
	/* A file that is only in other lines has no rule. */
	check(build(text, "in_dep") == MUNTI_EDATA);
	says("build.arbo:10: no rule for 'build/e.o', and no such file\n"
	     "  for 'in_dep'");
	check(build(text, "link") == MUNTI_ECMD);
	ran("cat build/l build/z.o\n");
	/* The words are compared as they are written, before the evaluation. */
	check(build(text, "in_value") == MUNTI_EDATA);
	says("build.arbo:14: no rule for 'build/e.o', and no such file\n"
	     "  for 'in_value'");
	check(build(text, "has_cmd") == MUNTI_EDATA);
	says("build.arbo:17: no rule for 'build/e.o', and no such file\n"
	     "  for 'has_cmd'");
	/* A file in both branches of an `if`. */
	check(!build(text, "cond"));
	ran("cc build/a.d build/a.o a.c\ncc build/c.d build/c.o c.c\n");
	check(!build(text, "cond", "ON=0"));
	ran("cc build/d.d build/d.o d.c\n");
	/* Files with the same name for the rule. */
	put(DIR "x-1.c", "");
	put(DIR "x_1.c", "");
	put(DIR "y/x_1.c", "");
	check(!build(text, "names"));
	ran("cc build/x-1.d build/x-1.o x-1.c\n"
	    "cc build/x_1.d build/x_1.o x_1.c\n"
	    "cc build/y/x_1.d build/y/x_1.o y/x_1.c\n");
	check(!build(text, "names.MUNTI_x_1_o", "names.MUNTI_x_1_o_2"));
	ran(NOTHING);
	/* Rules for a file in both branches of an `if`. */
	check(!build(text, "own"));
	ran("cat build/o.o\n");
	check(!build(text, "own", "ON=0"));
	ran("cat build/o.o a.c\n");
	clean();
}

/* A file from a file from a file. Each one is in a `tgt`. */
static void stem_chain(void)
{
	static const char text[] =
		BASE
		"yacc {\n	tgt ${S}/${stem}.c\n	dep ${S}/${stem}.y\n"
		"	cmd ${T} cat ${tgt} ${dep}\n}\n"
		"app {\n	tgt ${O}/a.o ${S}/a.c\n}\n"
		"no {\n	tgt ${O}/d.o\n}\n"
		/* It has a block with its own files. */
		"gen {\n	tgt ${O}/${stem}.g\n	dep ${h.tgt}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n"
		"	h {\n		tgt ${O}/${stem}.h\n"
		"		dep ${S}/${stem}.y\n"
		"		cmd ${T} cat ${tgt} ${dep}\n	}\n}\n"
		"g {\n	tgt ${O}/c.g\n}\n"
		/* A block without a command in it gets no other rule. */
		"prog {\n	tgt ${O}/${stem}.p\n	dep ${objs.tgt}\n"
		"	cmd ${T} cat ${tgt} ${dep}\n"
		"	objs {\n		tgt ${O}/${stem}.o\n	}\n}\n"
		"p {\n	tgt ${O}/c.p\n}\n";

	put(DIR "a.y", "");
	put(DIR "c.y", "");
	put(DIR "d.y", "");
	check(!build(text, "app"));
	ran("cat a.c a.y\ncc build/a.d build/a.o a.c\n");
	check(!build(text, "app.MUNTI_a_c"));
	ran(NOTHING);
	check(build(text, "no") == MUNTI_EDATA);
	says("build.arbo:4: no rule for 'd.c', and no such file\n"
	     "  for 'no.MUNTI_d_o' from build.arbo:17");
	check(!build(text, "g"));
	ran("cat build/c.h c.y\ncat build/c.g build/c.h\n");
	check(build(text, "p") == MUNTI_EDATA);
	says("build.arbo:34: no rule for 'build/c.o', and no such file\n"
	     "  for 'p.MUNTI_c_p' from build.arbo:41");
	clean();
}

/* The `dep` next to a `tgt` that stem rules make. */
static void stem_dep(void)
{
	static const char text[] =
		BASE
		"app {\n"
		"	version {\n"
		"		tgt ${O}/version.h\n"
		"		dep ${S}/version.in\n"
		"		cmd ${T} cat ${tgt} ${dep}\n"
		"	}\n"
		"	with_version {\n"
		"		tgt ${O}/a.o ${O}/b.o\n"
		"		dep ${version.tgt}\n"
		"	}\n"
		"	tgt ${with_version.tgt} ${O}/c.o\n"
		"}\n"
		"loop {\n	tgt ${O}/d.o\n	dep ${tgt}\n}\n"
		"none {\n	tgt ${O}/d.o\n	dep ${S}/none\n}\n";

	put(DIR "version.in", "");
	put(DIR "a.c", "");
	put(DIR "b.c", "");
	put(DIR "c.c", "");
	put(DIR "d.c", "");
	/* They are needed before the file, also when only the file is built. */
	check(!build(text, DIR "build/b.o"));
	ran("cat build/version.h version.in\ncc build/b.d build/b.o b.c\n");
	check(!build(text, "app"));
	ran("cc build/a.d build/a.o a.c\ncc build/c.d build/c.o c.c\n");
	check(!build(text, "app"));
	ran(NOTHING);
	put(DIR "version.in", "");
	check(!build(text, "app"));
	ran("cat build/version.h version.in\n"
	    "cc build/a.d build/a.o a.c\ncc build/b.d build/b.o b.c\n");
	check(build(text, "loop") == MUNTI_EDATA);
	says("build.arbo:22: 'build/d.o' needs itself\n  for 'loop'");
	/* The message has the block with the line. */
	check(build(text, DIR "build/d.o") == MUNTI_EDATA);
	says("build.arbo:22: 'build/d.o' needs itself\n  for 'loop'");
	check(build(text, "none") == MUNTI_EDATA);
	says("build.arbo:26: no rule for 'none', and no such file\n"
	     "  for 'none'");
	clean();
}

/*
 * The file of a component can also be the project file. Each file includes
 * the settings, and munti builds the first rule after them.
 */
static void component_alone(void)
{
	static const char log[] =
		"include test-munti.dir/base.arbo\n"
		"log ${log.tgt}\n"
		"log {\n"
		"	tgt ${O}/log\n"
		"	dep ${S}/test-munti.dir/in\n"
		"	cmd ${T} cat ${tgt} ${dep}\n"
		"}\n";

	put(DIR "base.arbo", "O ${S}/build\nfirst.cmd ${T} exit 1\n");
	put(DIR "in", "1");
	/* In the directory where munti starts, `S` is `.`. */
	check(!build_args("build.arbo", log, (const char *)NULL));
	ran("cat build/log ./in\n");

	put(DIR "log/build.arbo", log);
	put(DIR "log/test-munti.dir/base.arbo", "include ../../base.arbo\n");
	put(DIR "log/test-munti.dir/in", "2");
	check(!build("include base.arbo\ninclude log/build.arbo\n"
		     "all.dep ${log}\n"));
	ran("cat build/log log/in\n");
	clean();
}

static void values(void)
{
	static const char text[] =
		"O ${S}/build\nA 1\nA 2\n"
		"x {\n	B 3\n	cmd ${T} exit 0 ${A} ${B}\n}\n";
	static const char *const bad[] = { "x", NULL };
	const struct munti_opts opts = { NULL, bad, 1, NULL };

	check(!build(text));
	ran("exit 0 1 2 3\n");
	check(!build(text, "A=", "x.B=\"a  b\" ${A} it's"));
	ran("exit 0 'a  b' 'it'\\''s'\n");
	check(!build(text, "A=1", "A=${x.B}=4"));
	ran("exit 0 3=4 3\n");
	check(munti_build_text("x", "", 0, &opts, &msg) == MUNTI_EINVAL);
	says("no '=' in 'x'");
	/* munti gives `S` and `O`, so they need no line in the files. */
	check(!build("x.cmd ${T} exit 0 ${S} ${O}\n", "S=a", "O=b"));
	ran("exit 0 a b\n");
	check(build(text, "C=1") == MUNTI_EDATA);
	says("no value 'C' in the files");
	check(build(text, "x=1") == MUNTI_EDATA);
	says("no value 'x' in the files");
	check(build(text, "=1") == MUNTI_EDATA);
	says("no value '' in the files");
	check(build(text, "A=\"") == MUNTI_EDATA);
	says("'\"' is not a valid value");
	check(build(text, "A=${NO}") == MUNTI_EDATA);
	says("the command line: unknown name 'NO'");
	check(build(text, "x.B=${NO}") == MUNTI_EDATA);
	says("the command line: unknown name 'NO'\n  for 'x'");
	clean();
}

static void messages(void)
{
	put_components();
	put(DIR "x", "");
	/* An error in a stem rule has the place of the file too. */
	check(build("app {\n	include log/log.arbo\n	O ${S}/build\n"
		    "	dep ${*.objs}\n}\n"
		    "cc {\n	tgt ${O}/${stem}.o\n	cmd ${CC}\n}\n",
		    "app") == MUNTI_EDATA);
	says("build.arbo:8: unknown name 'CC'\n"
	     "  for 'app.log.objs.MUNTI_log_o' from log/log.arbo:4");
	check(build("O ${S}/build\nx {\n	dep ${O}/a\n"
		    "	dep ${O}/a ${O}/b\n}\n"
		    "a {\n	tgt ${O}/a\n	cmd ${T} cat ${tgt}\n}\n") ==
	      MUNTI_EDATA);
	says("build.arbo:4: no rule for 'build/b', and no such file\n"
	     "  for 'x'");
	/* munti looks for all files before it runs a command. */
	ran("");
	check(build("O ${S}/build\n"
		    "a {\n	tgt ${O}/a\n	dep ${O}/b\n	cmd x\n}\n"
		    "b {\n	tgt ${O}/b\n	dep ${O}/a\n	cmd x\n}\n") ==
	      MUNTI_EDATA);
	says("build.arbo:9: 'build/a' needs itself\n  for 'b'");
	check(build("O ${S}/build\nx {\n	tgt ${O}/y ${O}/x\n"
		    "	cmd ${T} exit 0\n	cmd ${T} cat ${O}/y\n}\n") ==
	      MUNTI_ECMD);
	says("build.arbo:5: the command did not make 'build/x'\n  for 'x'");
	check(build("O ${S}/build\nx {\n	tgt ${O}/x\n"
		    "	depfile ${O}/x.d\n	cmd ${T} cat ${O}/x\n}\n") ==
	      MUNTI_ECMD);
	says("build.arbo:5: cannot read 'build/x.d': "
	     "No such file or directory\n  for 'x'");
	check(build("O ${S}/build\nx {\n	cmd ${S}/none\n}\n") ==
	      MUNTI_ECMD);
	says("build.arbo:3: cannot run 'none': No such file or directory\n"
	     "  for 'x'");
	/* The error is not in the last line that arbo looked at. */
	check(build("O ${S}/build\nif ${NO}\n	A 1\nendif\n") ==
	      MUNTI_EDATA);
	says("build.arbo:2: unknown name 'NO'");
	check(build("x {\n	y ${z}\n	z ${y}\n}\n") == MUNTI_EDATA);
	check(strstr(msg.buf, "loop: ") != NULL);
	check(build("O ${S}/build\nx {\n") == MUNTI_EDATA);
	check(!strncmp(msg.buf, "build.arbo:", 11));
	check(build("include none.arbo\n") == MUNTI_EDATA);
	says("build.arbo:1: cannot read 'none.arbo': "
	     "No such file or directory");
	clean();
}

static void project_file(void)
{
	static const char text[] =
		"O ${S}/build\nx {\n	dep ${S}/build.arbo\n	Z\n}\n";
	struct bazo_sbuf m = BAZO_SBUF_INIT;
	struct bazo_stat st;

	put(DIR "build.arbo", text);
	/* A rule without `cmd` runs nothing. */
	check(!munti_build_file(DIR "build.arbo", NULL, &m) && !m.len);
	check(!munti_build_file(DIR "build.arbo", NULL, NULL));
	check(!munti_build_text(DIR "build.arbo", text, strlen(text), NULL,
				NULL));
	check(bazo_stat(STATE, &st) == BAZO_ENOENT);
	check(munti_build_file(DIR "none", NULL, &m) == MUNTI_ENOENT);
	check(same(m.buf, "cannot read '" DIR "none': "
			  "No such file or directory"));
	check(munti_build_file(DIR "none", NULL, NULL) == MUNTI_ENOENT);
	check(munti_build_text("x", NULL, 0, NULL, NULL) == MUNTI_EDATA);
	bazo_sbuf_release(&m);
	clean();
}

/* Commands that run at the same time. Each one waits for the other two. */
static void jobs(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"MS 20000\n"
		"all.dep ${a.tgt} ${b.tgt} ${c.tgt}\n"
		"a {\n	tgt ${O}/a\n"
		"	cmd ${T} meet ${MS} ${tgt} ${all.dep}\n}\n"
		"b {\n	tgt ${O}/b\n"
		"	cmd ${T} meet ${MS} ${tgt} ${all.dep}\n}\n"
		"c {\n	tgt ${O}/c\n"
		"	cmd ${T} meet ${MS} ${tgt} ${all.dep}\n}\n";
	static const char waits[] =
		"O ${S}/build\n"
		"all.dep ${^*.tgt}\n"
		"a {\n	tgt ${O}/a\n	cmd ${T} meet 20000 ${tgt}\n}\n"
		"b {\n	tgt ${O}/b\n	dep ${a.tgt}\n"
		"	cmd ${T} meet 20000 ${tgt}\n}\n"
		"c {\n	tgt ${O}/c\n"
		"	cmd ${T} meet 20000 ${tgt} ${b.tgt}\n}\n"
		"d {\n	tgt ${O}/d\n	cmd ${T} meet 20000 ${tgt}\n}\n";

	note(DIR "build/a");
	note(DIR "build/b");
	note(DIR "build/c");
	note(DIR "build/d");
	nr_jobs = 3;
	check(!build(text));
	ran("meet 20000 build/a build/a build/b build/c\n"
	    "meet 20000 build/b build/a build/b build/c\n"
	    "meet 20000 build/c build/a build/b build/c\n");
	check(!build(text));
	ran(NOTHING);
	/* With two jobs, c does not start before a or b has ended. */
	check(!bazo_remove(DIR "build/c"));
	nr_jobs = 2;
	check(build(text, "MS=100") == MUNTI_ECMD);
	ran("meet 100 build/a build/a build/b build/c\n"
	    "meet 100 build/b build/a build/b build/c\n");
	/* b had to wait for a. c ends only when b has started, so d is last. */
	check(!bazo_remove(DIR "build/b"));
	check(!build(waits));
	ran("meet 20000 build/a\nmeet 20000 build/c build/b\n"
	    "meet 20000 build/b\nmeet 20000 build/d\n");
	/* 0 is the number of CPUs. */
	nr_jobs = 0;
	put_components();
	check(!build(programs));
	check(has(DIR "build/app.elf", DIR "log/log.h" DIR "log/log.h"));
	check(has(DIR "build/boot/boot.elf", DIR "log/log.h" DIR "log/log.h"));
	check(!build(programs));
	ran(NOTHING);
	nr_jobs = 1;
	clean();
}

/* The next number of a simple random generator, below nr. */
static size_t next_random(unsigned long *seed, size_t nr)
{
	*seed = (*seed * 1103515245ul + 12345ul) & 0x7ffffffful;
	return (size_t)(*seed >> 16) % nr;
}

/* The rules in jobs_order(), in levels of 6 rules. */
#define NR_RULES 24

/*
 * Write rules that need three random rules of the levels before. The file of
 * a rule has one 'x' and the text of the files that it needs. So its length is
 * wrong when the command starts too early.
 */
static void add_rules(struct bazo_sbuf *text, unsigned long *seed, size_t *len)
{
	size_t need;
	int i;
	int k;

	check(!bazo_sbuf_addstr(text, "O ${S}/build\n"));
	for (i = 0; i < NR_RULES; i++) {
		len[i] = 1;
		check(!bazo_sbuf_addf(text, "all.dep ${O}/%d\nr%d {\n"
				      "	tgt ${O}/%d\n	dep ${S}/in\n",
				      NR_RULES - 1 - i, i, i));
		for (k = 0; k < 3 && i >= 6; k++) {
			need = next_random(seed, (size_t)(i - i % 6));
			len[i] += len[need];
			check(!bazo_sbuf_addf(text, "	dep ${O}/%d\n",
					      (int)need));
		}
		check(!bazo_sbuf_addstr(text, "	cmd ${T} exit 0\n"
					"	cmd ${T} cat ${tgt} ${dep}\n"
					"}\n"));
	}
}

static void jobs_order(void)
{
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf file = BAZO_SBUF_INIT;
	unsigned long seed = 1;
	size_t len[NR_RULES];
	int i;

	put(DIR "in", "x");
	for (nr_jobs = 1; nr_jobs < 7; nr_jobs++) {
		bazo_sbuf_setlen(&text, 0);
		add_rules(&text, &seed, len);
		/* Without the state file, all commands run again. */
		check(nr_jobs == 1 || !bazo_remove(STATE));
		check(!build(text.buf));
		for (i = 0; i < NR_RULES; i++) {
			bazo_sbuf_setlen(&path, 0);
			bazo_sbuf_setlen(&file, 0);
			check(!bazo_sbuf_addf(&path, DIR "build/%d", i));
			check(!bazo_read_file(path.buf, &file));
			check(file.len == len[i]);
			note(path.buf);
		}
		check(!build(text.buf));
		ran(NOTHING);
	}
	nr_jobs = 1;
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&file);
	clean();
}

/* After an error, the commands that run still end, but no new one starts. */
static void jobs_error(void)
{
	static const char text[] =
		"O ${S}/build\n"
		"BAD ${S}/none\n"
		"all.dep ${^*.tgt}\n"
		"a {\n	tgt ${O}/a\n	cmd ${T} cat ${tgt}\n}\n"
		"b {\n	tgt ${O}/b\n	cmd ${T} cat ${tgt}\n"
		"	cmd ${T} exit 0\n}\n"
		"c {\n	tgt ${O}/c\n	cmd ${T} exit 0\n}\n"
		"d {\n	tgt ${O}/d\n	cmd ${BAD} cat ${tgt}\n}\n"
		"e {\n	tgt ${O}/e\n	dep ${a.tgt}\n"
		"	cmd ${T} cat ${tgt}\n}\n"
		"f {\n	tgt ${O}/f\n	cmd ${T} cat ${tgt}\n}\n";
	int err;

	note(DIR "build/a");
	note(DIR "build/b");
	put(DIR "build/f", "old");
	nr_jobs = 6;
	/* c has an error too, but later: it does not make its file. */
	check(build(text) == MUNTI_ECMD);
	ran("cat build/a\ncat build/b\nexit 0\nnone cat build/d\n");
	says("build.arbo:19: cannot run 'none': No such file or directory\n"
	     "  for 'd'");
	check(has(DIR "build/f", "old"));
	/* Here d has another error code. The first one counts. */
	put(DIR "in", "");
	err = build(text, "d.tgt=" DIR "in/d");
	check(err && err != MUNTI_ECMD);
	/* a is made. b is not, because its second command did not run. */
	nr_jobs = 1;
	check(!build(text, "BAD=${T}", "c.cmd=${T} cat ${tgt}"));
	ran("cat build/b\nexit 0\ncat build/c\ncat build/d\ncat build/e\n"
	    "cat build/f\n");
	clean();
}

/*
 * Fail the first allocation of a build, then the second, and so on. Return the
 * result of the build where all of them are good.
 */
static int build_nomem(const char *text, const char *value)
{
	const char *values[] = { value, NULL };
	const struct munti_opts opts = { NULL, values, 3, NULL };
	struct bazo_stat st;
	int is_exact;
	int err;
	int n;

	/* Windows needs memory to look for a file. Then munti finds none. */
	test_fail_alloc(1);
	is_exact = !bazo_stat(DIR "a.c", &st);
	for (n = 1;; n++) {
		if (bazo_remove(DIR "build/a.o") ||
		    bazo_remove(DIR "build/b.o"))
			(void)0;
		bazo_sbuf_release(&msg);
		test_fail_alloc(n);
		err = munti_build_text(DIR "build.arbo", text, strlen(text),
				       &opts, &msg);
		if (test_fail_alloc(0))
			return err;
		check(err == MUNTI_ENOMEM ? !msg.len : !is_exact);
	}
}

static void nomem(void)
{
	struct bazo_sbuf text = BAZO_SBUF_INIT;

	put(DIR "a.h", "");
	put(DIR "a.c", DIR "a.h");
	put(DIR "b.c", "");
	note(DIR "build/a.o");
	note(DIR "build/a.d");
	note(DIR "build/b.o");
	note(DIR "build/b.d");
	check(!bazo_sbuf_addstr(&text, BASE "A 0\n"
				"app {\n	objs.tgt ${O}/a.o ${O}/b.o\n"
				"	tgt ${O}/app\n	dep ${objs.tgt}\n"
				"	cmd ${T} cat ${tgt} ${dep}\n}\nT "));
	check(!arbo_quote(test_program, &text));
	check(!bazo_sbuf_addstr(&text, " --munti\n"));
	check(!build_nomem(text.buf, "A=1"));
	check(has(DIR "build/app", DIR "a.h"));
	/* The message of an error needs memory too. */
	check(build_nomem(text.buf, "NO=1") == MUNTI_EDATA);
	says("no value 'NO' in the files");
	bazo_sbuf_release(&text);
	clean();
}

void test_munti(void)
{
	test("munti/strerror", strerror_text);
	test("munti/programs", two_programs);
	test("munti/goals", goals);
	test("munti/file_first", file_first);
	test("munti/changes", changes);
	test("munti/old_time", old_time);
	test("munti/headers", headers);
	test("munti/made_headers", made_headers);
	test("munti/depfile", depfile);
	test("munti/state", state);
	test("munti/state_path", state_path);
	test("munti/source_dir", source_dir);
	test("munti/several_targets", several_targets);
	test("munti/directories", directories);
	test("munti/directory_failed", directory_failed);
	test("munti/stem", stem);
	test("munti/stem_files", stem_files);
	test("munti/stem_chain", stem_chain);
	test("munti/stem_dep", stem_dep);
	test("munti/component_alone", component_alone);
	test("munti/values", values);
	test("munti/messages", messages);
	test("munti/project_file", project_file);
	test("munti/jobs", jobs);
	test("munti/jobs_order", jobs_order);
	test("munti/jobs_error", jobs_error);
	test("munti/nomem", nomem);
}
