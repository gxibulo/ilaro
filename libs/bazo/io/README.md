# io

Text output and files.

ilaro works only with UTF-8. On Windows, io converts every string that
goes to the system from UTF-8 to UTF-16, and calls only the wide-char
Windows functions. So every file name works, also a name with
characters that the code page of the system does not have.

Outside io, os and proc, ilaro code never calls a C or POSIX function
that takes a path or writes text, such as `fopen()`, `stat()` or
`printf()`. The only exception is error, which writes its messages to
stderr itself, without memory from `malloc()`.

## Use

```c
#include "bazo/error/error.h"
#include "bazo/io/io.h"

struct bazo_sbuf sb = BAZO_SBUF_INIT;
int err = bazo_read_file(path, &sb);

if (err)
	bazo_die("cannot read '%s': %s", path, bazo_strerror(err));
bazo_printf("%s: %lu bytes\n", path, (unsigned long)sb.len);
```

## Text output

`bazo_printf()`, `bazo_fprintf()`, `bazo_vfprintf()` and `bazo_fputs()`
write UTF-8 text to a stream. A file or a pipe gets the bytes
unchanged, on every system.

On Windows, a console does not take UTF-8 bytes. It reads them with its
own code page, for example 852 on Czech Windows. So when the stream is
a console, the functions convert the text to UTF-16 and write it with
`WriteConsoleW()`. A direct `printf()` to a Windows console shows
non-ASCII text wrong.

A stream is a console when `GetConsoleMode()` succeeds on its handle.
Then the functions:

1. Format the text into a 4096-byte buffer on the stack, or with
   `malloc()` when it is longer. `bazo_fputs()` skips this step.
2. Lock the stream with `_lock_file()`, as the C library does for each
   call. So text from another thread cannot get between the chunks.
3. Call `fflush()` on the stream, so that text still in its buffer is
   written first.
4. Convert the text in chunks of at most 1024 bytes, into a buffer on
   the stack. A chunk never ends inside a UTF-8 sequence. Invalid UTF-8
   shows as U+FFFD.
5. Write each chunk with `WriteConsoleW()`.

io does not call `SetConsoleOutputCP()`. The code page belongs to the
console, so the change would affect all programs in it, also after the
program exits.

## File functions

- `bazo_fopen()` opens a file in binary mode on every system, so "\n" is
  never written as "\r\n" on Windows. A program that proc starts does not
  get the file, unless it is the stdin, stdout or stderr of the program.
- `bazo_read_file()` adds the content of a file to an sbuf.
- `bazo_read_stream()` does the same for the rest of an open stream, for
  example a pipe from proc.
- `bazo_write_file()` writes bytes to a file. It makes the file when it
  does not exist, and replaces it when it does.
- `bazo_stat()` gives the type, the size and the time of the last change
  of a file. It follows symbolic links. The time is in seconds and
  nanoseconds, as in `struct timespec`, with 64-bit seconds on every
  system. So every file time fits, also before 1677 and after 2262.
- `bazo_same_file()` tells if two paths are the same file. It asks the
  file system, so it is also right for a symbolic link and for a path
  with `..`. The normal form of the path module is only text: there,
  `a/../b.c` and `b.c` are two paths.
- `bazo_file_id()` gives a text that is the same for every path of a
  file. It is the key for a map, to find one file among many.
- `bazo_mkdir()` makes a directory. Its parent must exist.
- `bazo_mkdirs()` makes a directory and its missing parents. It is not an
  error when the directory exists, so more than one program can make the
  same directory at the same time.
- `bazo_remove()` removes a file or an empty directory. For a symbolic
  link, it removes the link and not the target.

The directory of a file that a program is going to write:

```c
struct bazo_sbuf dir = BAZO_SBUF_INIT;
int err = bazo_sbuf_add(&dir, path, bazo_path_dir_len(path));

if (!err)
	err = bazo_mkdirs(dir.buf);
bazo_sbuf_release(&dir);
```

For `app.o`, the directory part is empty. `bazo_mkdirs()` takes an empty
path as the current directory, so this needs no check.

## Errors

The functions return 0, or a negative `BAZO_E*` code from the error
module. They convert errno with `bazo_error_from_errno()`, and on
Windows a `GetLastError()` code with `bazo_error_from_win32()`. For
example, `ERROR_SHARING_VIOLATION` becomes `BAZO_EACCES`.

## Files

| File | Contents |
|---|---|
| `print.c` | `bazo_printf()` and `bazo_fprintf()` |
| `print_posix.c`, `print_win.c` | `bazo_vfprintf()` and `bazo_fputs()` |
| `file.c` | `bazo_read_stream()`, `bazo_read_file()`, `bazo_write_file()` and `bazo_mkdirs()` |
| `file_posix.c`, `file_win.c` | the other file functions |

The build compiles a `*_win.c` file only on Windows and a `*_posix.c`
file only on other systems.

Every `*_posix.c` file defines `_POSIX_C_SOURCE` before its first
`#include`. With `-std=c99`, glibc declares POSIX functions and fields,
such as `fileno()` and `st_mtim`, only when this macro is defined first.

`file_posix.c` also defines `_FILE_OFFSET_BITS` and `_TIME_BITS` to 64.
On 32-bit Linux, `off_t` and `time_t` then have 64 bits. Without them,
`stat()` fails for files over 2 GiB and for times outside the years 1901
to 2038, and `fopen()` fails for files over 2 GiB. On 64-bit systems the
two macros change nothing. No type that they change is in `io.h`, so the
other files of io do not need them.

## Limits

- On Windows, a path can have at most 260 characters (`MAX_PATH`), and
  the path of a new directory at most 248. A longer path needs the
  `\\?\` prefix, which io does not add yet.
- On Windows, `bazo_remove()` fails for a file that is open, also when
  `bazo_fopen()` opened it. POSIX removes such a file.
- On 32-bit Linux, times outside the years 1901 to 2038 need glibc 2.34
  or later, which added `_TIME_BITS`.
- The macOS branch of `bazo_stat()` is not tested.

## API

See `io.h`:

- `bazo_printf()`
- `bazo_fprintf()`
- `bazo_vfprintf()`
- `bazo_fputs()`
- `bazo_fopen()`
- `bazo_read_stream()`
- `bazo_read_file()`
- `bazo_write_file()`
- `bazo_stat()`
- `bazo_same_file()`
- `bazo_file_id()`
- `bazo_mkdir()`
- `bazo_mkdirs()`
- `bazo_remove()`

## Uses

- compiler
- error
- path
- sbuf
- alloc, on Windows
- utf16, on Windows
