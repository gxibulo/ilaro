#include <stdio.h>
#include <string.h>

#include "bazo/os/os.h"
#include "test.h"

const char *test_program;

static char **names;	/* test names from the command line */
static int nnames;
static int count;	/* tests run */
static int failed;	/* tests with a failed check */
static int bad;		/* the running test has a failed check */

void test_check_failed(const char *file, int line, const char *expr)
{
	printf("# %s:%d: check failed: %s\n", file, line, expr);
	fflush(stdout);
	bad = 1;
}

/* No names select every test. "sbuf" selects "sbuf" and "sbuf/...". */
static int selected(const char *name)
{
	size_t len;
	int i;

	if (!nnames)
		return 1;
	for (i = 0; i < nnames; i++) {
		len = strlen(names[i]);
		if (!strncmp(name, names[i], len) &&
		    (name[len] == '\0' || name[len] == '/'))
			return 1;
	}
	return 0;
}

void test(const char *name, void (*fn)(void))
{
	if (!selected(name))
		return;
	bad = 0;
	fn();
	test_fail_alloc(0);
	count++;
	failed += bad;
	/* Flushed, so that after a crash the output shows the last test. */
	printf("%s %d - %s\n", bad ? "not ok" : "ok", count, name);
	fflush(stdout);
}

int bazo_main(int argc, char **argv)
{
	test_program = argv[0];
	/* The tests of proc, signal and munti start this program again. */
	if (argc > 1 && !strcmp(argv[1], "--child"))
		return test_proc_child(argc - 2, argv + 2);
	if (argc > 1 && !strcmp(argv[1], "--signal"))
		return test_signal_child(argc - 2, argv + 2);
	if (argc > 1 && !strcmp(argv[1], "--munti"))
		return test_munti_child(argc - 2, argv + 2);
	names = argv + 1;
	nnames = argc - 1;

	test_alloc();
	test_arbo();
	test_error();
	test_io();
	test_list();
	test_munti();
	test_path();
	test_pool();
	test_proc();
	test_sbuf();
	test_signal();
	test_smap();
	test_svec();
	test_utf16();

	if (!count) {
		fprintf(stderr, "no test matches the names\n");
		return 1;
	}
	printf("1..%d\n", count);
	return failed ? 1 : 0;
}
