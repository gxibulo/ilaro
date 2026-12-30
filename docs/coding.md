# Coding rules

The rules for all code in ilaro. A README of a library or of a module
describes only that library or module.

## Layout

- `libs/` has the libraries, each in its own directory. bazo is the
  base library, and the other libraries can use it.
- `munti/` has the program munti, the build system. The code of it is in
  `libs/munti`.
- `t/` has the unit tests. See `t/README.md`.
- `docs/` has the documents for the whole repository.

## Build

munti builds ilaro. The first build needs only a C compiler:

```sh
./bootstrap.sh munti
```

This compiles a first munti, `build/bootstrap/first`, with one command. Then
the first munti builds the program `build/bootstrap/munti/munti`. The script
writes only into `build/bootstrap`, so it does not change the files of a normal
build.

In the examples here, `munti` is this program. Copy it to a directory in your
`PATH`, or write its path. Start it in the top directory of ilaro:

```sh
munti			# build all that has changed, into build/
munti check		# run the unit tests
munti CC=gcc		# use another compiler
```

Each library and each program has a `build.arbo` in its directory, for
example `libs/bazo/build.arbo`. A new `.c` file needs a `tgt` line in the
block `objs` there. The comments in these files describe the other lines:

- Each file includes `base.arbo`, which has the compiler, the flags and the
  [stem rules](../munti/munti.md#stem-rules).
- A file names each library that its `.c` files use in two places: `include`
  and `CFLAGS`. It names a library also when another library includes it
  already.
- A library has its `include` lines at the top of the file. A program has them
  in its block `libs`, so it links only its own libraries.
- A program sets `O` once in its block, for example `O ${^O}/munti`. Its
  libraries are in this block too. So each program has its own copy of them,
  for example `build/munti/libs/bazo/libbazo.a`.
- The first lines of a library, such as `libbazo.INC`, are its public values.
  They have upper case names, and other files use only these. See
  [Workflow with components](../munti/munti.md#workflow-with-components).

munti can also start in the directory of one library or program. It builds
only this one and the libraries that it uses, into the directory `build`
there:

```sh
cd libs/bazo
munti
```

This makes the programs for Windows on another system:

```sh
munti SYS=win O=build/win CC=x86_64-w64-mingw32-gcc \
	AR=x86_64-w64-mingw32-ar
```

On Windows, `bootstrap.bat munti` needs the `gcc` and the `ar` of MinGW. After
it, start `build\bootstrap\munti\munti.exe SYS=win`. Do not use
`build\munti\munti.exe` for this, because Windows does not let a program
replace itself while it runs.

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

- The build adds `libs` to the include path. An `#include` names a
  header by its path from there, for example `"bazo/sbuf/sbuf.h"`.
- The name of a file selects the system. The build compiles a `*_win.c`
  file only on Windows, and a `*_posix.c` file only on other systems. So
  the sources need no `#ifdef _WIN32`.
- No `.c` file includes another `.c` file.
- A `*_win.h` header includes `<windows.h>`. Only `*_win.c` files
  include it, so on other systems it does not compile.
- Every `*_posix.c` file defines `_POSIX_C_SOURCE` to `200809L` before
  its first `#include`. With `-std=c99`, glibc declares POSIX functions
  such as `fileno()` only then. `proc_posix.c` defines `_GNU_SOURCE`
  instead, because it needs two functions that are not in this POSIX.
- An `internal.h` header declares the functions that only the files of
  its directory use.

## Names

Every global name of a library starts with the name of the library and
`_`, for example `bazo_sbuf_add()`. Every macro in a header starts with
the same name in capital letters, for example `BAZO_SBUF_INIT`.

## Text

- Strings are UTF-8, on every system.
- Only the io, os and proc modules of bazo call a C function that takes
  a path or writes text, such as `fopen()` or `printf()`. Other code
  calls io. There are two exceptions. The error module of bazo writes
  its messages to stderr itself. The tests print their results with
  `printf()` and remove their files with `remove()`.
- Only the path module of bazo looks for the separators in a path,
  because Windows has two: `/` and `\`. Other code calls path.
- The code works with bytes. It does not use `<ctype.h>`, because the
  results of `isalpha()` and the other functions depend on the locale.

## Errors

- A function that can fail returns 0, or a negative error code of its
  library, for example `BAZO_ENOMEM`. Results come back through pointer
  arguments.
- A library has its own error codes: `BAZO_E*` in bazo, `ARBO_E*` in
  arbo and `MUNTI_E*` in munti. A code that bazo also has keeps the name
  and the value of the bazo code. So a library passes on the code of a
  bazo function as it is.
- A function that returns a pointer returns NULL only when memory runs
  out. A function that searches, such as `bazo_smap_get()`, also
  returns NULL when it finds nothing.
- On an error, a function leaves the content of its arguments as it
  was, unless its header says otherwise.
- A library does not stop the program. Only `wmain()` in the os module
  of bazo calls `bazo_die()`, because nothing can take an error code
  from it. `BAZO_BUG()` stops the program on a bug in ilaro itself.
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

- A library keeps no global state that changes: error codes are return
  values, not a global like `errno`, and there are no static buffers
  and no caches. So threads can use a library at the same time, each
  with its own data.
- A library has no locks. Two threads must not change the same data at
  the same time, for example the same sbuf.
- The signal module of bazo is the only exception. A signal belongs to
  the whole program, so the module keeps the functions for it in a global
  variable. On Windows it has a lock, because Windows runs such a
  function in its own thread.

## Documentation

- In a header, every function, type and macro has a kernel-doc comment:
  `/** name() - Short text.`, a `@name:` line for each argument, and a
  `Return:` line.
- Every module has a README.md: what the module is for, `Use` with a
  short example, sections with the rules and details of the module, and
  at the end `API` (the names, after "See `x.h`:") and `Uses` (the
  modules it needs). A library without modules has one README.md of
  the same form.
- A library with modules has a README.md that lists the modules and
  says how to use and build the library.
- A README describes only its library or module. A rule for all code
  goes into this file.
- Comments are short and in plain English.
