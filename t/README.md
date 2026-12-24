# t

The unit tests of ilaro. One program, `test`, runs them. It needs
only a C compiler: no shell, no prove and no other tool.

## Run

Build the program from the top directory of ilaro. It has every file
of bazo and arbo, except `libs/bazo/alloc/heap.c`, which `t/heap.c`
replaces:

```sh
cc -std=c99 -Ilibs -o t/test t/*.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v -e '_win\.c$' -e '/alloc/heap\.c$')
t/test
```

With MinGW, for Windows:

```sh
x86_64-w64-mingw32-gcc -std=c99 -municode -Ilibs -o t/test.exe \
	t/*.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v -e '_posix\.c$' -e '/alloc/heap\.c$')
```

`libs/bazo/path/path_win.c` calls no Windows function. So the path tests
can run with the Windows rules on every system. These commands build the
program with `path_win.c` instead of `path_posix.c`, and run the tests:

```sh
cc -std=c99 -Ilibs -o t/test-win t/*.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v -e '_win\.c$' -e '/path_posix\.c$' \
		-e '/alloc/heap\.c$') libs/bazo/path/path_win.c
t/test-win path
```

Without arguments, the program runs all tests. An argument selects a
test, or all tests of a module of bazo or of arbo: `t/test sbuf/add`
runs one test, `t/test sbuf` runs all `sbuf/` tests, and `t/test arbo`
runs all `arbo/` tests.

## Output

The output is TAP: a line for each test, and the number of tests at the
end. A failed check first prints its file, line and expression, on a
line that starts with `#`. For example, `t/test sbuf` with a bug in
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
arbo tests do the same with `test-arbo.tmp` and `test-arbo.dir`, and the
proc tests with `test-proc.tmp` and `test-proc.dir`.

## Write a test

A test is a function without arguments that calls `check()` (see
`test.h`). Each module of bazo has a file, for example `t/sbuf.c`, and
arbo has `t/arbo.c`. A file has one function that runs its tests:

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

## Child programs

The proc tests need programs to start, which are the same on every
system. So they start the test program itself: with `--child` as its first
argument, it runs no tests, but `test_proc_child()` in `t/proc.c`. For
example, this prints `[a b][c]`:

```sh
t/test --child args 'a b' c
```

The signal tests do the same with `--signal` and `test_signal_child()` in
`t/signal.c`, because a signal ends the program.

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
- Code that runs only on Windows has no tests yet: the console output of
  `print_win.c`, `bazo_error_from_win32()`, `wmain()`, and Ctrl+C in
  `signal_win.c`. Two of the signal tests do not run on Windows.
- C99 has no function that sends a signal to another program. So no test
  checks that a read or a wait goes on after a signal.
- bazo has no function that makes a link. So no test checks what
  `bazo_stat()`, `bazo_same_file()`, `bazo_file_id()` and
  `bazo_remove()` do with one, or an `include` with one in its path.
- `bazo_die()`, `BAZO_BUG()` and `wmain()` stop the program, so there
  are no tests for them yet. They need a child program, as in `t/proc.c`.
- The build commands above need `ls` and `grep`.
