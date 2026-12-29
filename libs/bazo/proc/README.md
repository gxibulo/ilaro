# proc

Starts other programs. A program gets its arguments, its environment, its
current directory, and files or pipes as stdin, stdout and stderr.

proc starts a program directly, without a shell. So an argument arrives
unchanged, also with a space, a `"` or a `*` in it, on every system.

## Use

Run a program and wait for its end:

```c
#include "bazo/error/error.h"
#include "bazo/proc/proc.h"

const char *argv[] = { "cc", "-c", "main.c", NULL };
struct bazo_proc proc = BAZO_PROC_INIT;
int status;
int err;

proc.argv = argv;
err = bazo_proc_run(&proc, &status);
if (err)
	bazo_die("cannot run '%s': %s", argv[0], bazo_strerror(err));
if (status)
	bazo_die("'%s' failed with status %d", argv[0], status);
```

A field that is NULL changes nothing: the program gets the same as the
caller. Here the program has another directory and one more variable, and
all its text goes to a file from `bazo_fopen()`:

```c
const char *env[] = { "LC_ALL=C", NULL };

proc.env = env;
proc.dir = "src";
proc.in = BAZO_PROC_DEVNULL;
proc.out = log;
proc.err = BAZO_PROC_STDOUT;
err = bazo_proc_run(&proc, &status);
```

Get what a program writes to stdout:

```c
const char *argv[] = { "git", "rev-parse", "HEAD", NULL };
struct bazo_sbuf sb = BAZO_SBUF_INIT;

proc.argv = argv;
err = bazo_proc_capture(&proc, &sb, &status);
```

Write to a program while it runs:

```c
proc.in = BAZO_PROC_PIPE;
err = bazo_proc_start(&proc);
if (err)
	return err;
bazo_fputs(proc.in, text);
err = bazo_proc_wait(&proc, &status);
```

### Several programs

Several programs can run at the same time, each with its own struct. In an
array, `bazo_proc_wait_any()` waits for the first one that ends:

```c
const char *first[] = { "cc", "-c", "main.c", NULL };
const char *second[] = { "cc", "-c", "log.c", NULL };
struct bazo_proc procs[2] = { BAZO_PROC_INIT, BAZO_PROC_INIT };
size_t which;

procs[0].argv = first;
procs[1].argv = second;
if ((err = bazo_proc_start(&procs[0])) ||
    (err = bazo_proc_start(&procs[1])) ||
    (err = bazo_proc_wait_any(procs, 2, &which, &status)))
	return err;
```

`which` is now the index of the program that has ended, and `status` is its
status. The other program still runs. The caller can start a new program with
`procs[which]`, and call `bazo_proc_wait_any()` again.

`bazo_proc_nr_cpus()` gives the number of CPUs. This is a good number of
programs to run at the same time.

## The program

- A name without a directory, such as `cc`, is searched in `PATH`. This is
  the `PATH` that the program gets. So `"PATH=..."` in `env` also changes
  where proc looks. GNU make does the same.
- proc searches nowhere else. Windows itself looks first in the directory
  of the caller and in the current directory. proc also skips an empty
  entry in `PATH`, which means the current directory in a shell.
- A relative path of a program, such as `./gen`, starts at `dir`, as after
  `cd dir`. A relative directory in `PATH` does too.
- On Windows, the name of a program can be without `.exe`: `cc` is
  `cc.exe`. In `PATH`, only files that end with `.exe` or `.com` count.
- On other systems, a script starts when its first line has `#!`. Without
  it, the result is `BAZO_ENOEXEC`. proc does not try a shell.

## The environment

`env` has only the changes. `"NAME=value"` sets a variable, and `"NAME"`
removes it. When a variable is there more than once, the last entry wins.
The environment of the caller does not change. On Windows, the names are
the same without case: `"Path=..."` changes `PATH`.

## stdin, stdout and stderr

| `in`, `out` or `err` | The program gets |
|---|---|
| NULL | the same as the caller |
| an open stream | this file |
| `BAZO_PROC_DEVNULL` | the null device |
| `BAZO_PROC_PIPE` | a pipe; the start sets the field to the other end |
| `BAZO_PROC_STDOUT`, only for `err` | the same as its stdout |

- proc never closes a stream that the caller gave. After the wait, the
  caller can write to it again, and its text comes after the text of the
  program.
- Do not read from a stream before you give it as `in`. Its buffer can
  already have more than you read, and the program does not get this part.
- `bazo_proc_start()` writes out the buffers of stdout, stderr, `out` and
  `err` first. So the text of the caller comes before the text of the
  program. It does not call `fflush(NULL)`, because this waits when
  another thread reads from any stream.
- proc does not change the bytes. On Windows, many programs end a line
  with `\r\n`.
- The program gets no other file from `bazo_fopen()`, and no pipe of
  another program.

### Pipes

- Only a pipe that somebody reads works. On Linux, a pipe holds 65,536
  bytes. A program that writes more waits until the caller reads. So a
  caller with two pipes must use both at the same time, or it sends one of
  them to a file. `bazo_proc_capture()` has only one pipe.
- A program that reads stdin to its end waits until the pipe is closed.
  `bazo_proc_wait()` closes it. A caller that wants to read the answer
  first closes the pipe itself: `fclose(proc.in); proc.in = NULL;`.
- A program can start another program that goes on after its end, for
  example a server. Both have the same stdout. So the caller, and also
  `bazo_proc_capture()`, sees the end of the pipe only when both have
  ended.

## The end of the program

`status` is the exit code of the program. When a signal ended it, `status`
is 128 plus the number of the signal, as `$?` in a shell: 139 for SIGSEGV.
On Windows, an exit code has 32 bits, so `status` can be negative.

The return value tells only if proc could start the program and wait for
it. When the program fails, only `status` shows it.

`bazo_proc_wait()` sets the fields of the pipes back to `BAZO_PROC_PIPE`.
So the same struct can start the program again.

## Errors

| Code | Meaning |
|---|---|
| `BAZO_ENOENT` | the program does not exist |
| `BAZO_ENOTDIR` | `dir` does not exist, or it is not a directory |
| `BAZO_EACCES` | the caller has no right to run the file or to use `dir` |
| `BAZO_ENOEXEC` | the file is not a program |
| `BAZO_E2BIG` | the arguments are too long |
| `BAZO_EAGAIN` | there are too many processes |
| `BAZO_EINVAL` | wrong use, see `proc.h` |

## How it works

- On POSIX, proc uses `posix_spawn()`, as GNU make and ninja do. `fork()`
  copies the page tables of the caller, so it gets slower when the caller
  uses more memory. With 488 MB, one start and wait took 18 ms, and 0.6 ms
  with `posix_spawn()`.
- Windows passes one string to a program, and the program splits it.
  proc writes the string for the rules of the C library of Microsoft,
  which almost all programs use.
- On Windows, a program can inherit every handle that the caller marked.
  proc gives `CreateProcessW()` a list with only the three streams.
- The caller can have more programs than the ones in the array of
  `bazo_proc_wait_any()`. On POSIX, `waitpid(-1)` would also take the status
  of these. So proc uses `waitid()` with `WNOWAIT`, which only looks. When such
  a program has ended and nobody has waited for it yet, proc looks at its own
  programs every 10 ms.
- On Windows, one call of `WaitForMultipleObjects()` can wait for 64 programs.
  With more, proc waits 10 ms for the first 64, then for the next ones, and so
  on.

## Files

| File | Contents |
|---|---|
| `proc.c` | the functions of `proc.h`, and the search for the program |
| `proc_posix.c`, `proc_win.c` | the start and the wait, and the environment |
| `internal.h` | declares what the system files have; not part of the API |

The build compiles a `*_win.c` file only on Windows and a `*_posix.c`
file only on other systems.

`proc_posix.c` defines `_GNU_SOURCE` and not `_POSIX_C_SOURCE`, because it
calls two functions that are not in this POSIX:

- `posix_spawn_file_actions_addchdir_np()` sets the current directory of the
  program. POSIX has it only since 2024, and without `_np`.
- `sched_getaffinity()` gives the CPUs that a program can use on Linux.

## Limits

- proc cannot stop a program. A program stays in the process group and on
  the console of the caller. So Ctrl+C on a terminal reaches both, and the
  caller must wait for the end of the program. See signal.
- On POSIX, a write to a program that has ended stops the caller with
  SIGPIPE. After `bazo_signal_push(SIGPIPE, SIG_IGN)`, the write returns
  an error. Call it after the start, because the program would ignore
  SIGPIPE too. Windows does not have SIGPIPE.
- The caller must not ignore SIGCHLD, or `bazo_proc_wait()` cannot get the
  status and returns `BAZO_EIO`. `main()` in os sets SIGCHLD to its default
  action.
- When two threads start programs at the same time on POSIX, a program can
  get a pipe of the other one. The pipe then ends only when both programs
  have ended.
- `posix_spawn_file_actions_addchdir_np()` is in glibc since 2.29 and in
  macOS since 10.15. musl and FreeBSD have it too, but NetBSD and OpenBSD
  do not. Only Linux is tested, with glibc and musl.
- On Windows, a `.bat` or `.cmd` file gives `BAZO_ENOEXEC`. cmd.exe runs
  such a file, and it splits the arguments with other rules. Start `cmd`
  with `/c` for it.
- On Windows, all arguments together can have at most 32,766 characters.
  On Linux, one argument can have at most 131,071 bytes.
- On Windows, when the caller has no console, each program opens a console
  window.
- `bazo_proc_nr_cpus()` does not know the CPU limit of a container, for
  example of `docker run --cpus 2`. On Linux, it counts only the CPUs that the
  caller can use, as `nproc` does. On Windows, it counts all of them.
- The Windows code ran only with Wine.

## API

See `proc.h`:

- `struct bazo_proc`
- `BAZO_PROC_INIT`
- `BAZO_PROC_DEVNULL`, `BAZO_PROC_PIPE`, `BAZO_PROC_STDOUT`
- `bazo_proc_start()`
- `bazo_proc_wait()`
- `bazo_proc_wait_any()`
- `bazo_proc_run()`
- `bazo_proc_capture()`
- `bazo_proc_nr_cpus()`

## Uses

- compiler
- error
- io
- path
- sbuf
- svec
- alloc, on Windows
- utf16, on Windows
