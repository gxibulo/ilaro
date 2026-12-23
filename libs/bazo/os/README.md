# os

The start of the program. The environment and the current directory come
later. To start other programs, see proc.

ilaro works only with UTF-8. On Windows, os converts the arguments of
the program from UTF-16 to UTF-8.

## Use

```c
#include "bazo/os/os.h"

int bazo_main(int argc, char **argv)
{
	if (argc < 2)
		return 1;
	return run(argv[1]);
}
```

## The start of the program

The program defines `bazo_main()`, and os defines `main()`, which calls
it. On Windows, os defines `wmain()` instead, which:

1. Converts the arguments from UTF-16 to UTF-8. When memory runs out,
   it calls `bazo_die()`, because no caller can take an error code from
   `wmain()`.
2. Sets stdin, stdout and stderr to binary mode, so "\n" is not written
   as "\r\n" to a file or a pipe.

MinGW needs `-municode` to link a program with `wmain()`. MSVC needs
nothing.

On other systems, `main()` first sets SIGCHLD to its default action.
Without this, a program ignores SIGCHLD when its caller does. Then the
system does not keep the exit codes of the programs that it starts, and
`bazo_proc_wait()` returns `BAZO_EIO`.

## Files

| File | Contents |
|---|---|
| `main_posix.c`, `main_win.c` | `main()` and `wmain()` |

The build compiles a `*_win.c` file only on Windows and a `*_posix.c`
file only on other systems.

## API

See `os.h`:

- `bazo_main()`

## Uses

- alloc, on Windows
- error, on Windows
- utf16, on Windows
