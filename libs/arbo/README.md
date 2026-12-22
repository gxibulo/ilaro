# arbo

arbo is a text format for data that people write and programs read:
configuration, build descriptions and the inputs of other tools. A file
describes a tree of named nodes that hold values. Conditions choose the
lines that count. Lookups take values from other nodes, or from the
program that reads the file.

```
# The text editor of the project.
program.edit {
	version 1.10
	summary "A small text editor"
	package edit-${version}.tar.gz
	sources main.c buffer.c
	if ${os} eq "windows"
		sources console_win.c
		libs user32
	else
		sources console_posix.c
		if ${os} eq "linux"
			flags -D_GNU_SOURCE
		endif
	endif
	help
		| Edits text files.
		| Press F1 for the list of keys.
}
```

`${version}` is the value of the node `version` in the same block. No
node has the name `os`: the program that reads the file gives its
value. With `linux` for `os`, the file gives these values:

| Node | Words of the value |
|---|---|
| `program.edit.version` | `1.10` |
| `program.edit.summary` | `A small text editor`, one word |
| `program.edit.package` | `edit-1.10.tar.gz` |
| `program.edit.sources` | `main.c` `buffer.c` |
| `program.edit.sources` | `console_posix.c`, a second value |
| `program.edit.flags` | `-D_GNU_SOURCE` |
| `program.edit.help` | one word: the two text lines, joined with a newline |

arbo gives the names no meaning. `program`, `sources` and `os` are names
of this example. The program that reads the file gives them their
meaning. So one format and one library serve many programs.

This directory has the library for arbo files, in C. It reads files,
gives the values of the nodes, changes files and writes them. A program
can also make a file from nothing. This README describes the format
first, and then the library.

## Use

Read a file and get the values of one node:

```c
#include <string.h>

#include "arbo/arbo.h"

/* Give the value of `os`. arbo searches the tree for the other names. */
static int lookup(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	if (strcmp(name, "os"))
		return arbo_lookup_default(ctx, name, value);
	return bazo_svec_push(value, data);
}

struct arbo t = ARBO_INIT(t);
struct bazo_sbuf msg = BAZO_SBUF_INIT;
struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, "linux", &msg);
struct arbo_values vals = ARBO_VALUES_INIT;
const struct arbo_node *src;
size_t i;
int err;

err = arbo_parse_file(&t, "project.arbo", &msg);
if (!err) {
	src = arbo_find(t.root, "program.edit.sources");
	err = arbo_eval(src, &ctx, &vals);
}
if (err == ARBO_EDATA)
	bazo_die("%s", msg.buf);
if (err)
	bazo_die("project.arbo: %s", arbo_strerror(err));

/* Each kept `sources` line is one value. */
for (i = 0; i < vals.nr; i++)
	use(vals.v[i].words.v, vals.v[i].words.nr);
```

Change the file and write it:

```c
static const char *const words[] = { "undo.c", "redo.c" };
struct arbo_item *file = arbo_first_file(&t);
/* The second item of the file is the block `program.edit {`. */
struct arbo_item *block = arbo_next(arbo_first(file));
struct arbo_item *branch;

if ((err = arbo_add_if(block, NULL, "${os} ne \"windows\"", &branch)) ||
    (err = arbo_add_comment(branch, NULL, "Not ported yet.", NULL)) ||
    (err = arbo_add_value(branch, NULL, "sources", words, 2, NULL)) ||
    (err = arbo_write_file(file, "project.arbo")))
	bazo_die("project.arbo: %s", arbo_strerror(err));

arbo_values_release(&vals);
arbo_release(&t);
bazo_sbuf_release(&msg);
```

The block in `project.arbo` now ends with these lines:

```text
	if ${os} ne "windows"
		# Not ported yet.
		sources undo.c redo.c
	endif
}
```

## Goals

- Generic. The only keywords are `if`, `elif`, `else` and `endif`. Each
  program gives the nodes their meaning.
- Small. There are nine kinds of lines, and the grammar has 34 rules.
- Easy to read without docs: words with spaces between them, conditions
  as in the C preprocessor, and expressions as in C, with `eq` and `ne`
  for text.
- One rule for values. Everything after the name is words. In a word,
  only `"` and `${` are special.
- Text only. arbo has no types: `1.10` stays `1.10`, and `no` stays
  `no`.
- Strict. A mistake in a name, a block, a condition or a lookup gives
  an error with `file:line`. For example, a condition without `${}`, a
  quote that does not end and an `if` without `endif` are errors.
- A lookup takes its value from the closest node with its name, or
  from the program. So a file can use its own values, one file serves
  every configuration, and a program can evaluate it again after a
  value changes.
- Long text, such as a help text, needs no escapes.
- A program can write what a person can write. It can make and change
  every file, with its conditions and comments, and the library writes
  the file in one form.
- One library in C99 that needs only bazo, the base library of ilaro.

arbo is not a programming language. It has no loops, no functions and
no types.

## Format

### Lines

A file is a list of lines. The first word or the first character of a
line tells what the line is:

| Line | Meaning |
|---|---|
| `name word ...` | a value line: the words are a value of the node `name` |
| `name {` | the start of a block: the names in it are under `name` |
| `}` | the end of a block |
| `if EXPR` | the start of a condition |
| `elif EXPR` | the next branch of a condition |
| `else` | the last branch of a condition |
| `endif` | the end of a condition |
| `\| text` | a line of text for the value line before it |
| `# text` | a comment |

- Spaces and tabs at the start of a line are skipped. Indentation has no
  meaning.
- An empty line has no meaning.
- A line never holds two statements, and there is no `;`. A block is
  never on one line.
- Only text lines give a value over several lines.
- A line ends with LF. A CR before the LF is removed, so files with CR
  LF line ends work.
- A file is UTF-8 text. arbo does not check this: a byte over 127 is a
  normal character in a word, in quotes, in a text line and in a
  comment.
- A UTF-8 byte order mark at the start of a file is skipped.
- A NUL byte is an error.

### Comments

A line whose first character is `#` is a comment. Spaces and tabs can
stand before the `#`. The comment runs to the end of the line.

```
# A comment.
program.edit {
	# A comment in a block.
	sources main.c
}
```

A comment is always a line of its own. After a name, `#` is a normal
character, so it does not start a comment:

```
# three words: `30`, `#` and `seconds`
timeout 30 # seconds
# one word: `#fff`
color #fff
# no block: the four words `{`, `#`, `the` and `editor`
program.edit { # the editor
```

After `}`, `else`, `endif` and an expression, nothing can follow on the
line. So a `#` there is an error:

```
# error: a comment cannot follow a condition
if ${debug} # for tests
```

- A comment has no meaning. The library keeps it, so a program can read
  a file, change it and write it with its comments.

### Names

A name is one or more levels with dots between them. Each level is one
step down in the tree.

```
# the node `version`
version 1.10
# `sources` under `edit` under `program`
program.edit.sources main.c
# a level can start with a digit
uart.0.baud 115200
```

- A level has ASCII letters, digits and `_`. It is not empty.
- A name has no quotes and no escapes.

```
# error: a level is empty
a..b 1
# error: a space, a tab or `{` follows a name
a.b=1
# error: `-` is not a character of a name
my-program.version 2
# error: a name has no quotes
"main.c".flags -O2
```

Text with other characters, such as a file name, is a value. The node
gets a name of its own:

```
file.main {
	path main.c
	flags -O2
}
```

`if`, `elif`, `else` and `endif` are keywords when they are the whole
first word of a line. So a line cannot have one of them alone as its
name. As one level of a longer name, they are normal levels:

```
# the node `x` under the node `if`
if.x 1
# the node `if` under the node `x`
x.if 1
# the node `ifx`
ifx 1
```

- `if(${A})` is a condition.
- `elseif` and `elsif` are reserved in the same place. A line that
  starts with one of them is an error, because the keyword is `elif`.

### Values

A value line is a name and the words after it. Spaces and tabs separate
the words. Everything after the name, up to the end of the line, is
words.

```
# a value with two words
sources main.c buffer.c
# a second value of the same node
sources undo.c
# a value without words
debug
```

In a word, only two things are special: `"` starts a string in quotes,
see [Quotes and escapes](#quotes-and-escapes), and `${` starts a
lookup, see [Lookups](#lookups). Every other character is text:

```
# one word: `*.{c,h}`
files *.{c,h}
# one word: `C:\Users\me`
path C:\Users\me
# one word: `it's`
note it's
# two words: `5$` and `#1`
cost 5$ #1
```

One line with a name is not a value line: `name {` starts a block, see
[Blocks](#blocks).

A word is always text. arbo has no types, and a word is never the value
of a name:

```
# the text `1.10`, not the number 1.1
version 1.10
# the text `no`, not false
answer no
# the text `010`, not the number 8
mode 010
# the text `FLAGS`
flags FLAGS
```

Only `${name}` refers to a value.

### Quotes and escapes

Quotes keep spaces and tabs in a word. They do not change the word:
`linux` and `"linux"` are the same word.

```
# the word `linux`
os linux
# the same word
os "linux"
# one word with spaces
summary "A small text editor"
# one empty word
empty ""
# one word: `-DNAME=a b`
flags -DNAME="a b"
```

In quotes, `\` takes the next character as it is. Before `n`, `r` and
`t` it gives a newline, a carriage return and a tab.

```
# the words `sh`, `-c` and `echo "hello"`
run sh -c "echo \"hello\""
# the word `C:\Program Files`
path "C:\\Program Files"
# a tab and a newline in one word
sep "a\tb\n"
# no lookup: the word `${dir}`
text "\${dir}"
```

Outside quotes, `\` is a normal character:

```
# two words: `a\` and `b`
label a\ b
# one word of two characters: `\` and `n`
sep \n
```

These lines are errors:

```
# error: the quote does not end
summary "A small editor
# error: `\U` is not an escape
path "C:\Users"
# error: `\` is no escape outside quotes, so the quote does not end
say \"hello
```

- In quotes, `\` before another letter or a digit is an error. These
  are kept for later.
- A quote ends on the same line. For text over several lines, use
  [text lines](#text-lines) or `\n`.
- Quotes can be in the middle of a word, and they are removed.
- arbo has only one kind of quotes. `'` is a normal character, so
  `-DX='a b'` is two words: `-DX='a` and `b'`. Write `-DX="a b"`.
- A word with `"` needs quotes: `"\""` is the word `"`.

### Lookups

`${name}` is the value of `name`. It is the only way to refer to a
value.

```
flags -Wall -g
dir src
# the two words of the value: `-Wall` and `-g`
all ${flags}
# one word: `-Wall -g`
one "${flags}"
# one word: `-Isrc/include`
inc -I${dir}/include
# no lookup: the words `5$` and `$dir`
cost 5$ $dir
```

- A word that is only `${name}`, outside quotes, gives all the words of
  the value. A value with no words gives no word.
- In quotes or in a longer word, the words of the value are joined with
  one space.
- The value is used as it is. Quotes, `\` and `${` in it are not read
  again.
- Only `${` starts a lookup. A `$` before another character is a normal
  character. For the text `${`, write `"\${"`.
- The name in `${}` is written as the name of a line: levels with dots
  between them, as `${program.edit.sources}`.
- Lookups work in the words of value lines and in expressions. Names and
  text lines have no lookups.
- An empty value is not an error. It is a value with no words or with
  one empty word, as the value lines `x` and `x ""` give. In quotes, in
  a longer word and in an expression, both are the empty text.

The value comes from the tree or from the program:

- arbo searches the tree for the closest node `name`: in the block of
  the line, and then in the blocks around it. See
  [The search for a name](#the-search-for-a-name).
- A `.` or a `^` before the name sets where this search starts.
  `${.flags}` is the node `flags` of the root, and `${^flags}` is the
  closest `flags` above the block of the line.
- A program can give values of its own, as it gives `os` in the first
  example. See [The lookup](#the-lookup).
- A name without a value is an error.

```
# error: `${` without `}`
inc -I${dir
# error: a space in `${}`
inc -I${my dir}
# error: `^` stands only before the name
inc ${flags^}
```

### Text lines

A value line with no words can be followed by text lines. A text line
starts with `|`. The text lines give the value one word: the lines,
joined with newlines.

```
help
	| Edits text files.
	| Press F1 for the list of keys.
	|
	| A "quote", a \, a # and ${name} are normal text here.
```

The node `help` gets one word of four lines. The third line is empty.

- The text after `|` is kept as it is written: no escapes and no
  lookups. One space right after `|` is removed.
- A line with only `|` is an empty line of the text.
- There is no newline after the last line.
- Text lines follow the value line and each other directly. Any other
  line ends the text, also an empty line or a comment.
- The same word can be written in quotes, with `\n` for each newline:
  `help "Edits text files.\nPress F1 for the list of keys."`.

### Blocks

`name {` starts a block and `}` ends it. Every name in the block gets
`name.` in front. These two files give the same tree:

```
program.edit {
	sources main.c
}
```

```
program.edit.sources main.c
```

Blocks can be inside each other:

```
program {
	edit {
		sources main.c
	}
}
```

A line starts a block only when `{` is the last thing on it. When more
text follows, `{` is a word of a value line:

```
# a block
cc {
}
# no block: a value with the four words `{`, `flags`, `-g` and `}`
cc { flags -g }
# a value with the one word `{`
open "{"
```

- `}` is alone on its line.
- A block makes its node, also when the block is empty.

### Conditions

`if`, `elif`, `else` and `endif` choose the lines that count. They work
as `#if`, `#elif`, `#else` and `#endif` in C.

```
if ${os} eq "linux"
	console posix
elif ${os} eq "windows"
	console win
else
	console none
endif
```

With `linux` for `os`, the node `console` has one value, `posix`.

- Only the first branch whose expression is true counts. If no
  expression is true, the `else` branch counts, if there is one. The
  lines of the other branches are dropped.
- A branch can have any lines: value lines, blocks and conditions.
- A condition does not add a level to the names in it.
- An `if` and its `endif` are in the same block of the same file.
- The expression of `if` and `elif` runs to the end of its line.
  Nothing follows `else` and `endif` on their lines.
- `else if`, `elseif` and `elsif` are errors. Write `elif`.

### Expressions

Expressions use the syntax of C, with two more operators for text, `eq`
and `ne`. The operators, from the highest priority to the lowest:

| Operator | Meaning |
|---|---|
| `!` | not |
| `==` `!=` `<` `>` `<=` `>=` `eq` `ne` | compare: numbers, or text with `eq` and `ne` |
| `&&` | and |
| `\|\|` | or |

The eight comparison operators have the same priority. Parentheses
group. Spaces and tabs between the parts are optional.

| Expression | True when |
|---|---|
| `${debug}` | `debug` is a number that is not 0 |
| `!${debug}` | `debug` is 0 |
| `${jobs} >= 2` | `jobs` is 2 or more |
| `${size} == 0x10` | `size` is 16, as `16` or as `0x10` |
| `${os} eq "linux"` | `os` is the text `linux` |
| `${os} ne "linux" && ${jobs} > 1` | both sides are true |
| `(${a} \|\| ${b}) && ${c}` | `c` is true, and `a` or `b` too |

The operands are:

- `${name}`: the words of the value, joined with one space.
- A string in quotes, with the same escapes and lookups as in words:
  `"linux"`.
- An integer, decimal (`100`) or hexadecimal (`0x10`), with an optional
  `-` in front.

Rules:

- Text needs quotes. A word without quotes, such as `linux`, is an
  error. So a missing `${}` gives an error, as in `if os eq "linux"`,
  and missing quotes too, as in `if ${os} eq linux`.
- Every operand is text. A text is a number when it has the form of an
  integer above. Quotes do not change this: `"16" == 16` is true. A
  leading `0` does not mean octal, as it does in C: `010` is ten.
- The operator decides how the two sides are compared. The form of the
  values does not.
- `==`, `!=`, `<`, `>`, `<=` and `>=` compare numbers. Both sides must
  be numbers, and text is an error. `0x10 == 16` is true, and
  `${os} == "linux"` is an error.
- `eq` and `ne` compare text byte by byte. `"linux" eq "LINUX"` is
  false. When `size` is `16`, `${size} == 0x10` is true and
  `${size} eq 0x10` is false.
- The result of a comparison cannot be compared again without
  parentheses: `1 < ${x} < 10` is an error. Write
  `1 < ${x} && ${x} < 10`.
- `!` stands before a lookup, a string, a number, `(` or another `!`.
  `!${a} == 1` is an error, because it can mean `(!${a}) == 1`, as in
  C, or `!(${a} == 1)`. Write the parentheses.
- A value that is tested as true or false must be a number. This is the
  whole expression of `if` and `elif`, the operand of `!`, and both
  sides of `&&` and `||`. As in C, 0 is false and every other number is
  true. Text and the empty value are errors: when `os` is `linux`,
  `if ${os}` is an error. Write `if ${os} ne ""`.
- A bool is `1` or `0`. arbo does not know words such as `no` or
  `false`: they are text, so they are errors in a test. A program with
  such words converts them to `1` or `0` when arbo needs a number, see
  [The lookup](#the-lookup).
- `!`, the comparisons, `&&` and `||` give `1` or `0`.
- As in C, `&&` and `||` do not evaluate their right side when the left
  side decides the result.
- Numbers are 64-bit and signed. In a comparison of numbers and in a
  test, a number out of this range is an error.

## Meaning

### The tree

Parsing builds one tree from one or more files.

```
program.edit.sources main.c
program.edit {
	version 1.10
}
program.edit.sources buffer.c
```

This file gives one node `program.edit` with two children: `sources`,
which has two values, and `version`, which has one.

- Every name is a path from the root of the tree. A block adds its name
  in front of the names in it.
- Lines with the same path are the same node, also in different blocks
  and files.
- A node can have values and children: `log 1` and `log.level 3` give
  the node `log` a value and a child.
- A node keeps all its values in the order of the lines, each with its
  file name and line number. What two values of one node mean is up to
  the program. For example, a build tool can add up all `sources`
  values, and a config tool can take the last value of an option.
- The children of a node are in the order of their first line.

### Evaluation

A program reads arbo files in two steps.

1. **Parse.** arbo reads the files and builds the tree. It checks the
   syntax of every line, also in branches that are false later. It does
   not test conditions and does not look up names: every line keeps its
   conditions. The program can find every node in this tree, also a
   node that only a false branch names.
2. **Evaluate.** The program asks for the values of one node. For each
   value line of this node, arbo tests the conditions around the line.
   It keeps a line of a true branch and does the lookups in its words.
   It drops the other lines, without doing their lookups. The result is
   the kept values of the node, without conditions and lookups.

- arbo evaluates one node at a time, when the program asks for it. It
  tests only the conditions around the lines of this node.
- A program can ask for every node. Then the result is the whole tree
  without conditions and lookups. A node is in it when a kept line
  names it or a node under it.
- Evaluation does not change the parsed tree. A program can evaluate
  the same node again with other values.
- Parse reports only syntax errors. Evaluation reports the other errors,
  such as text next to `==`, a name without a value or a loop, and
  only in the lines it tests.
- An error in either step gives `file:line: message`.

### The search for a name

The value of `${name}` comes from a node of the tree. arbo looks for
the node `name` in the block of the line, then in the block around it,
and so on up to the root. The closest node gives the value:

```
flags -Wall
program {
	flags -O1
	edit {
		flags -O2
		# `cc -O2`: this block has a node `flags`
		run cc ${flags}
	}
	view {
		# `cc -O1`: the `flags` of the block around this one
		run cc ${flags}
	}
}
# `cc -Wall`
tool.run cc ${flags}
```

- The search starts at the node above the node of the line. In the
  block `edit`, the line `run` names the node `program.edit.run`, so
  the search starts at `program.edit`. arbo looks for `flags` under
  this node, then under `program`, and then under the root.
- A line with a path is the same as the line in its blocks. The line
  `program.edit.run cc ${flags}`, outside every block, gives `cc -O2`
  too.
- A name with dots is searched as a whole. For `${cc.path}` in the
  block `edit`, arbo looks for `program.edit.cc.path`, then for
  `program.cc.path`, and then for `cc.path`.
- The search goes only up. In the block `view`, `${flags}` does not
  find `program.edit.flags`.
- For a `${name}` in an expression, the search starts at the node of
  the block around the `if`, or at the root.
- When no node gives a value, the result is the error
  `unknown name 'flags'`.

Only a kept value line gives a value:

```
flags -O2
debug 0
program.edit {
	if ${debug}
		flags -g
	endif
	# `cc -O2`: the line `flags -g` is not kept
	run cc ${flags}
}
```

- The first node with a kept value line ends the search. The value is
  the words of all kept value lines of this node, in the order of the
  lines. With `debug 1`, the line `flags -g` is kept, and `run` is
  `cc -g`.
- A kept line without words gives a value with no words. With the line
  `flags` in the block, `run` is `cc`.
- A node without a kept value line gives no value, and the search goes
  on in the nodes above. This is a node whose value lines are all in
  false branches, and a node that has only nodes under it.

A `.` or a `^` before the name sets where the search starts:

| Lookup | Where arbo looks for `flags` |
|---|---|
| `${flags}` | Under the node above the line, then under each node above it |
| `${.flags}` | Only under the root: the name is a full path |
| `${^flags}` | As `${flags}`, but the search starts one node higher |
| `${^^flags}` | As `${flags}`, but the search starts two nodes higher |

```
flags -Wall
program {
	# `-Wall -O1`: the `flags` above this block, and one more word
	flags ${^flags} -O1
	edit {
		# `-Wall -O1 -g`
		flags ${^flags} -g
		# `-Wall`: the `flags` of the root
		warn ${.flags}
		# `-Wall -O1`: the full path of a node
		base ${.program.flags}
	}
}
```

- A value cannot use its own node. In the block `program`, the line
  `flags ${flags} -O1` is a loop, and a loop is an error: `${flags}`
  finds the node of the line itself. `${^flags}` starts above the
  block, so it gives the `flags` of the root.
- `^` can stand more than once, and a path can follow it:
  `${^^cc.path}`.
- No node is above the root. Outside every block, the line
  `run cc ${^flags}` is an error.

A name in the value of a node is searched from the place where this
value is written, not from the place of the lookup that needs it:

```
dir /usr
inc -I${dir}/include
program {
	dir /opt
	# `cc -I/usr/include`: `inc` uses the `dir` of the root
	run cc ${inc}
}
```

### The lookup

arbo gets the value of `${name}` in one of two ways:

- A program without values of its own gives arbo no lookup function.
  Then arbo searches the tree for each name, as
  [The search for a name](#the-search-for-a-name) describes.
- A program with a lookup function gets every `${name}`. arbo does not
  search the tree first: the function decides. It can know the value
  at once, as a build tool knows `os`. It can let arbo search the tree.
  Or the value depends on other nodes by a rule of the program, as in
  the config tool below.

arbo gives the function the name and a context. The context tells:

- Which names are looked up now, in the order of the requests, and
  where each `${name}` is written: `file:line`.
- The node where the search for the name starts. A `.` and a `^`
  before the name only move this node, so the function gets the name
  without them.
- How the value is used: as a number or as text. arbo needs a number
  when `${name}` is tested as true or false, and when it is one side of
  `==`, `!=`, `<`, `>`, `<=` or `>=`. In all other places the value is
  text: in words, in strings in quotes, and on the sides of `eq` and
  `ne`. So a program can give `1` for a bool in `if ${debug}`, and
  `yes` in a word.

A function whose value depends on other values of the tree asks arbo,
and it passes the context on:

- It asks for the values of a node. arbo evaluates the node, and looks
  up each `${name}` that it meets.
- It asks for the value of another name.
- It asks for the search in the tree.

arbo adds a name to the context before it looks the name up. When the
context already has the same name with the same start node, its value
needs itself. This is a loop. arbo reports it as an error, with the
names in the context. The start node is part of the rule: `${flags}` in
two blocks is two lookups, and each can find another node.

A program that needs the value of a name for itself asks arbo in the
same way, with the node where the search starts. Then arbo starts a
new context.

### Example: a config tool

A config tool keeps its options in arbo files. arbo does not know the
names `default` and `force` in the examples below. The tool gives them
their meaning. Its lookup function has the rule for the value of an
option, so it does not use the search in the tree.

```
log {
	default 1
}
color {
	if ${log}
		default 1
	endif
}
format {
	if ${color}
		default ansi
	else
		default plain
	endif
}
```

No option has a value from the user, and the tool needs `format`:

1. The tool asks arbo for the value of `format`. arbo starts a context
   with `format` and asks the tool for `format`.
2. The tool asks arbo for the values of `format.default`.
3. arbo tests `if ${color}`. It adds `color` to the context and asks
   the tool for `color`.
4. The tool asks arbo for the values of `color.default`.
5. arbo tests `if ${log}`. It adds `log` to the context and asks the
   tool for `log`.
6. The tool asks arbo for the values of `log.default`. No condition is
   around the line, so the result is `1`, and `log` is `1`.
7. `if ${log}` is true. `color.default` gives `1`, so `color` is `1`.
8. `if ${color}` is true. `format.default` gives `ansi`, so `format` is
   `ansi`.

This file has a loop:

```
net {
	if ${tls}
		default 1
	endif
}
tls {
	if ${net}
		default 1
	endif
}
```

The value of `net` needs `tls`, and the value of `tls` needs `net`.
When the tool needs `net`, arbo tests `if ${tls}`, then `if ${net}`,
and then `if ${tls}` again. This `${tls}` is already in the context, so
arbo reports a loop: `loop: tls -> net -> tls`.

### Example: a forced value

An option can force the value of another option. The file writes the
forced value at the option that gets it:

```
debug {
	type bool
}
if ${debug}
	log.force 1
endif
```

- Lines with the same path are the same node, so any file can add a
  value to `log`.
- For the value of `log`, the tool first asks arbo for the values of
  `log.force`. arbo tests only the conditions around these lines. If a
  line is kept, `log` has its value. If not, `log` has the value from
  the user or its default.
- The line is outside the block of `debug`. In the block, it would name
  the node `debug.log.force`.
- The tool does not search all options for the ones that force `log`.
  The lines are at the node `log.force` already.
- The forced value is not the plain value `log 1`. In this tool, the
  plain value of an option is the value from the user. A forced value
  wins over it, so it has a name of its own.

## Library

### Build

Add the `libs` directory of ilaro to the include path. Compile every
`libs/arbo/*.c` file, and the files of bazo as `libs/bazo/README.md`
says:

```sh
cc -std=c99 -Ilibs -o prog prog.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
```

### Items and nodes

`struct arbo` is the tree of one or more files. The items are its data:
they hold the lines of the files. The nodes are an index of the items:
a node points to the value lines and to the blocks that name it.
Nothing is copied or converted. The structs are public, so a program
reads both directly.

```
# Build tools.
cc {
	flags -O2
}
if ${debug}
	cc.flags -g
endif
```

The items are the lines, as they are written. A file, a block and a
branch hold the items that are in them:

```text
file        tools.arbo
  comment     Build tools.
  block       cc
    value       flags -O2
  if
    branch      ${debug}
      value       cc.flags -g
```

The nodes are what the lines mean. Lines with the same path are at the
same node. A node has no data of its own, only pointers to items:

```text
(root)
  cc          blocks: the item `cc {`
    flags     values: the items `flags -O2` and `cc.flags -g`
```

Here the second item in `values` of `cc.flags` and the first item of
the branch are the same item, and its `node` is `cc.flags`.

- `arbo_write()` reads only the items.
- `arbo_find()` reads only the nodes.
- `arbo_eval()` starts at a node. For each item in `node->values`, it
  goes up through `item->parent` and tests the branches on the way.
- Every change is a change of items. arbo updates the nodes in the same
  call. No function changes a node. To change the lines of a node, take
  the items from `node->values` and change them, see [Lists](#lists).

An item is a `struct arbo_item`. Its `kind` tells what it is:

| `kind` | The item | Its `items` |
|---|---|---|
| `ARBO_FILE` | a file | the lines of the file |
| `ARBO_VALUE` | a value line, with its text lines | none |
| `ARBO_BLOCK` | a block, from `name {` to `}` | the lines in the block |
| `ARBO_IF` | an `if` statement, from `if` to `endif` | its branches |
| `ARBO_BRANCH` | an `if`, `elif` or `else` line | the lines after it |
| `ARBO_COMMENT` | a comment line | none |
| `ARBO_BLANK` | an empty line, or a row of them | none |

| Field | Contents |
|---|---|
| `t.files`, `t.nr_files` | The list of the files, in the order they were added |
| `t.root` | The root node, with an empty name |
| `item->parent` | The item that holds this one, or NULL in a file |
| `item->items`, `item->nr_items` | The list of the items in it, in the order of the lines |
| `item->file` | The file of the item; `item->file->name` is its name |
| `item->lineno` | The number of the line, or 0 in an item that a program added |
| `item->name` | The name of a value or a block, as it is written |
| `item->node` | The node that a value or a block names |
| `item->block` | The node of the block around the item, or the root |
| `item->words`, `item->nr_words` | The words of a value, followed by NULL |
| `item->is_text` | 1 when the word of a value is written as text lines |
| `item->expr` | The expression of an `if` or `elif` branch, or NULL in `else` |
| `item->comment` | The text of a comment line |
| `node->name` | The last level of the path, here `flags` |
| `node->parent` | The node above, or NULL in the root |
| `node->children`, `node->nr_children` | The list of the nodes below, in the order of their first line |
| `node->values`, `node->nr_values` | The list of the value lines of the node, in the order of the files and lines |
| `node->blocks`, `node->nr_blocks` | The list of the blocks of the node, in the same order |

- A program reads these fields. It changes them only with the functions
  of arbo.
- `arbo_find()` finds a node by its path, as
  `arbo_find(t.root, "cc.flags")`. The path is written as in a file.
  `arbo_child()` takes one level, as `arbo_child(node, "flags")`. Both
  return NULL when there is no such node, and both take NULL as the
  node to search from.
- `arbo_path()` writes the path of a node, as it is written in a file:
  `cc.flags`. `arbo_find()` takes this path.
- Parsing makes the node of every name, also of a name that only a
  false branch has. So a program can find every node before any
  evaluation.
- A value line is not a value yet. A line in a branch counts only when
  an evaluation keeps it. `words` is NULL when a word of the line has a
  lookup: then only an evaluation gives the words.
- The nodes always fit the items, also after a change: they are the
  nodes that a parse of the written files gives. A node appears with
  the first line that names it, and it goes away with the last one.
- An item and a node stay at their addresses until they are removed.
- A tree with files must stay at its address too, because the files
  point to `t.files`. So do not copy a `struct arbo`: pass a pointer to
  it.
- A tree without files has a root without children and holds no
  memory, also after a failed parse. The first file gives the tree a
  root of its own, so read `t.root` again after it.

### Lists

The files of a tree, the items in an item, and the values, the blocks
and the children of a node are linked lists. Each is a
`struct bazo_list` of [bazo list](../bazo/list/README.md). The links
are in the items and in the nodes, so a list needs no memory of its
own. Each list has a loop and a count:

| List | Loop | Count |
|---|---|---|
| `t.files` | `ARBO_FOR_EACH_FILE(file, &t)` | `t.nr_files` |
| `parent->items` | `ARBO_FOR_EACH_ITEM(item, parent)` | `parent->nr_items` |
| `node->values` | `ARBO_FOR_EACH_VALUE(item, node)` | `node->nr_values` |
| `node->blocks` | `ARBO_FOR_EACH_BLOCK(item, node)` | `node->nr_blocks` |
| `node->children` | `ARBO_FOR_EACH_CHILD(child, node)` | `node->nr_children` |

This function gives new words to every value line of a node:

```c
static int set_all(const struct arbo_node *node,
		   const char *const *words, size_t nr)
{
	struct arbo_item *line;
	int err = 0;

	ARBO_FOR_EACH_VALUE(line, node) {
		err = arbo_set_words(line, words, nr);
		if (err)
			break;
	}
	return err;
}
```

These functions give one item. Each returns NULL when there is no such
item:

| Function | Gives |
|---|---|
| `arbo_first_file(&t)`, `arbo_last_file(&t)` | The first and the last file of a tree |
| `arbo_first(parent)`, `arbo_last(parent)` | The first and the last item in a file, a block, a branch or an `if` |
| `arbo_next(item)`, `arbo_prev(item)` | The item after and the item before an item, in the same parent |

- A new file goes to the end of `t.files`. So after a parse or
  `arbo_add_file()`, `arbo_last_file(&t)` is the new file.
- `arbo_next(item)` is the place after an item:
  `arbo_add_blank(item->parent, arbo_next(item), NULL)` adds an empty
  line after `item`.
- The body of a loop must not remove or move the item of its round.
  The body of `ARBO_FOR_EACH_CHILD()` must not add, remove or move any
  item, because this can remove or move a node.
- A loop that removes items reads the next item first. This code
  removes the comment lines of a block:

  ```c
  struct arbo_item *item;
  struct arbo_item *next;
  int err = 0;

  for (item = arbo_first(block); item && !err; item = next) {
  	next = arbo_next(item);
  	if (item->kind == ARBO_COMMENT)
  		err = arbo_remove(&t, item);
  }
  ```

- `arbo_next()` and `arbo_prev()` are not for a file. Use
  `ARBO_FOR_EACH_FILE()` for the files.
- Every other step is a macro of bazo list, with the type and the link
  of the entries. The files and the items in an item are linked by
  `link`. The values and the blocks of a node are linked by
  `node_link`. The children of a node are `struct arbo_node`, linked by
  `link`:

  ```c
  /* The first block of a node, or NULL. */
  block = BAZO_LIST_FIRST_ENTRY(&node->blocks, struct arbo_item,
  				node_link);
  ```

- A program only reads the lists. A call of `bazo_list_add()` or
  `bazo_list_del()` on one of them breaks the tree.

### Read

| Function | Reads |
|---|---|
| `arbo_parse()` | A file from text in memory |
| `arbo_parse_file()` | A file from the disk |
| `arbo_parse_items()` | Lines of text, into a place of a file, see [Change](#change) |

- Each call of `arbo_parse()` and `arbo_parse_file()` adds one file to
  the tree: a new item at the end of `t.files`, which
  `arbo_last_file()` gives. The nodes of all files are in one tree.
- A failed parse leaves the tree as it was.

### Evaluate

| Function | Result |
|---|---|
| `arbo_eval()` | All kept values of one node |
| `arbo_eval_one()` | The value of a node that can have only one |
| `arbo_eval_tree()` | A second tree with all kept lines |

- A value is the words of one kept line. A node can have many values,
  for example one for each `sources` line. What they mean together is
  up to the program. `arbo_eval()` gives them in the order of the
  lines, each with its item: `vals.v[i].item->lineno` is its line.
- In `arbo_eval_one()`, two kept lines are an error. It fits a node
  such as the `default` of a config option.
- arbo tests only what the asked lines need. For a line, it tests the
  `if` statements around it, from the outer one to the inner one, and
  stops at the first one that drops the line. In an `if`, it tests the
  branches before the one of the line, and stops at the first true
  one. It does the lookups only in the words of a kept line.
- In one call, an `if` is tested once, also when many lines are in it.
- The node argument can be NULL. Then the result has no values. So
  `arbo_eval(arbo_find(...), ...)` needs no check between the calls.
- `arbo_eval()` and `arbo_eval_one()` add their result at the end of
  `out` and `words`.
- The context tells how a lookup gets its value. A context without a
  lookup function, `ARBO_CTX_INIT(NULL, NULL, &msg)`, searches the tree
  for every name.
- `arbo_eval_tree()` adds one file to the second tree for each file of
  the first one, with the kept value lines and blocks. The new files
  have no conditions, no lookups, no comments and no empty lines, and
  every value line has its `words`. The second tree does not need the
  first one: it has its own copies. `arbo_write()` gives its text. For
  the file at the top of this README and `linux` for `os`, the text is:

  ```
  program.edit {
  	version 1.10
  	summary "A small text editor"
  	package edit-1.10.tar.gz
  	sources main.c buffer.c
  	sources console_posix.c
  	flags -D_GNU_SOURCE
  	help
  		| Edits text files.
  		| Press F1 for the list of keys.
  }
  ```

### The lookup function

For each `${name}`, arbo calls the lookup function of the context. The
function adds the words of the value at the end of `value`. `lookup()`
in [Use](#use) knows one name, and it lets arbo search the tree for the
other names. The function of a config tool gives every value by its own
rule:

```c
/* The value of an option: its `force` value, or its `default` value. */
static int option(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	const struct arbo *t = data;
	const struct arbo_node *opt = arbo_child(t->root, name);
	const struct arbo_item *line;
	int err;

	if (!opt)
		return arbo_error(ctx, "no option '%s'", name);
	err = arbo_eval_one(arbo_child(opt, "force"), ctx, value, &line);
	if (err || line)
		return err;
	return arbo_eval_one(arbo_child(opt, "default"), ctx, value, NULL);
}
```

The context that the function gets tells:

| Field | Contents |
|---|---|
| `ctx->name` | The name that is looked up, without `.` and `^` |
| `ctx->use` | `ARBO_NUMBER` or `ARBO_TEXT` |
| `ctx->from` | The node where the search for the name starts |
| `ctx->file` | The name of the file where `${name}` is written |
| `ctx->lineno` | The line where `${name}` is written |
| `ctx->up` | The context of the lookup that waits for this value |
| `ctx->depth` | Number of lookups in the context |

- The function passes its context to every arbo function that it
  calls. Then arbo knows which lookups wait for this one.
- `ctx->use` tells how arbo uses the value, see
  [The lookup](#the-lookup). In a string in quotes, the use is always
  `ARBO_TEXT`.
- `ctx->from` is the node above the node of the line. For a `${name}`
  in an expression, it is the node of the block around the `if`, or
  the root. A `.` before the name makes it the root, and each `^`
  moves it one node up. Above the root, it is NULL.
- `arbo_lookup_default()` is the search in the tree. It looks for the
  name under `ctx->from`, and then under each node above it. It
  returns `ARBO_ENOENT` when no node gives a value, so the function can
  return its result as it is.
- A function with another search uses `ctx->from` itself, for example
  with `arbo_find(ctx->from, name)` and `arbo_eval()`.
- `ctx->up` leads from a lookup to all the lookups that wait for it,
  and at the end to the context of the program, which has no name.
- `arbo_lookup()` asks for the value of a name, as `${name}` does. A
  program uses it for the first name that it needs, and a lookup
  function uses it for a name that its value depends on. It takes the
  node where the search starts, such as `t.root`, and the name can
  start with `.` or `^`. For such a request, `file` of the new context
  is NULL.
- A context without a lookup function searches the tree for every
  name.
- arbo keeps no values. It looks a name up each time it meets
  `${name}`.

### Loops

A lookup is a loop when its value needs itself. arbo finds it in the
context: one of the lookups that wait has the same name and the same
start node, and was asked with the same `lookup` and the same `data`.
Then the result is `ARBO_EDATA`, with the names in the message:

```text
options.arbo:2: loop: tls -> net -> tls
```

- `data` is part of the rule, because a lookup function can evaluate a
  node again with other values. It passes on a copy of its context with
  another `data`:

  ```c
  struct arbo_ctx other = *ctx;

  other.data = scope;
  err = arbo_eval(node, &other, &vals);
  ```

- A loop is found only in the lines that an evaluation tests. A loop
  in a false branch gives no error.
- At most `ARBO_MAX_LOOKUPS` (100) lookups can wait for each other.
  More is an error. So a loop that the rule above does not find ends
  too.

### Change

A program can do with functions what a person does in an editor. This
code makes a file from nothing:

```c
static const char *const src[] = { "main.c", "buffer.c" };
static const char *const win[] = { "console_win.c" };
static const char *const posix[] = { "console_posix.c" };
struct arbo t = ARBO_INIT(t);
struct arbo_item *file;
struct arbo_item *block;
struct arbo_item *branch;
int err;

if ((err = arbo_add_file(&t, "project.arbo", &file)) ||
    (err = arbo_add_comment(file, NULL, "The text editor.", NULL)) ||
    (err = arbo_add_block(file, NULL, "program.edit", &block)) ||
    (err = arbo_add_value(block, NULL, "sources", src, 2, NULL)) ||
    (err = arbo_add_if(block, NULL, "${os} eq \"windows\"", &branch)) ||
    (err = arbo_add_value(branch, NULL, "sources", win, 1, NULL)) ||
    (err = arbo_add_else(branch, &branch)) ||
    (err = arbo_add_value(branch, NULL, "sources", posix, 1, NULL)) ||
    (err = arbo_add_text(block, NULL, "help",
			 "Edits text files.\nPress F1 for the list of keys.",
			 NULL)) ||
    (err = arbo_write_file(file, "project.arbo")))
	bazo_die("project.arbo: %s", arbo_strerror(err));
```

It writes this file:

```
# The text editor.
program.edit {
	sources main.c buffer.c
	if ${os} eq "windows"
		sources console_win.c
	else
		sources console_posix.c
	endif
	help
		| Edits text files.
		| Press F1 for the list of keys.
}
```

| Function | What it does |
|---|---|
| `arbo_add_file()` | Adds a file without lines to a tree |
| `arbo_add_value()` | Adds a value line `name word ...` |
| `arbo_add_text()` | Adds a value line with text lines |
| `arbo_add_block()` | Adds a block `name {` ... `}` without lines |
| `arbo_add_if()` | Adds an `if` statement, and gives its `if` branch |
| `arbo_add_elif()` | Adds an `elif` branch to an `if` statement |
| `arbo_add_else()` | Adds the `else` branch to an `if` statement |
| `arbo_add_comment()` | Adds a comment line |
| `arbo_add_blank()` | Adds an empty line |
| `arbo_parse_items()` | Adds the lines of arbo text |
| `arbo_set_words()` | Changes the words of a value line |
| `arbo_set_expr()` | Changes the expression of an `if` or `elif` branch |
| `arbo_set_comment()` | Changes the text of a comment line |
| `arbo_move()` | Moves an item to another place |
| `arbo_remove()` | Removes an item, with the items in it |

The place of a new item is `parent` and `before`:

- `parent` is the file, the block or the branch that gets the item.
- `before` is an item of `parent`: the new item goes before it. With
  NULL, the new item goes to the end of `parent`.

The arguments are written as in a file:

- A name is `"sources"` or `"program.edit.sources"`. In a block, the
  name of the block comes before it, as in a file. A name that is only
  a keyword, such as `"if"`, is not valid.
- An expression is the text after `if`: `"${os} eq \"linux\""`.
  `arbo_quote()` writes any text as a string in quotes for it.
- A word is plain text, with any characters. arbo writes the quotes and
  the escapes that the word needs. So `"${x}"` is the text `${x}`, not
  a lookup.
- `arbo_parse_items()` takes whole lines of arbo text. It adds
  everything that a file can have, also a word with a lookup:

  ```c
  static const char line[] = "flags -I${dir}/include\n";

  err = arbo_parse_items(block, NULL, line, strlen(line), &msg);
  ```

Conditions:

- `arbo_add_if()` gives the `if` branch. A branch takes lines as a
  block does. `arbo_add_elif()` and `arbo_add_else()` take the `if`
  statement or one of its branches, and give the new branch.
- `arbo_move()` moves an item with the items in it. Its lines keep
  their names and their nodes. So an item can move into a branch, out
  of a branch, to another place in its block and to another file. It
  cannot move into the block of another node or out of its block. This
  code puts a line that is in the tree under a new condition:

  ```c
  err = arbo_add_if(line->parent, line, "${os} eq \"linux\"", &branch);
  if (!err)
  	err = arbo_move(line, branch, NULL);
  ```

- A program does not need to group the lines of one condition. It can
  give each line its own `if`, and call
  [`arbo_simplify()`](#simplify) at the end.

Rules:

- On an error, the tree does not change.
- `ARBO_EINVAL` tells that an argument is not valid: a name or an
  expression with a syntax error, a `parent` that cannot hold items, or
  a `before` that is not in `parent`. There is no message.
- `arbo_remove()` frees the item and the items in it. A node that no
  line names anymore is freed too. The first branch of an `if`
  statement cannot be removed: remove the statement.
- A line that a program added has the `lineno` 0. Its place in a
  message is the file name alone: `project.arbo: unknown name 'x'`.
- No function changes the name of an item. Remove the item and add a
  new one.
- To copy lines, or to move them into a block or out of a block, use
  the text: `arbo_write()` gives the text of an item, and
  `arbo_parse_items()` adds it at the new place. There the names start
  from the new block.

### Write

`arbo_write()` adds the text of a file, or of one item, to a buffer.
`arbo_write_file()` writes a file of the tree to the disk. This code
reads a file and writes it in the form of arbo:

```c
err = arbo_parse_file(&t, path, &msg);
if (!err)
	err = arbo_write_file(arbo_first_file(&t), path);
```

Before:

```
   # settings
program.edit{
      #the core
      sources   "main.c"   buffer.c


   flags -DNAME="a b" "\#1" ""
   if(${os}eq"linux")&&!${cross}
 # math
 libs   m
   endif

}
```

After:

```
# settings
program.edit {
	#the core
	sources "main.c" buffer.c

	flags "-DNAME=a b" "#1" ""
	if (${os} eq "linux") && !${cross}
		# math
		libs m
	endif
}
```

The written text has one form:

- One tab for each block and each branch around a line. Text lines are
  one tab deeper than their value line.
- One space between the words.
- A word has quotes when it needs them, or when it had quotes in the
  file. The quotes are around the whole word. A word needs quotes when
  it is empty, or when it has a space, a tab, a line end, `"` or the
  text `${`. A value with the one word `{` needs them too.
- A value with one word that has a newline is written as text lines.
  Text lines stay text lines.
- In an expression, one space is on each side of a comparison, `&&`
  and `||`, and no space is after `!`, after `(` and before `)`. The
  operands are written as they are in the file.
- At most one empty line in a row, and no empty line at the start or at
  the end of a file, a block or a branch.
- LF line ends, also after the last line. No byte order mark.

What a file tells is kept: the names, the words, the lookups, the text
lines, the conditions, the comments, and the order of the lines. These
are not kept, because they tell nothing: the spaces and tabs between
the parts of a line and at its end, a second empty line in a row, CR LF
line ends, and escapes that a word does not need.

- A comment keeps its text, and whether a space is after its `#`: `#x`
  stays `#x`.
- The written form is stable: `arbo_parse()` of the written text gives
  the same nodes and values, and `arbo_write()` of that tree gives the
  same text.
- `arbo_write()` of one item gives its lines without the tabs of the
  blocks around it. A branch cannot be written alone.

### Simplify

`arbo_simplify()` joins the conditions and the blocks that say the same
thing. It is for a program that adds each line with its own condition.
The program calls it for a file, or for one item, before it writes the
file.

Before:

```
if ${os} eq "linux"
	sources a.c
endif
if ${os} eq "linux"
	if ${os} eq "linux"
		sources b.c
	endif
	flags -g
endif
program.edit {
	version 1.10
}
program.edit {
	summary "A small text editor"
}
```

After:

```
if ${os} eq "linux"
	sources a.c
	sources b.c
	flags -g
endif
program.edit {
	version 1.10
	summary "A small text editor"
}
```

It makes three changes, and it repeats them until none is left:

1. Two `if` statements in a row with the same expressions become one.
   Statements with `elif` and `else` are joined too, when all their
   branches have the same expressions.
2. An `if` statement without `elif` and `else` goes away when it is in
   a branch with the same expression. Its lines stay.
3. Two blocks in a row with the same name become one.

- An evaluation gives the same values in the same order, before and
  after, for every value of every name.
- When statements with `elif` or `else` are joined, lines of different
  branches change places in the file. `node->values` and
  `node->children` follow the new order of the lines.
- Two expressions are the same when their written text is the same:
  `${a}==1` and `${a} == 1` are, `${a} == 1` and `1 == ${a}` are not.
- Two items are in a row when no line is between them, also no comment
  and no empty line.
- A block between the two `if` statements stops change 2, because a
  name can have another value in each block.
- arbo assumes that an expression has the same value at every line of
  one block. This holds for the search in the tree. It holds for a
  lookup function when its value depends only on the name and on the
  node where the search starts.
- An `if` statement or a block that goes away is freed. The other
  items and all nodes stay at their addresses.
- The call needs no memory. So it cannot fail, and it returns nothing.

### Errors

- A function returns 0 or a negative `ARBO_E*` code. `arbo_strerror()`
  gives the text of a code.
- `ARBO_EDATA` means an error in the files or in their values. Then the
  function adds one message at the end of a buffer:
  `file:line: message`, without a line end. The buffer is the `msg`
  argument of a parse, and `msg` of the context in an evaluation. It
  can be NULL: then there is only the code.

  ```text
  project.arbo:14: '(' without ')'
  project.arbo:20: ${os} is 'linux', which is not a number
  ```

- `ARBO_EDATA` is the only code that bazo does not have. Every other
  code has the name and the value of a bazo code: `ARBO_ENOMEM` is
  `BAZO_ENOMEM`, and so on. So arbo passes on the code of a bazo
  function as it is, and a lookup function can do the same, as
  `lookup()` in `Use` does with `bazo_svec_push()`.
- Only the first error is reported.
- A parse reports syntax errors. An evaluation reports the other
  errors, and only in the lines that it tests: text where a number is
  needed, a number that does not fit in 64 bits, a name without a
  value, a loop, and a second value in `arbo_eval_one()`.
- On an error, nothing changes: a failed parse and a failed change
  leave the tree as it was, and a failed evaluation or `arbo_write()`
  leaves its output as it was.
- The lookup function returns `ARBO_ENOENT` for a name that it does not
  know. arbo makes the error `unknown name 'X'` from it, with the name
  as it is written. The search in the tree gives the same error when
  no node gives a value. For an error of its own, the function calls
  `arbo_error()` and returns its result. Every other code goes to the
  caller of the evaluation as it is.
- `arbo_parse_file()` and `arbo_write_file()` return the code of the
  file error when the file cannot be read or written, for example
  `ARBO_ENOENT`. They write no message then.
- Every function that returns a code can return `ARBO_ENOMEM`, but not
  `arbo_move()` and `arbo_remove()`: they need no memory.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).

### Limits

- At most `ARBO_MAX_DEPTH` (64) `if` statements can be inside each
  other. The same limit holds for `(` and `!` in one expression.
- Blocks and the levels of a name have no limit.
- A file, a block or a branch holds at most 2,000,000,000 items.
- A lookup runs on the C stack of the evaluation that needs it, with
  and without a lookup function. `ARBO_MAX_LOOKUPS` limits this depth.
  100 lookups that wait for each other need about 200 KB of stack.
  With 64 nested `(` around each of them, they need up to 2 MB.
- The time of an evaluation has no limit. arbo keeps no lookup values,
  so it evaluates a node again for each lookup. When each name uses
  the name before it twice, the work doubles with each name: a chain
  of 20 such names needs about 2,000,000 lookups. A program that
  evaluates files from an unknown source needs a time limit of its
  own.
- `arbo_write_file()` writes into the file itself. When the write
  fails, the file can have only a part of the text.
- Not in this version: a function that changes the name of an item or
  moves an item into another block, a message for `ARBO_EINVAL`, a
  cache of lookup values, a check for loops in all branches, and the
  parts under [Not decided yet](#not-decided-yet).

### Speed

The lists of a tree are linked lists, and a node finds a child by its
name in a hash table. The time of a call grows only with what the call
works on:

| Call | Its time grows with |
|---|---|
| `arbo_parse()`, `arbo_write()`, `arbo_simplify()` | the size of the text |
| `arbo_find()` | the length of the path |
| `arbo_eval()` | the lines of the node, and the branches around each line |
| A lookup that searches the tree | the nodes above the line, and the lines of the node that it finds |
| `arbo_set_words()`, `arbo_set_comment()`, `arbo_set_expr()` | the length of the new text |
| `arbo_add_*()` | the length of the new line |
| `arbo_move()`, `arbo_remove()` | the number of items in the item |

A line is added, moved or removed in the same time at the start, in
the middle and at the end of a list. In a file with 1,000,000 lines,
one such call takes about one microsecond or less.

One case is slower. `node->values` is in the order of the lines, so a
new value line needs its place among the lines of its node:

- A line that is after all lines of its node, or before all of them,
  has its place at once. This is the case for a program that writes a
  file from the start to the end.
- For another line, arbo searches for the nearest line of the same
  node. It goes back from the new line, forth from the new line, and
  back from the last line of the node, one step each in turn. The
  search ends when one of the three finds the place. Lines of one node
  are most often near each other, so the search is short.
- The search is long only when the node has many lines and all of them
  are far from the new line. For example, a file has 1,000,000 lines,
  and a node has the first 333,000 and the last 333,000 of them. A new
  line of this node in the middle of the file needs 166,000 rounds,
  which take some milliseconds.

The same holds for a new block among the blocks of its node, and for a
new node among the children of its parent.

Each item has a number that grows along its list. With these numbers,
arbo knows which of two items is first without a walk over the list. A
new item gets a number between the numbers of its neighbors. When no
number is free there, some items around the place get new numbers.
This costs little: when a program adds 1,000,000 lines at one place in
the middle of a list, 16 items get a new number for each added line.

### Threads

An evaluation and `arbo_write()` do not change the tree. So threads can
evaluate and write the same tree at the same time, each with its own
context and output. A parse, the functions of [Change](#change) and
`arbo_simplify()` change the tree.

### Files

| File | Contents |
|---|---|
| `tree.c` | Items, nodes, `arbo_find()`, `arbo_path()` |
| `parse.c` | `arbo_parse()`, `arbo_parse_items()` |
| `eval.c` | The evaluation and the lookups |
| `edit.c` | The functions that add, change, move and remove items |
| `write.c` | `arbo_write()`, `arbo_quote()` |
| `simplify.c` | `arbo_simplify()` |
| `file.c` | `arbo_parse_file()` and `arbo_write_file()`, the only code that needs io |
| `error.c` | `arbo_strerror()` |
| `internal.h` | The structs and functions that only arbo uses; not part of the API |

The unit tests are in `t/arbo.c`. The rules for the code are in
[docs/coding.md](../../docs/coding.md).

## Grammar

The grammar uses the notation of the XML 1.0 specification, section 6.
`?` is optional, `*` is zero or more, `+` is one or more, `|` is a
choice, and `A - B` is A but not B. `[...]` is one byte from the set,
and `[^...]` one byte that is not in the set. `#x9` is the tab byte,
`#x20` the space and `#x0` the NUL byte.

### Grammar of a line

One line, without its line end:

```text
line       ::= S* (statement S* | comment | text)?
statement  ::= value | block | end | if | elif | else | endif

value      ::= first (S+ word)*
block      ::= first S* '{'
end        ::= '}'
if         ::= 'if' expr
elif       ::= 'elif' expr
else       ::= 'else'
endif      ::= 'endif'
first      ::= name - (keyword | reserved)
keyword    ::= 'if' | 'elif' | 'else' | 'endif'
reserved   ::= 'elseif' | 'elsif'
text       ::= '|' [^#x0]*
comment    ::= '#' [^#x0]*

name       ::= level ('.' level)*
level      ::= [A-Za-z0-9_]+

word       ::= (wchar | lookup | string)+
wchar      ::= [^#x20#x9"#x0]
string     ::= '"' (qchar | escape | lookup)* '"'
qchar      ::= [^"\#x0]
escape     ::= '\' ([^A-Za-z0-9#x0] | 'n' | 'r' | 't')
lookup     ::= '${' ('.' | '^'+)? name '}'

S          ::= #x20 | #x9
```

- The first word of a line is the longest match of `name`. It is a
  keyword only when the whole match is `if`, `elif`, `else` or `endif`,
  and reserved only when the whole match is `elseif` or `elsif`. No
  statement starts with a reserved word, so such a line is an error.
- A line that matches `block` is a block, also when it matches `value`.
  So `name {` is never a value with the word `{`.
- In a `word` and in a `string`, `${` always starts a `lookup`. A `$`
  is a `wchar` or a `qchar` only when no `{` follows it.
- In a `lookup`, the `.` and the `^` before the name are not part of
  the name. They set where the search for the name starts.
- In `text`, one space right after `|` is not part of the text.

### Grammar of an expression

```text
expr       ::= S* or
or         ::= and (S* '||' S* and)*
and        ::= term (S* '&&' S* term)*
term       ::= not | compare
not        ::= '!' S* (not | primary)
compare    ::= primary (S* cmpop S* primary)?
cmpop      ::= '==' | '!=' | '<' | '>' | '<=' | '>=' | 'eq' | 'ne'
primary    ::= lookup | string | number | '(' expr S* ')'
number     ::= '-'? ('0' [xX] [0-9A-Fa-f]+ | [0-9]+)
```

The longest match wins: `<=` is one operator, and `0x10` is one number.

### Grammar of a file

A file is a list of items, and an item is made of lines. Here
`value-line` is a line with a `value`, `text-line` a line with a `text`,
and so on. `empty-line` is a line without a statement, a comment and a
text.

```text
file       ::= item*
item       ::= value-line text-line*
             | block-line item* end-line
             | if-line item* (elif-line item*)* (else-line item*)? endif-line
             | comment-line
             | empty-line
```

Text lines follow only a value line without words.

## Other formats

- JSON has no comments, and every name and every text needs quotes.
- In YAML, indentation is part of the data: a wrong indent gives
  another tree, not an error. A value also gets a type from how it
  looks: PyYAML 6.0.3 reads `no` and `off` as false, `010` as 8, and
  the version `1.10` as the number 1.1.
- TOML needs quotes around text, so `os = linux` is an error. A table
  cannot be declared twice in a file.
- None of them has conditions or lookups. Tools add their own language
  in strings and in names. For example, a GitHub Actions workflow in
  YAML has lines such as `if: github.event_name == 'push'`, and a Cargo
  manifest in TOML has tables such as
  `[target.'cfg(unix)'.dependencies]`.

## Not decided yet

- Reading another file from a file.
- Continuing a long line on the next line.

## API

See `arbo.h`:

- `enum arbo_error`
- `arbo_strerror()`
- `struct arbo`, `struct arbo_node`, `struct arbo_item`
- `enum arbo_kind`
- `ARBO_INIT()`
- `arbo_init()`
- `arbo_release()`
- `ARBO_FOR_EACH_FILE()`
- `ARBO_FOR_EACH_ITEM()`
- `ARBO_FOR_EACH_VALUE()`
- `ARBO_FOR_EACH_BLOCK()`
- `ARBO_FOR_EACH_CHILD()`
- `arbo_first_file()`
- `arbo_last_file()`
- `arbo_first()`
- `arbo_last()`
- `arbo_next()`
- `arbo_prev()`
- `arbo_parse()`
- `arbo_parse_file()`
- `arbo_parse_items()`
- `arbo_child()`
- `arbo_find()`
- `arbo_path()`
- `arbo_add_file()`
- `arbo_add_value()`
- `arbo_add_text()`
- `arbo_add_block()`
- `arbo_add_if()`
- `arbo_add_elif()`
- `arbo_add_else()`
- `arbo_add_comment()`
- `arbo_add_blank()`
- `arbo_set_words()`
- `arbo_set_expr()`
- `arbo_set_comment()`
- `arbo_move()`
- `arbo_remove()`
- `arbo_simplify()`
- `arbo_write()`
- `arbo_write_file()`
- `arbo_quote()`
- `struct arbo_ctx`, `enum arbo_use`, `arbo_lookup_fn`
- `ARBO_CTX_INIT()`
- `arbo_ctx_init()`
- `struct arbo_values`, `struct arbo_value`
- `ARBO_VALUES_INIT`
- `arbo_values_init()`
- `arbo_values_release()`
- `arbo_eval()`
- `arbo_eval_one()`
- `arbo_eval_tree()`
- `arbo_lookup()`
- `arbo_lookup_default()`
- `arbo_error()`
- `ARBO_MAX_DEPTH`, `ARBO_MAX_LOOKUPS`

## Uses

These modules of bazo:

- alloc
- compiler
- error
- io
- list
- sbuf
- smap
- svec
