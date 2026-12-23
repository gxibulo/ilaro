/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include <signal.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/signal/signal.h"

/* For each signal, what was before each push. */
static struct {
	void (*old[16])(int sig);
	int n;
} stack[32];

static const int common[] = { SIGINT, SIGHUP, SIGTERM, SIGQUIT, SIGPIPE };

static void set(int sig, void (*fn)(int sig))
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = fn;
	/* When fn returns, a read or a write goes on. */
	sa.sa_flags = SA_RESTART;
	sigemptyset(&sa.sa_mask);
	sigaction(sig, &sa, NULL);
}

void bazo_signal_push(int sig, void (*fn)(int sig))
{
	struct sigaction sa;
	sigset_t all;
	sigset_t mask;

	if (sig < 1 || sig > 31 || stack[sig].n == 16)
		BAZO_BUG("cannot add a function for signal %d", sig);
	/* A function must not run when only a part is changed. */
	sigfillset(&all);
	sigprocmask(SIG_SETMASK, &all, &mask);
	sigaction(sig, NULL, &sa);
	stack[sig].old[stack[sig].n++] = sa.sa_handler;
	if (sa.sa_handler != SIG_IGN)
		set(sig, fn);
	sigprocmask(SIG_SETMASK, &mask, NULL);
}

void bazo_signal_pop(int sig)
{
	sigset_t all;
	sigset_t mask;

	if (sig < 1 || sig > 31 || !stack[sig].n)
		BAZO_BUG("no function for signal %d", sig);
	sigfillset(&all);
	sigprocmask(SIG_SETMASK, &all, &mask);
	set(sig, stack[sig].old[--stack[sig].n]);
	sigprocmask(SIG_SETMASK, &mask, NULL);
}

void bazo_signal_push_common(void (*fn)(int sig))
{
	size_t i;

	for (i = 0; i < sizeof(common) / sizeof(*common); i++)
		bazo_signal_push(common[i], fn);
}

void bazo_signal_pop_common(void)
{
	size_t i;

	for (i = 0; i < sizeof(common) / sizeof(*common); i++)
		bazo_signal_pop(common[i]);
}

void bazo_signal_raise(int sig)
{
	struct sigaction sa;
	sigset_t set;
	size_t i;

	bazo_signal_pop(sig);
	/* The system blocks a signal while its function runs. */
	sigemptyset(&set);
	sigaddset(&set, sig);
	sigprocmask(SIG_UNBLOCK, &set, NULL);
	raise(sig);
	/* raise() does not end process 1, for example in a container. */
	sigaction(sig, NULL, &sa);
	for (i = 0; i < sizeof(common) / sizeof(*common); i++)
		if (common[i] == sig && sa.sa_handler == SIG_DFL)
			_Exit(128 + sig);
}
