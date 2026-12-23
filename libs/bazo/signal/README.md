# signal

Functions that run when a signal comes, for example Ctrl+C or `kill`. Each
part of a program can add its own function, and does not have to know the
others. git has the same in its `sigchain`.

## Use

A function that cleans up and then lets the signal end the program:

```c
#include "bazo/io/io.h"
#include "bazo/signal/signal.h"

static void cleanup(int sig)
{
	(void)!bazo_remove("out.tmp");	/* the file may not exist yet */
	bazo_signal_raise(sig);
}

bazo_signal_push_common(cleanup);
err = make_and_use("out.tmp");
if (!err)
	err = bazo_remove("out.tmp");
bazo_signal_pop_common();
return err;
```

A function that only sets a flag. The program stops its work and then ends
by the signal:

```c
static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
	stop = sig;
}

bazo_signal_push(SIGINT, on_signal);
bazo_signal_push(SIGTERM, on_signal);
while (!stop && more_work())
	work();
fflush(stdout);
if (stop)
	bazo_signal_raise(stop);
```

## The functions of a signal

- When a signal comes, only the function of the last push runs.
- `bazo_signal_raise()` removes this function and sends the signal again.
  So the function of the push before runs, and at the end the default
  action, which ends the program.
- When a function returns without `bazo_signal_raise()`, the program goes
  on. On POSIX, a read, a write or a wait goes on too.
- Every push needs its `bazo_signal_pop()` or `bazo_signal_raise()`.
- A signal that is ignored stays ignored. So a program that was started
  with `nohup` goes on when its terminal closes.
- `bazo_signal_push(sig, SIG_IGN)` ignores a signal until the pop. A
  program that is started meanwhile ignores it too, but not on Windows.
  Other functions do not run in a started program.

The caller of the program sees that the signal ended it. An exit code is
not the same: `for i in 1 2 3; do prog; done` in a bash script ends after
Ctrl+C, but it goes on when `prog` exits with 130.

## What a function can do

A signal can come at any moment, in the middle of other code. So a function
can only:

- set a variable of the type `volatile sig_atomic_t`
- call `bazo_signal_raise()` and `bazo_remove()`
- call the functions that `man 7 signal-safety` lists

With any other function, for example `malloc()` or `printf()`, the program
can hang.

On Windows, a function runs in its own thread, and the program goes on
meanwhile. `bazo_signal_pop()` waits until the function has returned.
Windows does not remove a file that is open, so there `bazo_remove()` fails
when the program is still writing the file.

A flag has none of these limits, because the clean-up is normal code. So
use a flag when the program can check it often enough. Clean up in the
function when it cannot, for example when the program waits in a read.

## Programs that start other programs

proc keeps the started programs in the process group of the caller, so
Ctrl+C on a terminal reaches all of them. The caller must end last. If it
ends at once, its programs can still run and write to the terminal. So it
uses a flag: `bazo_proc_run()` and `bazo_proc_wait()` return only when the
program has ended, also when a signal comes.

- `kill` often sends SIGTERM only to the caller. Then the program that runs
  at this time goes on to its end, and the caller ends after it.
- Do not use a flag for SIGHUP. When a terminal closes, the system can send
  SIGHUP only to the first program in it. When this program ends, the
  system sends SIGHUP to the others too. If it waited for them, they would
  go on without a terminal.

## The signals

`bazo_signal_push_common()` is for the signals that end a program from
outside:

| Signal | Comes from |
|---|---|
| SIGINT | Ctrl+C |
| SIGQUIT | Ctrl+\ |
| SIGTERM | `kill` |
| SIGHUP | a terminal that closes |
| SIGPIPE | a write to a pipe that nobody reads any more |

On Windows, there is only SIGINT: Ctrl+C, Ctrl+Break, or a console that
closes. After the last one, Windows ends the program when the function
returns. The default action of SIGINT exits with 130, which is 128 +
SIGINT.

The first process of a container does not end by a signal that it sends to
itself. There `bazo_signal_raise()` exits with 128 + N for signal N.

## Files

| File | Contents |
|---|---|
| `signal_posix.c`, `signal_win.c` | the functions of `signal.h` |

The build compiles a `*_win.c` file only on Windows and a `*_posix.c`
file only on other systems.

## Limits

- Only one thread can use the functions. On POSIX, the other threads go on
  while the function of a signal runs.
- A signal can have at most 16 functions at the same time.
- The buffers of stdout and of other streams are not written out when a
  signal ends the program.
- The Windows code ran only with Wine. Wine sends no event when the
  terminal closes, so this case is not tested.

## API

See `signal.h`:

- `bazo_signal_push()`
- `bazo_signal_pop()`
- `bazo_signal_push_common()`
- `bazo_signal_pop_common()`
- `bazo_signal_raise()`

## Uses

- error
