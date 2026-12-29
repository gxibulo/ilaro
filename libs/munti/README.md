# munti

A library that builds a project. The project has rules in arbo files, as in
a makefile. The library reads these files, and runs the commands of the
rules that are not up to date.

The program `munti` is only a command line for this library. What the arbo
files of a project can have is in [munti/munti.md](../../munti/munti.md).

## Use

This program builds the target `app` of the project file `build.arbo`:

```c
#include <stdio.h>

#include "bazo/io/io.h"
#include "bazo/os/os.h"
#include "bazo/sbuf/sbuf.h"
#include "munti/munti.h"

int bazo_main(int argc, char **argv)
{
	static const char *const targets[] = { "app", NULL };
	static const char *const values[] = { "CC=gcc", "CFLAGS=-O0 -g", NULL };
	struct munti_opts opts = MUNTI_OPTS_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int err;

	(void)argc;
	(void)argv;
	opts.targets = targets;
	opts.values = values;
	opts.out = stdout;
	err = munti_build_file("build.arbo", &opts, &msg);
	if (err)
		bazo_fprintf(stderr, "%s\n",
			     msg.len ? msg.buf : munti_strerror(err));
	bazo_sbuf_release(&msg);
	return err ? 1 : 0;
}
```

`values` replaces the values of `CC` and `CFLAGS` in the files. `opts.out`
gets each command before it runs. `opts.jobs` can have the number of commands
that run at the same time. Here it is 0, which is the number of CPUs.

The options can be NULL. This builds the first rule of the project file, and
prints only the message of an error:

```c
err = munti_build_file("build.arbo", NULL, &msg);
```

`munti_build_text()` does the same with a text in memory:

```c
static const char text[] =
	"hello {\n"
	"	tgt ${O}/hello\n"
	"	dep hello.c\n"
	"	cmd cc -o ${tgt} ${dep}\n"
	"}\n";

err = munti_build_text("hello.arbo", text, strlen(text), NULL, &msg);
```

`hello.arbo` is only the name for the messages, and for the directory where
the paths of `include` lines start.

### Build

Add the `libs` directory of ilaro to the include path. Compile every
`libs/munti/*.c` and `libs/arbo/*.c` file, and the files of bazo as
`libs/bazo/README.md` says:

```sh
cc -std=c99 -Ilibs -o prog prog.c libs/munti/*.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
```

A project that uses munti includes `libs/munti/build.arbo` in a block, see
[bazo](../bazo/README.md#build). `${ilaro.*.LIB}` is then the list of the
three archives.

## A build

- One call is one build. The library keeps nothing in memory between two
  calls. What it must know about the last build is in the file
  `${O}/munti.state`.
- The commands have the current directory, the environment, and the stdin,
  stdout and stderr of the caller.
- After the first error, the library starts no new command. It waits for the
  commands that run, and returns the error. It does not stop the program.
- The library waits only for its own commands. So the caller can have other
  programs that run.
- The library, or a command, can be killed at any time. The next build runs
  the commands again that did not end.

## Errors

The functions return 0 when all targets are up to date, or a negative
`MUNTI_E*` code:

| Code | Meaning |
|---|---|
| `MUNTI_EDATA` | an error in an arbo file, in a rule or in a value |
| `MUNTI_ECMD` | a command cannot run, it fails, or it does not make its file |
| `MUNTI_EINVAL` | a string in `values` has no `=` |
| `MUNTI_ENOMEM` | no memory; this is the only error without a message |
| others | from the system, for example `MUNTI_EACCES` for a directory |

The message has the place of the error, and the rule when there is one:

```text
build.arbo:9: unknown name 'CFLAG'
  for 'app.log.objs.MUNTI_log_o' from log/build.arbo:12
```

It is added at the end of `msg`, without a newline after it.

## Threads

The library has no global state. So threads can build at the same time, but
not in the same `O`. The current directory belongs to the whole program, so
all builds have the same one.

## Code

The four steps of a build, and the files for them:

| Step | File |
|---|---|
| 1. Read the arbo files into a node tree | `build.c`, with arbo |
| 2. Add a rule for each file that a stem rule makes | `stem.c` |
| 3. Evaluate the node tree into the final tree | `eval.c`, with arbo |
| 4. Find the files and the rules, and their order | `graph.c` |
| Run the commands that are needed | `run.c` |

`state.c` reads and writes `munti.state`, and has the format of it.
`depfile.c` reads the names of the header files. `error.c` writes the
messages.

The unit tests are in `t/munti.c`. The rules for the code are in
[docs/coding.md](../../docs/coding.md).

## API

See `munti.h`:

- `munti_build_file()`
- `munti_build_text()`
- `struct munti_opts`
- `MUNTI_OPTS_INIT`
- `enum munti_error`
- `munti_strerror()`

## Uses

arbo, and these modules of bazo:

- alloc
- compiler
- error
- io
- list
- path
- pool
- proc
- sbuf
- smap
- svec
