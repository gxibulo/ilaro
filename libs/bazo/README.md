# bazo

The base library of ilaro. Each module is a directory with its header,
its `.c` files and a README.

| Module | Contents |
|---|---|
| `alloc` | Memory that never fails for size 0, and arrays that grow |
| `compiler` | Macros for the attributes of GCC, Clang and MSVC |
| `error` | Error codes, `bazo_strerror()`, `bazo_die()` and `BAZO_BUG()` |
| `io` | Text output and files, with UTF-8 paths on every system |
| `os` | The start of the program: `bazo_main()` |
| `sbuf` | A string buffer that grows |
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

There is no build system yet. In the top directory of ilaro, compile
every `libs/bazo/*/*.c` file, except `*_win.c` files on other systems
than Windows, and `*_posix.c` files on Windows:

```sh
cc -std=c99 -Ilibs -o prog prog.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
x86_64-w64-mingw32-gcc -std=c99 -municode -Ilibs -o prog.exe prog.c \
	$(ls libs/bazo/*/*.c | grep -v '_posix\.c$')
```

MinGW needs `-municode`, because os defines `wmain()`.

## C

- C99, but only the parts that MSVC also supports. For example, MSVC
  has no variable length arrays.
- No `//` comments, and no declarations after statements.
- No `%zu`: the printf of `msvcrt.dll`, the C library of MinGW, does
  not know it. Use `PRIuMAX` with a cast to `uintmax_t`.
- The code compiles without warnings with:

  ```
  -std=c99 -pedantic -Wall -Wextra -Wvla -Wdeclaration-after-statement
  -Wformat-security -Werror
  ```

  It is checked with GCC 16, Clang 21 (`zig cc`), and MinGW-w64 GCC 16
  for x86_64 and i686. MSVC is not checked yet.
- Every header compiles alone, as the first `#include` of a file.

## Files

- The name of a file selects the system. The build compiles a `*_win.c`
  file only on Windows, and a `*_posix.c` file only on other systems. So
  the sources need no `#ifdef _WIN32`.
- No `.c` file includes another `.c` file.
- A `*_win.h` header includes `<windows.h>`. Only `*_win.c` files
  include it, so on other systems it does not compile.
- Every `*_posix.c` file defines `_POSIX_C_SOURCE` to `200809L` before
  its first `#include`. With `-std=c99`, glibc declares POSIX functions
  such as `fileno()` only then.
- The `internal.h` header of a module declares the functions that only
  the files of that module use.

## Names

Every global name starts with `bazo_`, and every macro in a header with
`BAZO_`.

## Text

- Strings are UTF-8. On Windows, io and os convert them to UTF-16 and
  call only the wide-char functions of Windows. A UTF-16 unit without
  its pair is written in WTF-8. See utf16.
- Code outside io and os does not call a C function that takes a path
  or writes text, such as `fopen()` or `printf()`. error is the only
  exception: it writes its messages to stderr itself.
- The code works with bytes. It does not use `<ctype.h>`, because the
  results of `isalpha()` and the other functions depend on the locale.

## Errors

- A function that can fail returns 0, or a negative `BAZO_E*` code from
  error. Results come back through pointer arguments.
- A function that returns a pointer returns NULL only when memory runs
  out.
- On an error, a function leaves the content of its arguments as it
  was, unless its header says otherwise.
- The library does not stop the program. Only `wmain()` in os calls
  `bazo_die()`, because nothing can take an error code from it.
  `BAZO_BUG()` stops the program on a bug in ilaro itself.
- `BAZO_MUST_CHECK` marks the functions whose result must be checked.
  GCC and Clang warn when a caller ignores the result.
- Every check is written out: an `if` after the call, or calls joined
  with `||`. No macro hides a `return` or a `goto`.

  ```c
  if ((err = bazo_sbuf_addstr(&sb, dir)) ||
      (err = bazo_sbuf_addch(&sb, '/')))
  	return err;
  ```

## Threads

- The library keeps no global state that changes: error codes are
  return values, not a global like `errno`, and there are no static
  buffers and no caches. So threads can use the library at the same
  time, each with its own data.
- Two threads must not change the same sbuf, svec or smap at the same
  time.
- `bazo_die()` formats its message on the stack. If two threads call it
  at the same time, both call `exit()`, and C99 does not define what
  happens then (7.20.4.3).

## Documentation

- In a header, every function, type and macro has a kernel-doc comment:
  `/** name() - Short text.`, a `@name:` line for each argument, and a
  `Return:` line.
- Every module has a README.md: what the module is for, `Use` with a
  short example, sections with the rules and details, and at the end
  `API` (the names, after "See `x.h`:") and `Uses` (the modules it
  needs).
- Comments are short and in plain English.

## Tests

The unit tests are in `t/`. See `t/README.md`.
