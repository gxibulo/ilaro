#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/proc/proc.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/signal/signal.h"
#include "test.h"

static volatile sig_atomic_t flag;

static void set_flag(int sig)
{
	flag = sig;
}

/*
 * A function for a signal cannot call printf(). These three can, because
 * here a signal never comes in the middle of another function.
 */
static void a(int sig)
{
	printf("a");
	fflush(stdout);
	bazo_signal_raise(sig);
}

static void b(int sig)
{
	printf("b");
	fflush(stdout);
	bazo_signal_raise(sig);
}

/* bazo_signal_raise() returns when the function of the push before returns. */
static void go_on(int sig)
{
	bazo_signal_raise(sig);
	printf("%d", flag == sig);
}

/* exit() calls this, but not when a signal ends the program. */
static void at_exit(void)
{
	printf(" exit");
}

/*
 * A program with functions for signals. argv[0] is the command, and argv[1]
 * is the number of a signal. It ends with 5 when the signal does not end it.
 */
int test_signal_child(int argc, char **argv)
{
	const char *cmd = argc == 2 ? argv[0] : "";
	const char *other[] = { test_program, "--child", "raise", NULL };
	struct bazo_proc proc = BAZO_PROC_INIT;
	int sig = argc == 2 ? atoi(argv[1]) : 0;
	int st = 99;
	int i;

	atexit(at_exit);
	/* The commands that use only bazo_signal_raise() work on Windows. */
	if (!strcmp(cmd, "raise")) {
		bazo_signal_push(sig, a);
		bazo_signal_push(sig, b);
		bazo_signal_push(sig, set_flag);
		bazo_signal_raise(sig);
	}
	if (!strcmp(cmd, "pop")) {
		bazo_signal_push_common(a);
		bazo_signal_push_common(b);
		bazo_signal_push_common(b);
		bazo_signal_pop_common();
		bazo_signal_raise(sig);
	}
	if (!strcmp(cmd, "ignore")) {
		bazo_signal_push(sig, SIG_IGN);
		bazo_signal_push(sig, a);
		bazo_signal_push(sig, b);
		bazo_signal_raise(sig);
	}
	/* The program goes on, also after the second signal. */
	if (!strcmp(cmd, "flag")) {
		bazo_signal_push_common(set_flag);
		for (i = 0; i < 2; i++) {
			flag = 0;
			raise(sig);
			printf("%d", flag == sig);
		}
	}
	if (!strcmp(cmd, "clean")) {
		bazo_signal_push_common(a);
		bazo_signal_push_common(b);
		raise(sig);
	}
	if (!strcmp(cmd, "default")) {
		bazo_signal_push_common(a);
		bazo_signal_pop_common();
		raise(sig);
	}
	/* The caller of the program ignores the signal, as nohup does. */
	if (!strcmp(cmd, "nohup")) {
		signal(sig, SIG_IGN);
		bazo_signal_push(sig, a);
		raise(sig);
		bazo_signal_pop(sig);
		raise(sig);
	}
	if (!strcmp(cmd, "return")) {
		bazo_signal_push(sig, set_flag);
		bazo_signal_push(sig, go_on);
		raise(sig);
	}
	if (!strcmp(cmd, "one")) {
		bazo_signal_push(sig, a);
		raise(sig);
	}
	/* Start a program that sends SIGTERM to itself. */
	if (!strcmp(cmd, "start")) {
		bazo_signal_push(sig, a);
		proc.argv = other;
		return bazo_proc_run(&proc, &st) ? 98 : st;
	}
	return 5;
}

/* Run the program above. Check its exit code and its stdout. */
static int run(const char *cmd, int sig, int status, const char *out)
{
	const char *argv[] = { test_program, "--signal", cmd, NULL, NULL };
	struct bazo_proc proc = BAZO_PROC_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	char num[16];
	int st = 99;
	int same;

	snprintf(num, sizeof(num), "%d", sig);
	argv[3] = num;
	proc.argv = argv;
	check(!bazo_proc_capture(&proc, &sb, &st));
	same = st == status && !strcmp(sb.buf, out);
	bazo_sbuf_release(&sb);
	return same;
}

/* The functions run from the last one to the first one. */
static void order(void)
{
	check(run("raise", SIGINT, 128 + SIGINT, "ba"));
	check(run("pop", SIGINT, 128 + SIGINT, "a"));
}

/* A signal that is ignored stays ignored. */
static void ignore(void)
{
	check(run("ignore", SIGINT, 5, " exit"));
}

/* Windows has no SIGHUP, and there raise() does not do what Ctrl+C does. */
#ifdef SIGHUP
static void signals(void)
{
	/* The last one also writes a core file when it ends a program. */
	static const int common[] = {
		SIGINT, SIGHUP, SIGTERM, SIGPIPE, SIGQUIT,
	};
	int i;

	for (i = 0; i < 5; i++)
		check(run("flag", common[i], 5, "11 exit"));
	for (i = 0; i < 4; i++) {
		check(run("clean", common[i], 128 + common[i], "ba"));
		check(run("default", common[i], 128 + common[i], ""));
		check(run("nohup", common[i], 5, " exit"));
	}
	check(run("return", SIGTERM, 5, "1 exit"));
	/* The default action of this one does not end the program. */
	check(run("one", SIGCHLD, 5, "a exit"));
}

/* The functions do not run in a program that the program starts. */
static void start(void)
{
	check(run("start", SIGTERM, 128 + SIGTERM, " exit"));
}
#endif

void test_signal(void)
{
	test("signal/order", order);
	test("signal/ignore", ignore);
#ifdef SIGHUP
	test("signal/signals", signals);
	test("signal/start", start);
#endif
}
