# bazo

The base library of ilaro. Each module is a directory with its header,
its `.c` files and a README.

| Module | Contents |
|---|---|
| `alloc` | Memory that never fails for size 0, and arrays that grow |
| `compiler` | Macros for the attributes of GCC, Clang and MSVC |
| `error` | Error codes, `bazo_strerror()`, `bazo_die()` and `BAZO_BUG()` |
| `io` | Text output and files, with UTF-8 paths on every system |
| `list` | A doubly linked list, with the links inside its entries |
| `os` | The start of the program: `bazo_main()` |
| `path` | Functions for paths, which on Windows take `/` and `\` |
| `pool` | Memory that is freed all at once |
| `proc` | Starts other programs, with files or pipes as their streams |
| `sbuf` | A string buffer that grows |
| `signal` | Functions that run when a signal comes, such as Ctrl+C |
| `smap` | A hash map from a string to a pointer |
| `svec` | An array of strings that grows |
| `utf16` | Conversion between UTF-8 and UTF-16 |

## Use

Add the `libs` directory of ilaro to the include path, and include a
header by its path from there:

```c
#include "bazo/sbuf/sbuf.h"
```

A program defines `bazo_main()` instead of `main()`. See os.

## Build

A project that uses munti includes `libs/bazo/build.arbo`. This file also has
the settings of ilaro, from `base.arbo`. So the project includes it in a block
of its own, here `ilaro`:

```
ilaro {
	include ilaro/libs/bazo/build.arbo
}

hello {
	tgt ${O}/hello
	dep hello.c ${ilaro.libbazo}
	cmd cc ${ilaro.libbazo.INC} -o ${tgt} ${dep}
}
```

Without munti, compile every `libs/bazo/*/*.c` file in the top directory of
ilaro, except `*_win.c` files on other systems than Windows, and `*_posix.c`
files on Windows:

```sh
cc -std=c99 -Ilibs -o prog prog.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
x86_64-w64-mingw32-gcc -std=c99 -municode -Ilibs -o prog.exe prog.c \
	$(ls libs/bazo/*/*.c | grep -v '_posix\.c$')
```

MinGW needs `-municode`, because os defines `wmain()`.

## Text

Strings are UTF-8. On Windows, io, os and proc convert them to UTF-16
and call only the wide-char functions of Windows. A UTF-16 unit without
its pair is written in WTF-8. See utf16.

## Errors

A function that can fail returns 0, or a negative `BAZO_E*` code from
error. bazo does not stop the program. Only `wmain()` in os calls
`bazo_die()`, because nothing can take an error code from it.
`BAZO_BUG()` stops the program on a bug in ilaro itself.

## Threads

- bazo keeps no global state that changes, except in signal. So threads
  can use the other modules at the same time, each with its own data.
- Two threads must not change the same sbuf, svec, smap or list at the
  same time.
- `bazo_die()` formats its message on the stack. If two threads call it
  at the same time, both call `exit()`, and C99 does not define what
  happens then (7.20.4.3).

## Code

The rules for the code are in [docs/coding.md](../../docs/coding.md).
The unit tests are in `t/`.
