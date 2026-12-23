#ifndef BAZO_SIGNAL_H
#define BAZO_SIGNAL_H

#include <signal.h>

/**
 * bazo_signal_push() - Set the function that runs when a signal comes.
 * @sig: The signal, for example SIGINT.
 * @fn:  The function. It gets @sig. SIG_IGN ignores the signal.
 *
 * @fn runs instead of the function of the push before, until
 * bazo_signal_pop() or bazo_signal_raise() removes it. When @fn returns, the
 * program goes on.
 *
 * @fn can run at any moment, in the middle of other code. So it can do only
 * a few things: set a variable of the type volatile sig_atomic_t, and call
 * bazo_signal_raise(), bazo_remove() or a function that POSIX calls
 * async-signal-safe. The README has the details.
 *
 * A signal that is ignored stays ignored: @fn does not run.
 *
 * On Windows, the only signal is SIGINT. It comes on Ctrl+C, on Ctrl+Break
 * and when the console closes. A push for another signal does nothing.
 */
void bazo_signal_push(int sig, void (*fn)(int sig));

/**
 * bazo_signal_pop() - Remove the function of the last push.
 * @sig: The signal of the push.
 *
 * After it, the signal does the same as before the push. On Windows, it
 * waits until a function that runs has returned.
 */
void bazo_signal_pop(int sig);

/**
 * bazo_signal_push_common() - bazo_signal_push() for the common signals.
 * @fn: The function.
 *
 * The common signals are the ones that end a program from outside: SIGINT,
 * SIGHUP, SIGTERM, SIGQUIT and SIGPIPE. On Windows, it is only SIGINT.
 */
void bazo_signal_push_common(void (*fn)(int sig));

/**
 * bazo_signal_pop_common() - bazo_signal_pop() for the common signals.
 */
void bazo_signal_pop_common(void);

/**
 * bazo_signal_raise() - Remove the last function and send the signal again.
 * @sig: The signal of the push.
 *
 * The function of the push before runs, or the default action when there is
 * none. The default action of the common signals ends the program. The
 * buffers of its streams, also of stdout, are not written out.
 *
 * It returns when the function of the push before returns.
 */
void bazo_signal_raise(int sig);

#endif
