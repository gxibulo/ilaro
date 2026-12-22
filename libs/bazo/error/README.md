# error

Error codes, and fatal errors that stop the program.

A library function returns 0 on success and a negative `BAZO_E*` code on
failure, for example `BAZO_ENOENT`. The codes are the same on every
system, and `bazo_strerror()` gives their text. There is no global error
value like `errno`. io and proc convert the errors of the system with
`bazo_error_from_errno()` and, in Windows code,
`bazo_error_from_win32()`.

`bazo_die()` and `BAZO_BUG()` print a message to stderr and stop the
program. The library itself does not stop the program: its functions
return an error code, also when memory runs out. `bazo_die()` is for
programs that cannot go on after an error. `BAZO_BUG()` is for bugs in
ilaro itself, for example a length past the end of a buffer. The only
library code that calls `bazo_die()` is `wmain()` in os, because no
caller can take an error code from it.

The message is a `printf()` format and its arguments, and GCC and Clang
check the arguments against the format.

## Use

```c
#include "bazo/error/error.h"

err = load(path);
if (err)
	bazo_die("cannot load '%s': %s", path, bazo_strerror(err));

if (depth < 0)
	BAZO_BUG("negative depth %d", depth);
```

## Messages

- The message is formatted in a 1024-byte buffer on the stack. A longer
  message is cut, and its last character can be broken.
- The prefix, the message and the newline go to stderr with one write.
  On a Windows console, they are converted to UTF-16 and written with
  `WriteConsoleW()`.
- Each call has its own buffer, so threads do not mix their messages.
  But two threads that call `bazo_die()` at the same time both call
  `exit()`, which is undefined behavior in C99 (7.20.4.3). git has the
  same limit.

## Files

| File | Contents |
|---|---|
| `error.c` | the codes, `bazo_die()` and `BAZO_BUG()` |
| `error_posix.c` | `bazo_error_write()`, which writes to stderr |
| `error_win.c` | `bazo_error_write()` and `bazo_error_from_win32()` |
| `error_win.h` | declares `bazo_error_from_win32()` |
| `internal.h` | declares `bazo_error_write()`; not part of the API |

The build compiles a `*_win.c` file only on Windows and a `*_posix.c`
file only on other systems. Only `*_win.c` files include a `*_win.h`
header. It includes `<windows.h>`, so on other systems it does not
compile.

## API

See `error.h`:

- `enum bazo_error`: the `BAZO_E*` codes
- `bazo_strerror()`
- `bazo_error_from_errno()`
- `bazo_die()`
- `BAZO_BUG()`

For Windows code, see `error_win.h`:

- `bazo_error_from_win32()`

## Uses

- compiler
- utf16, on Windows
