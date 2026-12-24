# path

Functions that get the directory part of a path, add a path to a
directory, and write a path in one form. They know the separators of the
system. So on Windows, a caller does not have to care if a path is
written with `/` or with `\`.

A path is a UTF-8 string. There is no type for it. The functions work
only on the string and never ask the file system, so the file does not
have to exist.

## Use

The path of `main.c` in the directory of another file:

```c
#include "bazo/path/path.h"

const char *file = "src/app/build.arbo";
struct bazo_sbuf sb = BAZO_SBUF_INIT;
int err;

if ((err = bazo_sbuf_add(&sb, file, bazo_path_dir_len(file))) ||
    (err = bazo_path_join(&sb, "main.c")))
	goto out;
use(sb.buf);		/* "src/app/main.c" */
out:
bazo_sbuf_release(&sb);
return err;
```

A path as the key of a map:

```c
bazo_path_normalize(&sb);
node = bazo_smap_get(&files, sb.buf);
```

## Separators

- On Windows, `/` and `\` are separators, and the functions take both.
  A name cannot have a `\` there. On other systems only `/` is a
  separator, and a name can have a `\`.
- The functions write only `/`. The file functions of Windows take it.

## Absolute paths

An absolute path starts with a root:

| Root | System | Example |
|---|---|---|
| `/` | all | `/src/a.c` |
| `C:/` | Windows | `C:/src/a.c` |
| `C:` | Windows | `C:a.c` |
| `//server/share/` | Windows | `//server/share/a.c` |

- On Windows, `/src/a.c` is on the current drive, and `C:a.c` is in the
  current directory of drive C. They are absolute here, because no
  directory can stand before them. git does the same.
- In `bazo_path_join()`, an absolute path replaces the directory. After
  `C:` it adds no separator, because `C:/a.c` is another file than
  `C:a.c`.
- `bazo_path_dir_len()` never cuts the root. So a loop that goes up from
  directory to directory ends when the length is 0 or does not change.

## The same path

A path can be written in more than one way. All of them have the same
normal form:

| Path | Normal form |
|---|---|
| `./a.c`, `.//a.c` | `a.c` |
| `src/./a.c`, `src//a.c` | `src/a.c` |
| `src/`, `src/.` | `src` |
| `.`, `./` | `.` |
| `c:\src\a.c`, on Windows | `C:/src/a.c` |

- `bazo_path_normalize()` writes the normal form. Then `strcmp()` can
  compare two paths, and a path can be the key of a map.
- `..` stays. When `a` is a symbolic link, `a/../b` can be another file
  than `b`.
- `bazo_path_shorten()` also removes `a/..`, so `a/../b` becomes `b`. The
  caller must test that both paths are the same file, for example with
  `bazo_same_file()` of `io`.
- The names do not change, so `a.c` and `A.c` are two paths, also on
  Windows. Whether they are the same file depends on their directory,
  not on the system: Windows and Linux can set it for one directory.
- On Windows, `./c:a` stays, because `c:a` is on drive C.
- Give a command the path as it was written, not the normal form.
  `./prog` becomes `prog`, which the system searches in `PATH`. `./-a.c`
  becomes `-a.c`, which looks like an option.

## Files

| File | Contents |
|---|---|
| `path.c` | the functions of `path.h` |
| `path_posix.c`, `path_win.c` | `bazo_path_is_sep()` and `bazo_path_root_len()` |
| `internal.h` | declares these two functions; not part of the API |

The build compiles a `*_win.c` file only on Windows and a `*_posix.c`
file only on other systems. `path_win.c` calls no Windows function, so
the tests can use it on every system. See `t/README.md`.

## Limits

- Windows takes no `/` in a path that starts with `\\?\`. So
  `bazo_path_join()` and `bazo_path_normalize()` do not work for such a
  path.
- A drive is one ASCII character and `:`. Windows can also have a drive
  such as `ä:`. path takes it as a name.

## API

See `path.h`:

- `bazo_path_is_abs()`
- `bazo_path_dir_len()`
- `bazo_path_join()`
- `bazo_path_normalize()`
- `bazo_path_shorten()`

## Uses

- compiler
- sbuf
