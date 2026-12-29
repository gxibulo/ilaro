# munti

munti is the build system of ilaro. Its files use the arbo format, see
[libs/arbo/README.md](../libs/arbo/README.md). This file describes
[how munti works](#how-munti-works) and how to write these files, and
records the design.

The code is a library, [libs/munti](../libs/munti/README.md). The program
in this directory is only a command line for it. The first build needs only
a C compiler, see [docs/coding.md](../docs/coding.md#build).

This first version is for ilaro. ESP-IDF comes later, see
[Later: ESP-IDF](#later-esp-idf).

## Goals

- Generic, as GNU make: a rule has targets, the files they depend on and
  the commands that make them. munti does not know C or any other language.
  The rule for C files is in the arbo files of a project, see `cc` in
  the [example](#example).
- Simple. munti takes the model of GNU make and writes it in arbo. It
  works only with files, and arbo evaluates all values.
- A component, for example a library, has its own arbo file. This file
  includes all other components that it needs.
- One run builds several programs from the same components, each with its
  own compiler and options. In ESP-IDF these are the app, the
  bootloader, the TEE and the ULP programs. All of them are in one build
  graph, so one run builds them all and shows the progress of all of
  them.

## Example

Two programs, `app` and `boot`, use the component `log`. This is
`build.arbo`, the project file:

```
CC cc
AR ar

# How to make a .o file from a .c file.
cc {
	tgt ${O}/${stem}.o
	dep ${S}/${stem}.c
	depfile ${O}/${stem}.d
	cmd ${CC} ${CFLAGS} -MMD -MF ${depfile} -c -o ${tgt} ${dep}
}

# How to make the archive of a component.
ar {
	tgt ${O}/${stem}.a
	dep ${OBJS}
	cmd ${AR} rcs ${tgt} ${dep}
}

# How to make a program.
elf {
	tgt ${O}/${stem}.elf
	dep ${LIBS}
	group -Wl,--start-group ${LIBS_LINK} -Wl,--end-group
	cmd ${CC} -o ${tgt} ${group} ${LIBS_LDFLAGS}
}

all {
	dep ${app.tgt} ${boot.tgt}
}

app {
	include main/build.arbo

	O build
	CFLAGS -O2
	LIBS ${*.LIB}
	LIBS_LINK ${*.LINK}
	LIBS_LDFLAGS ${*.LDFLAGS}
	tgt ${O}/app.elf
}

boot {
	include boot_main/build.arbo

	O build/boot
	CFLAGS -Os -DBOOT=1
	LIBS ${*.LIB}
	LIBS_LINK ${*.LINK}
	LIBS_LDFLAGS ${*.LDFLAGS}
	tgt ${O}/boot.elf
}
```

Each component has its own directory with a `build.arbo`. This is
`main/build.arbo`. `boot_main/build.arbo` is the same, only with the name
`boot_main`:

```
include ../log/build.arbo

# Public values, for other files.
main.LIB ${main.tgt}
main.LINK ${main.tgt}
main.OBJS ${main.objs.tgt}

# Internal.
main {
	O ${^O}/main
	CFLAGS ${^CFLAGS} ${log.INC}
	objs {
		tgt ${O}/main.o
	}
	tgt ${O}/libmain.a
}
```

This is `log/build.arbo`:

```
# Public values, for other files.
log.INC -I${S}/include
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt}

# Internal.
log {
	O ${^O}/log
	CFLAGS ${^CFLAGS} ${INC}
	objs {
		tgt ${O}/log.o
	}
	tgt ${O}/liblog.a
}
```

- `${S}` is the directory of the arbo file, and `O` the output directory, see
  [Paths](#paths).
- `tgt` has the targets, the files to make. The blocks `objs`, `log` and
  `app` have no `cmd`. So the rules `cc`, `ar` and `elf` make their targets,
  see [Stem rules](#stem-rules).
- The first lines of a component are its public values. Other files use only
  these, see [Workflow with components](#workflow-with-components). `INC` has
  the `-I` option for the header files. `LIB` is the archive, and `LINK` is
  the archive on the link line. `OBJS` has the object files. The rule `ar`
  makes the archive from them.
- `${*.LIB}` has the `LIB` of each component in the program. The rule `elf`
  gets this list as `LIBS`.

`munti -j 1` runs these commands, in this order:

```text
cc -O2 -Ilog/include -MMD -MF build/log/log.d -c -o build/log/log.o log/log.c
ar rcs build/log/liblog.a build/log/log.o
cc -O2 -Ilog/include -MMD -MF build/main/main.d -c -o build/main/main.o main/main.c
ar rcs build/main/libmain.a build/main/main.o
cc -o build/app.elf -Wl,--start-group build/log/liblog.a build/main/libmain.a -Wl,--end-group
cc -Os -DBOOT=1 -Ilog/include -MMD -MF build/boot/log/log.d -c -o build/boot/log/log.o log/log.c
ar rcs build/boot/log/liblog.a build/boot/log/log.o
cc -Os -DBOOT=1 -Ilog/include -MMD -MF build/boot/boot_main/boot_main.d -c -o build/boot/boot_main/boot_main.o boot_main/boot_main.c
ar rcs build/boot/boot_main/libboot_main.a build/boot/boot_main/boot_main.o
cc -o build/boot/boot.elf -Wl,--start-group build/boot/log/liblog.a build/boot/boot_main/libboot_main.a -Wl,--end-group
```

`log.c` is compiled twice, because both programs have `log` in their
block. Each copy has the flags and the output directory of its program.

## How munti works

### Four steps

1. munti reads the project file and all files that it includes. arbo makes
   the [node tree](../libs/arbo/README.md#three-trees) of them.
2. munti adds a rule to this tree for each file that a
   [stem rule](#stem-rules) makes, for example for `log.o`. It evaluates
   nothing in this step.
3. arbo evaluates the tree. The result is the final tree. It has all
   values, and no lines of a false `if`.
4. munti makes the build graph from the final tree, and runs the commands
   that are needed.

For the `hello_world` of ESP-IDF, munti adds 756 rules in step 2. With
nothing to do, it takes 22 ms.

arbo evaluates the whole tree. So an error in any line that counts stops
munti: with an unknown name in `boot`, `munti app` stops too. A missing
source file is an error only when munti runs a rule that needs it.

### Rules

A block with one of these keys is a rule. No other word marks it. Its name
is the path of the block: `app`, `app.log`.

| Key | Meaning | GNU make |
|---|---|---|
| `tgt` | the targets: the files that the commands make | the targets |
| `dep` | the files that are needed first | the prerequisites |
| `cmd` | the commands, one per line | the recipe |
| `depfile` | the file with the names of the [header files](#header-files) | the included `.d` files |

munti reads only these four keys. All other names are values of the
project, such as `CFLAGS`, `INC` and `objs`. Names that start with `MUNTI_`
are only for munti.

In this text, a name in upper case is for other blocks: a value that a
[stem rule](#stem-rules) takes, such as `CFLAGS`, `O` and `OBJS`, or a public
value for other files, such as `INC`. A name in lower case is only for its
own rule, such as `tgt` and `depfile`. munti does not check this.

- **Without `tgt`**, a rule with a `cmd` is phony, as `.PHONY` in make. Its
  commands run each time when the rule is on the command line.
- **Without `cmd`**, other rules make the files in its `tgt` and `dep`. So
  `munti all` builds both programs. A [stem rule](#stem-rules) can make the
  files in its `tgt`. They can also be on the disk already, for example an
  archive without source code.
- **With several targets**, one run of the commands makes all of them.
  These are the grouped targets of make (`&:`, manual section 4.10).

### Files

munti works only with files. Each word in `tgt` and `dep` is a file. munti
looks for a file in `dep` in this order:

1. a rule that makes it, with this file in its `tgt` and a `cmd`. This can
   also be a [stem rule](#stem-rules).
2. a file or a directory on the disk. When it is not there, munti stops
   with an error.

In a block without a `cmd`, munti looks for the files in `tgt` in the same
way.

The name of a rule is only a short form for the
[command line](#command-line). In `dep`, it is `${log.tgt}` and not `log`:

- `${dep}` in a command has the same words as the `dep` lines. So these
  words must be files.
- A wrong name is an error of arbo, with its line, for example
  `build.arbo:28: unknown name 'ap.tgt'`.
- A rule without `tgt` is only for the command line. Another rule can use
  the files that it needs: `dep ${all.dep}`.

munti builds only the files that are needed for the command line.

**Each file is made once.** When two rules have the same target, munti runs
the commands of only one. So two programs with the same flags can also have
the same `O`, and each object file is compiled once. munti does not check
that these rules have the same flags. Other flags need another `O`.

### Values

arbo evaluates all values, and munti reads only the results. munti gives
only these values itself:

| Name | Value |
|---|---|
| `${S}` | the directory of the arbo file, when the files have no `S`, see [Paths](#paths) |
| `${O}` | `build`, when the files have no `O` |
| `${stem}` | the text for one file of a [stem rule](#stem-rules) |

A value can use the other values of its rule:

```
app {
	objs {
		tgt ${O}/app.o
	}
	map ${tgt}.map
	tgt ${O}/app
	dep ${objs.tgt}
	cmd ${CC} -Wl,-Map=${map} -o ${tgt} ${dep}

	size {
		dep ${tgt}
		cmd size ${dep}
	}
	report {
		dep ${tgt}
		cmd grep main ${map}
	}
}
```

`${map}` is `build/app.map`. `size` and `report` have no `tgt`, so `${tgt}`
is the one of `app`.

`report` uses the file `${map}`, which the command of `app` makes too. So
it needs the target of `app` in its `dep`. Otherwise its command can run
before the file is there.

### Commands

- Each `cmd` line is one command, and its words are the arguments. munti
  runs the program directly, without a shell, so a command works the same
  way on Windows. A command that needs `>`, `|` or `&&` runs `sh -c`
  itself, for example `sh -c "cat ${dep} > ${tgt}"`. make runs each line
  in a new shell (manual section 5.3).
- Before the commands of a rule run, munti removes its old targets and its
  old depfile. Otherwise an archive keeps old object files, because
  `ar rcs` only adds and replaces files.
- The commands of a rule run one after the other. Commands of
  [several rules](#several-commands-at-the-same-time) can run at the same time.
- `${tgt}` and `${dep}` are the files of the rule, as `$@` and `$+` in make.
  `${log.tgt}` is the target of the rule `log`.

A part of a long command can be another value of the rule. This value can
have several lines:

```
bin {
	tgt ${O}/app.bin
	dep ${app.tgt}
	args -O binary
	args --remove-section .comment
	cmd objcopy ${args} ${dep} ${tgt}
}
```

The two `args` lines are parts of one command,
`objcopy -O binary --remove-section .comment build/app build/app.bin`.

Several rules can use the same command. This is mostly a stem rule, as `elf`
in the [example](#example). When the files have no common part in their
names, the command can be in its own file, here `link.arbo`:

```
group -Wl,--start-group ${LIBS_LINK} -Wl,--end-group
cmd ${CC} -o ${tgt} ${group} ${LIBS_LDFLAGS}
```

Each rule includes this file:

```
app {
	include main/build.arbo
	include link.arbo

	O build
	LIBS ${*.LIB}
	LIBS_LINK ${*.LINK}
	LIBS_LDFLAGS ${*.LDFLAGS} -s
	tgt ${O}/app
	dep ${LIBS}
}
```

The lines are in the block `app` now, so they use the values of `app`. A value
in the root does not work. With `COMMAND ${CC} -o ${tgt} ${LIBS_LINK}` in the
root and `cmd ${COMMAND}` in `app`, the search for `tgt` starts at the line
`COMMAND` ([Lookups](../libs/arbo/README.md#lookups)), and the root has no
`tgt`. The error is `unknown name 'tgt'`.

### Directories

Before the commands of a rule run, munti makes the missing directories of its
targets. So `build/log` needs no rule.

A directory with its own mode has its own rule, and the files in it depend on
it:

```
keys {
	tgt ${O}/keys
	cmd install -d -m 700 ${tgt}
}

server {
	tgt ${O}/keys/server.pem
	dep ${keys.tgt}
	cmd openssl genrsa -out ${tgt} 2048
}
```

- Each new file in a directory changes the time of the directory. So for a
  directory in `tgt`, munti uses the time when the commands ended. make
  uses the time of the directory, so a makefile needs an order-only
  prerequisite here (manual section 4.3).
- munti does not remove an old directory that has files in it. So the
  command must also work when the directory exists, as `install -d` does.

### Paths

munti does not change the paths in the files. All commands run in the
directory where munti was started, and all paths start there.

- `S` is the directory of the source files. Without an `S`, `${S}` is the
  directory of the arbo file that has the `${S}` in it, and `.` for the
  directory where munti was started. So a component finds its files in every
  project. In a [stem rule](#stem-rules), `${S}` is the directory of the file
  with the `tgt` line.
- `O` is the output directory. Without an `O`, `${O}` is `build`.
- An `S` or an `O` counts for its block and for all blocks in it, until one of
  them has its own.
- Each component has its own directory in the `O` of its program, here
  `O ${^O}/log`. The `^` is needed, because `O ${O}/log` is an error:
  `loop: O -> O`.

| In `log/build.arbo` | In `app` | In `boot` |
|---|---|---|
| `${S}/log.c` | `log/log.c` | `log/log.c` |
| `${O}/log.o` | `build/log/log.o` | `build/boot/log/log.o` |

Without an own `O`, two components can have the same path for two object
files, for example when both have a file `init.c`. Then munti makes only
one of them, and it does not report this.

When the source files are in another directory, `S` is in the block with their
`tgt` line. Here, `log.c` is in `log/src`:

```
# Public values, for other files.
log.INC -I${S}/include
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt}

# Internal.
log {
	O ${^O}/log
	CFLAGS ${^CFLAGS} ${INC}
	objs {
		S ${^S}/src
		tgt ${O}/log.o
	}
	tgt ${O}/liblog.a
}
```

A program must not have an `S` in the block with its components, because it
counts for them too. With `S src` in `app`, munti looks for the file of `log`
in `src`: `no rule for 'src/log.c', and no such file`.

### Stem rules

A stem rule makes all files of one kind, for example each object file from
its C file. In make, this is a pattern rule.

To write one, start with a normal rule for one file:

```
cc {
	tgt ${O}/log.o
	dep ${S}/log.c
	depfile ${O}/log.d
	cmd ${CC} ${CFLAGS} -MMD -MF ${depfile} -c -o ${tgt} ${dep}
}
```

Then write `${stem}` for the text that is different for each file. Here
this is `log`:

```
cc {
	tgt ${O}/${stem}.o
	dep ${S}/${stem}.c
	depfile ${O}/${stem}.d
	cmd ${CC} ${CFLAGS} -MMD -MF ${depfile} -c -o ${tgt} ${dep}
}
```

munti uses it for each file that is in the `tgt` of a block without a `cmd`.
In the first example, `log` has the block `objs` with the line
`tgt ${O}/log.o`. This is the `tgt` of `cc`, with `log` for `${stem}`. So
munti adds a copy of `cc` to this block, with the value of `stem`. In the
same way, `log` gets a copy of `ar` for its archive:

```
# Public values, for other files.
log.INC -I${S}/include
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt}

# Internal.
log {
	O ${^O}/log
	CFLAGS ${^CFLAGS} ${INC}
	objs {
		tgt ${O}/log.o

		MUNTI_log_o {
			stem log
			tgt ${O}/${stem}.o
			dep ${S}/${stem}.c
			depfile ${O}/${stem}.d
			cmd ${CC} ${CFLAGS} -MMD -MF ${depfile} -c -o ${tgt} ${dep}
		}
	}
	tgt ${O}/liblog.a

	MUNTI_liblog_a {
		stem liblog
		tgt ${O}/${stem}.a
		dep ${OBJS}
		cmd ${AR} rcs ${tgt} ${dep}
	}
}
```

A copy is a normal rule. So it finds each value in the block with the file, or
in the blocks around it. The copy of `cc` gets `O` and `CFLAGS` from `log`,
and `CC` from the root. No block has an `S`, so `${S}` is the directory of the
file with the `tgt` line, here `log`. The copy of `ar` gets `OBJS` from `log`.
In a stem rule, the values from outside have names in upper case, and its own
values have names in lower case.

This is the command of `munti build/log/log.o`:

```text
cc -O2 -Ilog/include -MMD -MF build/log/log.d -c -o build/log/log.o log/log.c
```

Then munti removes `cc`, `ar` and `elf` from the tree. So `munti cc` is an
error.

#### The stem

- A stem rule has `${stem}` in its `tgt`, and `stem` has no value.
- `${stem}` stands for one or more characters, also for `/`. It can be in
  each line of the rule, and several times in one line. It is always the
  same text.
- Other parts of a file name are normal values. With
  `tgt ${O}/${CHIP}/${stem}.o`, each block can have its own `CHIP`.

#### Which files

- Only files in `tgt` lines count. A file that is only in `dep` must have a
  rule already, or be on the disk. In make, a pattern rule also makes a
  prerequisite. With munti, each file that it makes is in a `tgt`, next to
  the flags for it.
- Only blocks without a `cmd` count. munti does not know yet if an `if` is
  true, so a `cmd` line in an `if` counts too.
- munti compares the text of the lines, because nothing is evaluated yet.
  So the file must have the same names as the stem rule: `${O}/log.o`, and
  not `build/log/log.o` or `${file}`.
- The copy is in the block with the `tgt` line, in the same `if`. So
  `${*.tgt}` also has the files of the copies. The programs use `${*.LIB}`.
- The name of the copy is `MUNTI_` and the file name, with `_` for each
  character that a name in arbo cannot have. When this name is there
  already, munti adds a number: `MUNTI_log_o_2`.

#### Which stem rule

- The nearest one counts: munti looks in the block with the file name, and
  then in the blocks around it. In one block, the one with the shortest
  text for `${stem}` counts, and then the first one.
- munti does not look which source file is there. A project with C and
  assembler files needs two names, for example `${O}/${stem}.c.o` and
  `${O}/${stem}.S.o`.
- munti does not know yet if an `if` is true. So an `if` belongs inside
  the stem rule. Or the stem rules in both branches have the same name.
- One stem rule can make `parse.c` from `parse.y`, and another one `parse.o`
  from `parse.c`. Then both files must be in `tgt` lines.
- A stem rule can have blocks with their own `cmd`. A block without a `cmd`
  in it gets no copy of another stem rule.

#### One file with its own flags or command

A block can have its own flags, and a file can have its own rule. Here, only
`heap.c` is compiled with `-fno-builtin`, and `page.o` has the text of
`page.html`:

```
# Public values, for other files.
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt} ${log.special.tgt} ${log.page.tgt}

# Internal.
log {
	O ${^O}/log
	objs {
		tgt ${O}/log.o
	}
	special {
		CFLAGS ${^CFLAGS} -fno-builtin
		tgt ${O}/heap.o
	}
	page {
		tgt ${O}/page.o
		dep ${S}/page.html
		cmd ld -r -b binary -o ${tgt} ${dep}
	}
	tgt ${O}/liblog.a
}
```

A source file can also be a target. Then `S` is the output directory:

```
# Public values, for other files.
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt} ${log.generated.tgt}

# Internal.
log {
	O ${^O}/log
	objs {
		tgt ${O}/log.o
	}
	version {
		tgt ${O}/version.c
		dep ${S}/version.sh
		cmd sh ${dep} ${tgt}
	}
	generated {
		S ${O}
		tgt ${O}/version.o
	}
	tgt ${O}/liblog.a
}
```

#### Messages

A message for an error in a copy has the line in `cc`, and then the name
of the copy and the line with the file name. With the typing error
`${CFLAG}` in `cc`:

```text
build.arbo:9: unknown name 'CFLAG'
  for 'app.log.objs.MUNTI_log_o' from log/build.arbo:12
```

### When the commands run

The commands of a rule with a `tgt` run in these cases:

- A target is missing, or it is older than a file in `dep`, as in make.
- A file in `dep` was made in this build. The time of this file can be older
  than the target, for example after `cp -p` or `tar x`, or the same when a
  build is fast. make looks only at the time. In a test with `cp -p`, it did
  not run the command for the target.
- A command is not the same as in the last build, for example after a
  change of `CFLAGS`. make does not check this. kbuild does it with
  `if_changed` (Linux v6.18-rc3, scripts/Kbuild.include:196-197).
- A command failed in the last build. In a test with make, the first
  command of a recipe made `y.txt` and the second one failed. The next
  `make` said `'y.txt' is up to date`.
- Another program changed the target after the last build. This does not
  count for a [directory](#directories).

For this, munti saves the commands and the time of each target, but only
after all commands of the rule succeeded. The file is `munti.state` in the
`O` of the root, so in the example it is `build/munti.state`. It also has the
names of the [header files](#header-files).

### Several commands at the same time

`munti -j 8` runs up to 8 commands at the same time. Without `-j`, this number
is the number of CPUs. `-j 1` runs one command after the other, always in the
same order.

- A rule starts when all files in its `dep` are made. The order of the rules in
  the arbo files does not matter.
- So when a command reads a file that another rule makes, this file must be in
  the `dep` of its rule. Otherwise the command can run too early. With `-j 1`,
  the other rule may run first by chance, and nobody sees the mistake.
- After the first error, munti starts no new command. It waits for the commands
  that run, and saves what they made. Then it prints the error, so this is the
  last message.
- The commands write directly to the terminal, as in make. So the messages of
  two compilers can be mixed.
- munti does not know how many CPUs one command uses. `gcc -flto=auto` and
  `make -j8` start more programs themselves.

### Header files

`depfile` is the file that the compiler writes with the names of the header
files, for example GCC with `-MMD -MF`. For munti, these names are like
words in `dep`, but `${dep}` does not have them. So after a change of `log.h`,
munti compiles `main.c`, `boot_main.c` and `log.c` again. When a rule of this
build makes one of these files, this rule runs first.

The names are from the last build, so some of them can be old. munti does not
make a file only because of such a name, and a loop from such a name is not an
error.

munti reads a depfile only once, when the commands ended, and saves the
names in `munti.state`. ninja does the same with its option `deps = gcc`.

- The next start reads one file, and not one depfile for each object file.
  For a project with 901 C files and nothing to do, munti takes 20 ms. A
  prototype that read all depfiles took 78 ms.
- munti writes the names before the time of the target. So when munti is
  killed, no target looks finished without its names.

#### Generated header files

Before the first build, there is no `depfile`. So a generated header must
be in the `dep` of each file that uses it. For an object file, this is a
`dep` line next to its `tgt`. In the component `log`, only `log.c` uses the
header `version.h`:

```
# Public values, for other files.
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt} ${log.with_version.tgt}

# Internal.
log {
	O ${^O}/log
	objs {
		tgt ${O}/heap.o ${O}/list.o
	}
	version {
		tgt ${O}/version.h
		dep ${S}/version.in
		cmd cp ${dep} ${tgt}
	}
	with_version {
		CFLAGS ${^CFLAGS} -I${O}
		tgt ${O}/log.o
		dep ${version.tgt}
	}
	tgt ${O}/liblog.a
}
```

- The files in the `dep` of a block without a `cmd` are needed before the
  files that stem rules make for it. This is as in make, where the line
  `log.o: version.h` adds a prerequisite to `log.o`. The command of `cc` does
  not have them in `${dep}`.
- After a change of `version.in`, munti compiles only `log.c` again. With
  the three files in one block, it compiles all three.
- When another component uses the header, `log` has a public value for it,
  `log.VERSION_H ${log.version.tgt}`. The other component has
  `dep ${log.VERSION_H}` for the files that use the header.
- When a file uses the header without such a line, the compiler can run
  before the header is there: `version.h: No such file or directory`.

### Command line

```text
munti [-f FILE] [-j N] [NAME=VALUE]... [TARGET]...
```

- `TARGET` is a file or the name of a rule: `munti build/log/liblog.a` or
  `munti app.log`. munti first looks for a rule with this file in its `tgt`,
  and then for a rule with this name.
- The name is a short form for all files in the `tgt` of the rule. A phony
  rule has only its name.
- The name is the path of the block. So it is `app.log` and not `log`,
  because `boot` has a `log` too.
- `munti build/log/log.o` builds one object file, and `munti app.log.objs`
  all object files of `log`. A stem rule makes a file only when a `tgt` line
  has it.
- Without a `TARGET`, munti builds the first rule in the project file. A rule
  in an included file does not count here, and a stem rule does not either.
- The project file is `build.arbo` in the current directory, or `FILE`. So
  munti can also start in the directory of a component, see
  [One component alone](#one-component-alone).
- `N` is the number of commands that can run
  [at the same time](#several-commands-at-the-same-time), from 1.
- `munti CC=clang` replaces the value of `CC` in the root, and
  `munti app.CFLAGS=-O0` the one in the block `app`. A name that has no
  value is an error. `S` and `O` always have one, so `munti O=out` works in
  each project.

## Workflow with components

This is how the arbo files of a project with components look. munti does not
know these names: they are names of the project. Another project can do it in
another way.

A component, such as `main` or `log`, is a part of a program with its own
directory and arbo file. Here, `log` uses `hal`:

```
include ../hal/build.arbo

# Public values, for other files.
log.INC -I${S}/include
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.LDFLAGS
log.OBJS ${log.objs.tgt}

# Internal.
log {
	O ${^O}/log
	CFLAGS ${^CFLAGS} ${INC} ${hal.INC}
	objs {
		tgt ${O}/log.o
	}
	tgt ${O}/liblog.a
}
```

The file starts with an `include` line for each component that it uses. Then
it has the public values. They are like the header file of a C library: other
files use only these. A component needs only the ones that another file uses.

| Value | Meaning | Used in |
|---|---|---|
| `INC` | the `-I` option for its header files | `CFLAGS` of each component that uses it |
| `LIB` | its archive | the program: `LIBS ${*.LIB}`, for `dep` |
| `LINK` | its archive on the link line | the program: `LIBS_LINK ${*.LINK}` |
| `LDFLAGS` | its options at the end of the link line, for example `-lm` | the program: `LIBS_LDFLAGS ${*.LDFLAGS}` |
| `OBJS` | its object files | the rule `ar`, and a program [without archives](#link-without-archives) |

The public values have upper case names. So `${hal.objs.tgt}` in the file of
`log` is wrong, and `${hal.OBJS}` is right. `S`, `O` and `CFLAGS` are also in
upper case, because the [stem rules](#stem-rules) take them. They are not
public.

A component names each component that it uses in two places: `include` and
`CFLAGS`. It gets nothing through another component. When `main` uses `log`
and `hal`, it names both, although `log/build.arbo` includes the file of
`hal` already.

A component does not know its program, and does not change it. The program
collects the values: `${*.LIB}` has the `LIB` of each block that is directly
in the block of the program
([Lookups](../libs/arbo/README.md#lookups)). A component without `LIB` or
`LDFLAGS` adds nothing to the list.

A program can also have its components in a block of its own, for example
`libs`. Then the list is `${libs.*.LIB}`. This is good for a program that has
other blocks too, see [One component alone](#one-component-alone).

The lists of a program are for the stem rule, so they have upper case names
too. But they must have other names than the values that they collect, because
`${*.LINK}` also looks into programs. When `app` has the program `boot` in it
([Several programs](#several-programs)) and the list of `boot` is also called
`LINK`, `app` gets the archives of `boot`. So the names of the lists start with
`LIBS`.

### Includes

A component file includes all components that it uses. So `app` includes
only `main/build.arbo`, and it gets the blocks `app.main` and `app.log`.

- arbo adds a file only once to a block
  ([Include](../libs/arbo/README.md#include)). When `main` also includes
  `hal/build.arbo`, and this file includes `log/build.arbo`, `app` still
  has one `log`.
- The `include` lines of a component are at the top of its file, not in its
  block. So a program has only one copy of each component.
- Two component files can include each other.
- A program builds and links all components that are in its block and have a
  `LIB`. A component that some programs do not need has an `if` around its
  lines `LIB` and `LINK`.
- Write each `include` without an `if`. The `if` is around the lines that
  use the component. Here, `LOG` is 0 or 1 in each program, and
  `log/build.arbo` has the same `if` around `LIB` and `LINK`:

```
include ../log/build.arbo

# Public values, for other files.
main.LIB ${main.tgt}
main.LINK ${main.tgt}
main.OBJS ${main.objs.tgt}

# Internal.
main {
	O ${^O}/main
	if ${LOG}
		CFLAGS ${^CFLAGS} -DLOG=1 ${log.INC}
	endif
	objs {
		tgt ${O}/main.o
	}
	tgt ${O}/libmain.a
}
```

With an `if` around the `include`, arbo adds the lines of the file again
for each `if`
([The same file in two `if`s](../libs/arbo/README.md#the-same-file-in-two-ifs)).
In a test, the 154 components of ESP-IDF included each other, with the
conditions of their CMake files. With the `if`s around other lines, arbo
read all files in 2.8 ms. With the `if`s around the `include` lines, it was
not finished after 20 s.

### Include directories

`INC` has the `-I` option for the header files of the component itself.

- When `log.h` includes `hal.h`, each component that includes `log.h` uses
  `hal` too. Without `${hal.INC}`, the compiler reports
  `fatal error: hal.h: No such file or directory`.
- Two components can use each other. `INC` has no value of another
  component, so there is no loop.

### Link with archives

Each component makes an archive, and the program links all of them. This is
`elf` from the [example](#example):

```
elf {
	tgt ${O}/${stem}.elf
	dep ${LIBS}
	group -Wl,--start-group ${LIBS_LINK} -Wl,--end-group
	cmd ${CC} -o ${tgt} ${group} ${LIBS_LDFLAGS}
}
```

- **The group.** GNU ld reads each archive once, in the order of the command
  line, and takes a member only for a symbol that is undefined at this time
  (ld manual, option `-l`). It reads the archives in a group again, until it
  finds nothing new (option `--start-group`). So the order of the archives
  does not matter, and two components can need each other.
- **Other linkers.** LLD does not need the group, but it knows the two
  options. The linker of Apple does not know them, and does not need them. A
  project for macOS has an `if` around the line `group`, and there it is
  `group ${LIBS_LINK}`.
- **`LIB` and `LINK`.** `dep` can have only files, but the link line can also
  have options. When a program needs all members of the archive, the component
  has `log.LINK -Wl,--whole-archive ${log.tgt} -Wl,--no-whole-archive`.
- **`LIBS_LDFLAGS` is at the end**, because an option such as `-lm` must be
  after the archives that need it. For `-u`, the place does not matter.
- **`-u` is for a component that no other file needs**, because ld takes
  nothing from its archive: `log.LDFLAGS -Wl,-u,log_init`.

### Link without archives

The linker can also get the object files. Then only the program is
different. The components have `OBJS` for this:

```
elf {
	tgt ${O}/${stem}.elf
	dep ${LIBS_OBJS}
	cmd ${CC} -o ${tgt} ${dep} ${LIBS_LDFLAGS}
}

app {
	include main/build.arbo

	O build
	CFLAGS -O2
	LIBS_OBJS ${*.OBJS}
	LIBS_LDFLAGS ${*.LDFLAGS}
	tgt ${O}/app.elf
}
```

- munti does not make the archives, because no rule needs them.
- ld takes all object files on the line, in any order. So this needs no
  group and no `-u`.
- The program also has the object files that nothing needs. And when two of
  them define the same function, ld reports `multiple definition`. From
  archives, it takes only the members that it needs.

### The same lines in each component

In `log/build.arbo` of the [example](#example), only the line
`tgt ${O}/log.o` is special. The other lines are the same in each component,
except for the name. A project can write five of them only once, in their
own file. This is `lib.arbo`:

```
# Public values, for other files.
LIB ${tgt}
LINK ${tgt}
OBJS ${objs.tgt}

# Internal.
O ${^O}/${NAME}
tgt ${O}/lib${NAME}.a
```

This is `log/build.arbo` with this file:

```
# Public values, for other files. The other ones are in lib.arbo.
log.INC -I${S}/include

# Internal.
log {
	NAME log
	include ../lib.arbo

	CFLAGS ${^CFLAGS} ${INC}
	objs {
		tgt ${O}/log.o
	}
}
```

The line with `INC` is not in `lib.arbo`, because `${S}` is the directory of
the file that has the `${S}` in it. With the line `S ${^S}` in the block `log`,
it is the directory of `log` in `lib.arbo` too.

### Several programs

A program is a block that sets its compiler, its flags and its `O`, and
includes its components. A component uses the values of the block that
includes it.

- The programs of a project are next to each other in the project file, as
  `app` and `boot` in the [example](#example).
- A component can build a program in the same way. Here, `main` needs the
  program `boot`. This is `boot/build.arbo`:

```
# Public value, for other files.
boot ${boot.tgt}

# Internal.
boot {
	include ../boot_main/build.arbo

	CC riscv32-esp-elf-gcc
	AR riscv32-esp-elf-ar
	O ${^O}/boot
	CFLAGS -Os -DBOOT=1
	LIBS ${*.LIB}
	LIBS_LINK ${*.LINK}
	LIBS_LDFLAGS ${*.LDFLAGS}
	tgt ${O}/boot.elf
}
```

This is `main/build.arbo`. The project file has only the program `app`:

```
include ../log/build.arbo
include ../boot/build.arbo

# Public values, for other files.
main.LIB ${main.tgt}
main.LINK ${main.tgt}
main.OBJS ${main.objs.tgt}

# Internal.
main {
	O ${^O}/main
	CFLAGS ${^CFLAGS} ${log.INC}
	objs {
		tgt ${O}/main.o
	}
	tgt ${O}/libmain.a
	dep ${boot}
}
```

`app` has the block `app.boot` now, with its own `app.boot.log`. munti makes
`boot.elf` before `libmain.a`, because it is in `dep`. `${*.LIB}` looks only
at the blocks directly in `app`, so `app.elf` has no archives of `boot`.

A name that the block `boot` does not have is found in `app`, and munti
does not report this:

- Without `CFLAGS` in `boot`, its files are compiled with the `CFLAGS` of
  `app`.
- When `boot_main/build.arbo` does not include `log/build.arbo`,
  `${log.INC}` is the one of `app`. But `boot.elf` has no archive of `log`,
  so ld reports `undefined reference`. With `boot` in the project file, this
  is an error of arbo: `unknown name 'log.INC'`.

A phony rule can also be in several programs. When both programs include
the same `flash.arbo`, `app.flash` and `boot.flash` are two rules. Each one
uses the values of its program.

### One component alone

munti can also build only one component: it starts in the directory of the
component, and the `build.arbo` there is the project file. So this file needs
the compiler, the flags and the stem rules. ilaro has them in one file in its
top directory, `base.arbo`, and each `build.arbo` includes it. This is a small
`base.arbo`:

```
if !defined ${^CC}
	CC cc
	AR ar
	CFLAGS -O2
endif

cc {
	tgt ${O}/${stem}.o
	dep ${S}/${stem}.c
	depfile ${O}/${stem}.d
	cmd ${CC} ${CFLAGS} -MMD -MF ${depfile} -c -o ${tgt} ${dep}
}

ar {
	tgt ${O}/${stem}.a
	dep ${OBJS}
	cmd ${AR} rcs ${tgt} ${dep}
}

elf {
	tgt ${O}/${stem}.elf
	dep ${OBJS} ${LIBS}
	group -Wl,--start-group ${LIBS_LINK} -Wl,--end-group
	cmd ${CC} -o ${tgt} ${OBJS} ${group}
}
```

This is `log/build.arbo`:

```
include ../base.arbo

# Public values, for other files.
log ${log.tgt}
log.INC -I${S}/include
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt}

# Internal.
log {
	O ${^O}/log
	CFLAGS ${^CFLAGS} ${INC}
	objs {
		tgt ${O}/log.o
	}
	tgt ${O}/liblog.a
}
```

In the directory `log`, `munti` makes `build/log/liblog.a`, because `log` is
the first rule in this file. With the line `log ${log.tgt}`, other files can
write `${log}` for the archive.

A program has the same form. Its components are in its block `libs`. This is
`app/build.arbo`:

```
include ../base.arbo

# Public value, for other files.
app ${app.tgt}

# Internal.
app {
	objs {
		O ${^O}/app
		CFLAGS ${^CFLAGS} ${libs.log.INC}
		tgt ${O}/app.o
	}
	libs {
		include ../log/build.arbo
	}
	OBJS ${objs.tgt}
	LIBS ${libs.*.LIB}
	LIBS_LINK ${libs.*.LINK}
	tgt ${O}/app/app.elf
}
```

The project file has only the programs:

```
include app/build.arbo

all.dep ${app}
```

- **Each program has its own components.** `${libs.*.LIB}` has only the ones
  that this program includes, and the ones that they include. A component that
  only another program uses is not there.
- **`O` and `CFLAGS` are in `objs`**, because they are only for the files of the
  program itself. In the block `app`, the components get them too. Then `log.c`
  is compiled into `build/app/log`, with the `-I` options of `app`.
- **`CFLAGS` names each component** that the C files of the program use.
  `${libs.*.INC}` also has the directories of components that only other
  components use.
- **The settings count only in the root.** `log/build.arbo` includes
  `base.arbo` again, now in the block `app.libs`. There, `${^CC}` is the `CC` of
  the root, so the condition is false
  ([Default values](../libs/arbo/README.md#default-values)). So
  `munti CC=clang` is for all files.
- **A program can have its own settings.** With the lines `CC gcc`, `CFLAGS -Os`
  and `O ${^O}/small` in the block `app`, its components use them too.
- **The stem rules are not in the `if`**, because munti adds its rules before
  it knows if an `if` is true.
- **Two programs can use the same component.** Each one has its own copy of the
  lines. But the files are the same, so munti makes them
  [only once](#files).

The copies need time and memory. In a test, each program included 100
components with 10 files each. With nothing to do, munti needed 10 ms and 9 MB
for one program, and 140 ms and 74 MB for 10 programs.

## Not decided yet

- **Directories for `include`.** `include ../log/build.arbo` needs the place
  of `log`. In ESP-IDF, a component can be in one of several directories.
  arbo can look for a file in a list of directories
  ([Included files](../libs/arbo/README.md#included-files)). munti needs
  an option for this list, such as `-I` in make, or a value in the arbo
  file ([below](#one-arbo-file-for-all-tools)).
- **Other options for the users of a component.** `INC` is only for `-I`. In
  ESP-IDF, 8 of 153 components also have `-D` or other options for their
  users, for example mbedtls (components/mbedtls/CMakeLists.txt:82). They
  need a second name, for example `def`.
- **Flags for one file of a component.** When `log/build.arbo` has no block
  for `log.c`, a program cannot change the flags of only this file.
- **Typing errors.** `deps lock.o` is not an error, because a block can have
  any names. `${*.LBI}` is an empty list, also without an error. munti could
  report names that no line uses.
- **The place of the copies.** A copy of a stem rule is in the block with the
  `tgt` line, so `${*.tgt}` has its files too. The copies could be in one
  block of this block, for example `MUNTI`.
- **One word for each word of a value.** When `dirs` is `a b`, `-I${dirs}`
  is one word, `-Ia b` ([Lookups](../libs/arbo/README.md#lookups)). make
  has `addprefix` and `patsubst` for this. In rc, `-I^$dirs` gives
  `-Ia -Ib`.
- **Mixed messages.** With several commands at the same time, their messages can
  be mixed. ninja collects the messages of a command and prints them in one
  piece. But then the compiler does not write to a terminal, so it uses no
  colours without an option.
- **More options.** `-n`, which only prints the commands, as in make, and
  `-w`, which prints why the commands of each rule run. The prototype had
  both.

### One arbo file for all tools

This is only a first idea, and it needs more work.

One arbo file describes the whole project, and each tool reads only its
own nodes in it. munti has the nodes `MUNTI_CONFIG` and `MUNTI_BUILD`.
Here, a configuration tool has the node `KCONFIG`:

```
KCONFIG {
	LOG_LEVEL {
		default 3
	}
}

MUNTI_CONFIG {
	dirs components
}

MUNTI_BUILD {
	include build.arbo
}
```

- `MUNTI_CONFIG` has the options of munti, for example the directories
  where it looks for the files of `include` lines. The name `dirs` is only
  an example.
- `MUNTI_BUILD` has the rules. They can also be in this block, without the
  file `build.arbo`.
- arbo can already read only the lines in one node of a file
  ([One file for several programs](../libs/arbo/README.md#one-file-for-several-programs)).

In a test with `hello_world`, one file had these three nodes, and munti ran
the same commands as without them.

These points are open:

- **Options.** Which options `MUNTI_CONFIG` has, and their names.
- **Automatic includes.** munti could include the arbo files in `dirs`
  itself. Now, each program and each component has its own `include` lines,
  and this puts each component into the block of its program.
- **Values of other tools.** munti does not read `KCONFIG`. The
  configuration tool could write its values to an arbo file, and
  `MUNTI_BUILD` includes this file. It must exist before munti starts,
  because arbo reads all files first.
- **Common values.** No tool reads the lines in the root of the file, and
  an `include` there is not read either. So a value for several tools must
  be in a file that each node includes.
- **Files of a component.** A component has one file for each tool, for
  example `build.arbo` and `kconfig.arbo`. With one file for all tools, an
  `include` needs a way to read only one node of it.

## Later: ESP-IDF

ESP-IDF needs more than ilaro. LTO, and where functions go in the memory
(ldgen does this today), are also topics for later.

### Components of ESP-IDF

- One file is compiled for several programs. 118 `.c` and `.h` files
  under `components/` test `BOOTLOADER_BUILD`, 25 test `ESP_TEE_BUILD`
  and 5 test `IS_ULP_COCPU`. The ULP programs on RISC-V use other tools,
  riscv32-esp-elf (docs/en/api-reference/system/ulp-risc-v.rst:125). So
  each program includes the components in its block.
- A component names all components that it uses
  ([Workflow with components](#workflow-with-components)). With CMake, it
  also uses some without naming them: the common components, for example
  `freertos` and `log` (tools/cmake/build.cmake:238-239), and the
  `REQUIRES` of the components that it names.
- In `hello_world`, a component uses the header files of 10 other
  components on average, and of 30 at most (esp_hw_support). In a test, all
  316 files of the app compiled with only the `-I` options of these
  components: 48 for each file, and 73 with CMake. The app linked with the
  archives of these components, and had the same symbols as with CMake.
- The program includes `main`, and the components that it needs but no other
  component uses. In this test, these were cxx, esp_partition, esp_pm,
  esp_security, esp_stdio and pthread.
- A component can use the values of its program. Today, the bootloader
  and the TEE set `NON_OS_BUILD`
  (components/bootloader/subproject/CMakeLists.txt:81,
  components/esp_tee/subproject/CMakeLists.txt:28), and log then takes
  other files (components/log/CMakeLists.txt:14-15). With munti:

```
# Public values, for other files.
log.LIB ${log.tgt}
log.LINK ${log.tgt}
log.OBJS ${log.objs.tgt}

# Internal.
log {
	O ${^O}/log
	objs {
		tgt ${O}/log.o
		if ${NON_OS_BUILD}
			tgt ${O}/noos.o
		else
			tgt ${O}/os.o
		endif
	}
	tgt ${O}/liblog.a
}
```

- The header of a ULP program is generated, and the project names the files
  that use it (`OBJECT_DEPENDS`, components/ulp/project_include.cmake:215).
  In munti, these files have a [`dep` line](#generated-header-files).
- A name in arbo cannot have a `-`, so `esp-tls` is `esp_tls`.

### Test with `hello_world`

A prototype built `hello_world` for esp32c3. One run of 552 commands made
the app, the bootloader, the partition table and the flash image, and the
image starts in QEMU. munti runs the same 552 commands. One after the
other, they need 32 s. Each component has its own arbo file in the form of
[Workflow with components](#workflow-with-components), which includes all
that the component needs. The bootloader program can be in the project file
or in the file of the component `bootloader`.

The link line of the app has 41 archives in a group, each one once. With
CMake, it has 204 archives, because components need each other. The one of
the bootloader has 29. The app has the same symbols and sections as with
CMake.

Without debug information, 436 of the 438 object files are the same as
with CMake. The other two have the time of the build in them. Times with
16 jobs, without ccache. munti also makes the flash image in this time:

| | `idf.py build` | munti |
|---|---|---|
| all files | 7.9 s | 5.8 s |
| one changed file | 1.58 s | 0.98 s |
| nothing to do | 0.78 s | 0.02 s |

Not done in this test:

- A script wrote the component files from the data of the CMake build.
- `sdkconfig` and `sdkconfig.h` came from the CMake build.
- The components still have archives, because the linker script came from
  ldgen.

### No archives

ESP-IDF links archives, because ldgen places code by the name of the
archive (components/log/linker.lf:2: `archive: liblog.a`). Decided for
later: a wrapper for `as` in place of ldgen. GCC starts the wrapper, which
changes the names of the sections in the assembler text and then starts
the real `as`. This also works with LTO, but only with GCC. In a test,
full LTO made `hello_world` for esp32c3 16.8 % smaller.

Then the components need no archives, see
[Link without archives](#link-without-archives). This solves three
problems, because ld takes all object files on the command line, in any
order:

- **Components that need each other.** ESP-IDF has such cycles:
  esp_system -> bootloader_support -> efuse -> esp_system, and more
  through esp_partition, esp_mm and mbedtls
  (components/esp_common/CMakeLists.txt:21-28). So its archives are on the
  line several times.
- **A symbol that no file needs yet.** freertos calls `app_main`, which
  the application defines, and forces it with `-u app_main`
  (components/freertos/CMakeLists.txt:224-230). Outside test directories,
  the build files of ESP-IDF components force 91 symbols with `-u`.
- **A weak and a normal `foo`.** With `libweak.a libstrong.a`, ld takes
  the weak one, and prints nothing. With `weak.o strong.o`, it takes the
  normal one. In ESP-IDF, 91 `.c` files outside test directories have weak
  definitions.

These points are open:

- **Files that nobody needs.** An archive leaves them out. In
  `hello_world` for esp32, ld takes 193 of 310 object files, and not
  `timers.c` of FreeRTOS. Without archives, a component must have only the
  files that the program needs.
- **Two normal definitions.** With archives, ld takes the first one. With
  object files, this is an error, `multiple definition`. wpa_supplicant
  has this: `eap_fast.c` includes `eap_fast_pac.c`
  (components/wpa_supplicant/src/eap_peer/eap_fast.c:21), and both are
  compiled.
- **Libraries without sources**, such as the ones for Wi-Fi: they have no
  `as` step, so a program must change the object files in the archive.

## Dropped ideas

- **A level `target`** (`target.app { ... }`): the keys in the block
  already show that it is a rule.
- **Scopes** (`scope.app { ... }`): a program sets `O` and includes its
  components in its block. This does the same without a new word.
- **A list of names for one command** (`each`): a stem rule does this.
- **`%` for the stem**, as in make: `${stem}` is a normal name of arbo, so
  the lines need nothing new. And a command can have a `%`, for example
  `date +%s`.
- **Longer names for the keys**, `output`, `depends` and `recipe`: with
  short names, the arbo files of `hello_world` are 5 % shorter.
- **`out` for `tgt`**: a block without a `cmd` makes nothing, so its files are
  not its output. They are targets that other rules make.
- **`in` for `dep`**, as `$in` in ninja: these files are not always the
  input of the command. A generated header is in `dep`, but not in the
  command of the compiler.
- **Automatic variables**, as `$@` and `$^` in make: `${tgt}` and `${dep}`
  are normal values. They also work in other lines than `cmd`, for example
  in `log.LIB ${log.tgt}`.
- **No copy of `cc` in the tree**: munti evaluates the lines of `cc` for
  each file, as if `cc` were in the block that needs the file. Then the
  final tree does not have these rules, and munti must keep their values
  itself.
- **Stem rules for the files in `dep`**, as pattern rules in make: for
  `dep ${objs}`, munti had to look for the file names in other lines before
  the evaluation. And with `dep ${*.OBJS}` in `app`, both `app` and `log`
  were the block for `log.o`, with different flags. Now only the block with
  the `tgt` line makes the file.
- **An `include` of `cc` in each block with object files**, and no search
  for stem rules in the blocks around it: each of these blocks needs one
  more line, and a program cannot replace the rule of its component.
- **Another search in arbo**, which starts in the block that uses the value:
  with `COMMON ${CFLAGS} -Wall` in the root, the line `CFLAGS ${COMMON} -g`
  in `log` is a loop.
- **`${CWD}`** for the directory of the arbo file: each component had the line
  `S ${CWD}`. Now `${S}` is this directory without a line.
- **`${S}/build` for `O`**, when the files have no `O`: then each component has
  its own directory `build`. And each directory where munti starts has its own
  `munti.state`. So after `munti` in `log` and then in `main`, munti makes the
  files of `log` again, each time.
- **Output paths that munti makes** from `O` and the directory of the arbo
  file: munti can do this only for the words in its keys. So a command
  could use `${dep}`, but not a value such as `${OBJS}`.
- **The archives of other components in the `dep` of a component**: two
  components cannot need each other then. And in the command of an archive,
  `${dep}` also has the archives of other components.
- **Lists that the components fill.** The file of a component had the lines
  `LIBS ${log.tgt}` and `LINK ${log.LINK}` above its block, so it changed the
  lists of its program. The place of these two lines decided about the order
  on the link line. Now the program collects the values itself.
- **The order of the archives from the components**, with
  `LINK ${tgt} ${hal.tgt}` in `log`: each component named the others in a
  third place, and the program had many archives several times. In a
  calculation with 20,000 random projects, 0.2 % did not link. With a group,
  no order is needed.
- **One archive for all object files of a program**: the linker can get the
  object files directly.
- **Names of rules in `dep`**, such as `dep hal`: each word was a rule or a
  file, and `${dep}` in a command had the name, not the file.
- **Include directories through another component**, as `PUBLIC` and
  `INTERFACE` in CMake: the `INC` of `log` also had the `INC` of `hal`. Then
  a component does not name all that it uses, and two components cannot have
  the `INC` of each other.
- **An order-only key**, as `|` in make (manual section 4.3): the file must
  exist first, but a change of it does not run the commands again.
  Directories and [generated header files](#generated-header-files) work
  without this key. With it, a component would not need to name the files
  that use a generated header. The key can be added later.
- **Values that munti makes**, such as a link line in the right order: munti
  was harder to understand, and an `if` could not use these values. Now the
  project decides this with its lines.
- **`.LIBS` or `^LIBS` at the start of a line**, to add words to a list in
  a block around: the program collects the values with `${*.LIB}`.
- **All components in the root**, next to the programs: each program collected
  them with `${^*.LIB}`. So it also linked the components that only other
  programs use.
- **An `include` in the block of a component**, for a component that only this
  one uses: then each component has its own copy of `hal`, with its own copies
  of all that `hal` uses. In a test with 20 components that each use 8 others,
  this was 34,312 copies, and munti needed more than 5 s and 2.6 GB with nothing
  to do. And an archive does not contain the other archives, so the program must
  link all of them anyway.
- **`if ${S} eq "."` around the settings**, which is true only in the directory
  where munti starts: each component needs this `if`, and the stem rules need
  a file of their own.
- **One file with a list of all components**, which only the project
  includes: a component is then not complete. The list must have all that
  it needs.
- **Each file only once in the whole project**: each program needs its own
  copy of a component. So arbo adds a file once to each block.
- **A binary as a munti concept** (`binary.app`, `binary.bootloader`):
  it is specific to ESP-IDF. For munti, a program is a rule like all others.
- **A rule for each binary in the component file** (`log`, `log_bootloader`,
  `log_tee`): a project that adds a binary must edit every component that the
  binary uses. Every value also needs the same suffix, because one evaluation
  gives one `${CC}`.

## Next steps

ESP-IDF: the configuration, component files that are written by hand, and the
wrapper for `as`.

## Versions

The tests used GNU Make 4.4.1, GNU ld 2.47 and GCC 16.2.1 on Linux. The
ESP-IDF numbers and paths are from ESP-IDF commit 8b23ce6c0489
(2026-12-16), with GCC esp-16.2.0_20261109 and QEMU esp_develop_9.2.2. All
times are from a laptop with an AMD Ryzen 7 PRO 6850U.
