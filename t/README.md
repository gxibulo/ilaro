# t

The unit tests of ilaro. One program, `test`, runs them. It needs no other
tool: no shell and no prove.

## Run

Build ilaro first, see [docs/coding.md](../docs/coding.md#build). This
runs all tests:

```sh
munti check
```

`check` runs the program `build/t/test`. In this program, `t/heap.c`
replaces `libs/bazo/alloc/heap.c`: the linker finds the functions in
`heap.o` first, and does not take them from `libbazo.a`.

With another `O`, the tests can have other flags. This runs them with
AddressSanitizer:

```sh
munti O=build/asan LDFLAGS=-fsanitize=address \
	CFLAGS="-std=c99 -g -O1 -fsanitize=address" check
```

Without arguments, the program runs all tests. An argument selects a
test, or all tests of a module of bazo, of arbo or of munti:
`build/t/test sbuf/add` runs one test, `build/t/test sbuf` runs all
`sbuf/` tests, and `build/t/test arbo` runs all `arbo/` tests.

## Output

The output is TAP: a line for each test, and the number of tests at the
end. A failed check first prints its file, line and expression, on a
line that starts with `#`. For example, `build/t/test sbuf` with a bug in
`bazo_sbuf_addf()`:

```
ok 1 - sbuf/add
ok 2 - sbuf/addf
# t/sbuf.c:45: check failed: sb.len == len && !strcmp(sb.buf, "abc")
not ok 3 - sbuf/addf_room
ok 4 - sbuf/setlen
...
1..7
```

The exit code is 0 when all tests pass. It is 1 when a test fails, or
when no test matches the arguments.

The program prints with `printf()` of the C library, not with io, so a
bug in io cannot hide a result.

The io tests make the file `test-io.tmp` and the directory `test-io.dir`
in the current directory, and remove them at the end of each test. The
arbo tests do the same with `test-arbo.tmp` and `test-arbo.dir`, the
munti tests with `test-munti.dir`, and the proc tests with `test-proc.tmp`
and `test-proc.dir`.

## Write a test

A test is a function without arguments that calls `check()` (see
`test.h`). Each module of bazo has a file, for example `t/sbuf.c`, arbo has
`t/arbo.c`, and munti has `t/munti.c`. A file has one function that runs
its tests:

```c
void test_sbuf(void)
{
	test("sbuf/add", add);
	test("sbuf/nomem", nomem);
}
```

`test.h` declares `test_sbuf()`, and `bazo_main()` in `test.c` calls it.
C has no portable way to find the tests, so these lists are written by
hand.

## Tests for one system

The tests of the path module are split in the same way as the module
itself, which has `path.c`, `path_posix.c` and `path_win.c`:

| File | Contents |
|---|---|
| `t/path.c` | the tests with the same results on every system |
| `t/path_posix.c` | the tests for the path rules of the other systems |
| `t/path_win.c` | the tests for the path rules of Windows |
| `t/path.h` | declares what the three files share |

The build compiles `path_win.c` only on Windows and `path_posix.c` only on
other systems: `t/build.arbo` has the line `tgt ${O}/path_${SYS}.o`. Both
files have the function `test_path_sys()`, and `test_path()` in `path.c`
calls it. So the tests need no `#ifdef _WIN32`.

## Child programs

The proc tests need programs to start, which are the same on every
system. So they start the test program itself: with `--child` as its first
argument, it runs no tests, but `test_proc_child()` in `t/proc.c`. For
example, this prints `[a b][c]`:

```sh
build/t/test --child args 'a b' c
```

The signal tests do the same with `--signal` and `test_signal_child()` in
`t/signal.c`, because a signal ends the program. The munti tests use
`--munti` and `test_munti_child()` in `t/munti.c` for the commands of their
rules.

## Out of memory

`t/heap.c` has the same `bazo_malloc()`, `bazo_calloc()` and
`bazo_realloc()` as `libs/bazo/alloc/heap.c`, but `test_fail_alloc(n)`
makes the n-th call from now return NULL:

```c
test_fail_alloc(1);
check(bazo_sbuf_addstr(&sb, "abc") == BAZO_ENOMEM);
```

`test()` turns the failure off after each test.

## Limits

- All tests run in one process. A crash stops the run, and the test
  after the last `ok` line is the one that crashed.
- compiler has only macros, and os has only `bazo_main()`, which the
  test program uses itself. So they have no tests of their own. What
  `main()` does with SIGCHLD has a test in `t/proc.c`.
- The tests in `t/path_win.c` run only on Windows. So a build on another
  system does not test `libs/bazo/path/path_win.c`.
- Other code that runs only on Windows has no tests yet: the console
  output of `print_win.c`, `bazo_error_from_win32()`, `wmain()`, and
  Ctrl+C in `signal_win.c`. Two of the signal tests do not run on Windows.
- C99 has no function that sends a signal to another program. So no test
  checks that a read or a wait goes on after a signal.
- bazo has no function that makes a link. So no test checks what
  `bazo_stat()`, `bazo_same_file()`, `bazo_file_id()` and
  `bazo_remove()` do with one, or an `include` with one in its path.
- `bazo_die()`, `BAZO_BUG()` and `wmain()` stop the program, so there
  are no tests for them yet. They need a child program, as in `t/proc.c`.
- The program `munti` has no tests of its own. `t/munti.c` tests only the
  library.
