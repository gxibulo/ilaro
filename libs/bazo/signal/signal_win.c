#include <signal.h>
#include <stdlib.h>
#include <windows.h>

#include "bazo/error/error.h"
#include "bazo/signal/signal.h"

/* The functions for SIGINT. */
static void (*stack[16])(int sig);
static int n;

/*
 * Windows calls on_event() in a new thread, while the program goes on. This
 * thread has the lock until its function returns.
 */
static CRITICAL_SECTION lock;
static int ready;

/* Ctrl+C, Ctrl+Break, or the console closes. */
static BOOL WINAPI on_event(DWORD event)
{
	int found;

	(void)event;
	EnterCriticalSection(&lock);
	found = n && stack[n - 1] != SIG_DFL;
	if (found && stack[n - 1] != SIG_IGN)
		stack[n - 1](SIGINT);
	LeaveCriticalSection(&lock);
	/* Without a function, Windows ends the program. */
	return found;
}

void bazo_signal_push(int sig, void (*fn)(int sig))
{
	if (sig != SIGINT)
		return;
	if (!ready) {
		InitializeCriticalSection(&lock);
		SetConsoleCtrlHandler(on_event, TRUE);
		ready = 1;
	}
	EnterCriticalSection(&lock);
	if (n == 16)
		BAZO_BUG("cannot add a function for signal %d", sig);
	stack[n] = n && stack[n - 1] == SIG_IGN ? SIG_IGN : fn;
	n++;
	LeaveCriticalSection(&lock);
}

void bazo_signal_pop(int sig)
{
	if (sig != SIGINT)
		return;
	if (ready)
		EnterCriticalSection(&lock);
	if (!n)
		BAZO_BUG("no function for signal %d", sig);
	n--;
	LeaveCriticalSection(&lock);
}

void bazo_signal_push_common(void (*fn)(int sig))
{
	bazo_signal_push(SIGINT, fn);
}

void bazo_signal_pop_common(void)
{
	bazo_signal_pop(SIGINT);
}

void bazo_signal_raise(int sig)
{
	void (*fn)(int sig);

	bazo_signal_pop(sig);
	fn = sig == SIGINT && n ? stack[n - 1] : SIG_DFL;
	if (fn == SIG_DFL)
		_Exit(128 + sig);
	if (fn != SIG_IGN)
		fn(sig);
}
