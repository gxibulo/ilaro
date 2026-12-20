# arbo

The library for arbo files: the parser and the evaluation. An arbo file
is text that describes a tree of names and values, with conditions. The
format is in [arbo.md](arbo.md). The library reads the files into a
tree and gives the values of the nodes. It does not know what a name or
a value means: that is up to the program.

## Use

```c
#include "arbo/arbo.h"

/* Give the value of a name. Here only IDF_TARGET has a value. */
static int lookup(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	(void)ctx;
	if (strcmp(name, "IDF_TARGET"))
		return ARBO_ENOENT;
	return bazo_svec_push(value, data);
}

struct arbo t = ARBO_INIT;
struct bazo_sbuf msg = BAZO_SBUF_INIT;
struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, "esp32", &msg);
struct arbo_values vals = ARBO_VALUES_INIT;
const struct arbo_node *src;
size_t i;
int err;

err = arbo_parse_file(&t, "project.arbo", &msg);
if (!err) {
	src = arbo_find(t.root, "component.spi_flash.src");
	err = arbo_eval(src, &ctx, &vals);
}
if (err == ARBO_EDATA)
	bazo_die("%s", msg.buf);
if (err)
	bazo_die("project.arbo: %s", arbo_strerror(err));

/* Each kept `src` line is one value. */
for (i = 0; i < vals.nr; i++)
	use(vals.v[i].words.v, vals.v[i].words.nr);

arbo_values_release(&vals);
arbo_release(&t);
bazo_sbuf_release(&msg);
```

The work has two steps:

1. `arbo_parse()` or `arbo_parse_file()` adds a file to a tree. It
   checks the syntax of every line. It does not test conditions and
   does not look up names.
2. `arbo_eval()` gives the values of one node. It tests the conditions
   around the lines of this node and does the lookups in the lines that
   it keeps.

## Build

Add the `libs` directory of ilaro to the include path. Compile every
`libs/arbo/*.c` file, and the files of bazo as `libs/bazo/README.md`
says:

```sh
cc -std=c99 -Ilibs -o prog prog.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
```

## The tree

`struct arbo` is the tree of one or more files. Its structs are public,
so a program reads the tree directly.

```
component.spi_flash {
	if ${IDF_TARGET} eq "linux"
		src linux/flash_mmap.c
	else
		src esp_flash_api.c
	endif
}
```

This file gives the nodes `component`, `component.spi_flash` and
`component.spi_flash.src`. The node `src` has two value lines.

| Field | Contents |
|---|---|
| `t.root` | The root node, with an empty name |
| `t.lines` | All lines, in the order of parsing |
| `node->name` | The last level of the path, here `src` |
| `node->parent` | The node above, or NULL in the root |
| `node->children` | The nodes below, in the order of their first line |
| `node->values` | The value lines, in the order of parsing |
| `node->blocks` | The block lines `name {` |
| `line->file` | The name of the file |
| `line->lineno` | The number of the line in the file |
| `line->words` | The words of a value line, followed by NULL |
| `line->cond` | Not NULL when the line is inside an `if` |
| `line->block` | The node of the block around the line, or the root |

- `arbo_find()` finds a node by its path, as
  `arbo_find(t.root, "component.spi_flash.src")`. A level in the path
  has no quotes, so it cannot have a dot. `arbo_child()` takes one
  level with any characters, as `arbo_child(files, "main.c")`. Both
  return NULL when there is no such node, and both take NULL as the
  node to search from.
- `arbo_path()` writes the path of a node, as it is written in a file:
  `file."main.c".cflags`.
- Parsing makes the node of every name, also of a name that only a
  false branch has. So a program can find every node before any
  evaluation.
- A parsed line is not a value yet. A line with `cond` counts only when
  an evaluation keeps it. `words` is NULL when a word of the line has a
  lookup: then only an evaluation gives the words.
- A node stays at its address while the tree lives. The arrays
  `children`, `values`, `blocks` and `t.lines` can move when a file is
  parsed.
- An empty tree has a root without children and needs no memory. The
  first parse gives the tree a root of its own, so read `t.root` again
  after it.
- No function changes a line or a node after the parse.

## Evaluation

| Function | Result |
|---|---|
| `arbo_eval()` | All kept values of one node |
| `arbo_eval_one()` | The value of a node that can have only one |
| `arbo_eval_tree()` | A second tree with all kept lines |

- A value is the words of one kept line. A node can have many values,
  for example one for each `src` line. What they mean together is up
  to the program. `arbo_eval()` gives them in the order of the lines.
- In `arbo_eval_one()`, two kept lines are an error. It fits a node
  such as the `default` of a config option.
- arbo tests only what the asked lines need. For a line, it tests the
  `if` statements around it, from the outer one to the inner one, and
  stops at the first one that drops the line. In an `if`, it tests the
  branches before the one of the line, and stops at the first true
  one. It does the lookups only in the words of a kept line.
- In one call, an `if` is tested once, also when many lines are in it.
- An evaluation does not change the tree. A program can evaluate the
  same node again with other values.
- The node argument can be NULL. Then the result has no values. So
  `arbo_eval(arbo_find(...), ...)` needs no check between the calls.
- `arbo_eval()` and `arbo_eval_one()` add their result at the end of
  `out` and `words`.
- The second tree of `arbo_eval_tree()` has the same structs as the
  first one. Every value line in it has its `words` and no `cond`. A
  node is in it when a kept line names it or a node under it. The
  second tree does not need the first one: it has its own copies.

## The lookup function

For each `${name}`, arbo calls the lookup function of the context. The
function adds the words of the value at the end of `value`.

```c
/* The value of an option: its `force` value, or its `default` value. */
static int option(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	const struct arbo *t = data;
	const struct arbo_node *opt = arbo_child(t->root, name);
	const struct arbo_line *line;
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
| `ctx->name` | The name that is looked up |
| `ctx->use` | `ARBO_NUMBER` or `ARBO_TEXT` |
| `ctx->block` | The node of the block where `${name}` is written |
| `ctx->file` | The file where `${name}` is written |
| `ctx->lineno` | The line where `${name}` is written |
| `ctx->up` | The context of the lookup that waits for this value |
| `ctx->depth` | Number of lookups in the context |

- The function passes its context to every arbo function that it
  calls. Then arbo knows which lookups wait for this one.
- `ctx->use` is `ARBO_NUMBER` when `${name}` stands alone and is tested
  as true or false, or is one side of `==`, `!=`, `<`, `>`, `<=` or
  `>=`. So a config tool can give `1` for a bool there, and `y` in a
  word. In a string in quotes, the use is always `ARBO_TEXT`.
- `ctx->block` is the root for a `${name}` outside every block. With
  it, a program can search a name from the block where it is written:
  `arbo_find(ctx->block, name)`.
- `ctx->up` leads from a lookup to all the lookups that wait for it,
  and at the end to the context of the program, which has no name.
- `arbo_lookup()` asks for the value of a name, as `${name}` does. A
  program uses it for the first name that it needs, and a lookup
  function uses it for a name that its value depends on. For such a
  request, `block` and `file` of the new context are NULL.
- A context without a lookup function knows no name: every `${name}` is
  an error.
- arbo keeps no values. It calls the function each time it meets
  `${name}`.

## Loops

A lookup is a loop when its value needs itself. arbo finds it in the
context: one of the lookups that wait has the same name and the same
block, and was asked with the same `lookup` and the same `data`. Then
the result is `ARBO_EDATA`, with the names in the message:

```
options.arbo:2: loop: B -> A -> B
```

- The block is part of the rule, because a program can give the same
  name another value in each block.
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

## Errors

- A function returns 0 or a negative `ARBO_E*` code. `arbo_strerror()`
  gives the text of a code.
- `ARBO_EDATA` means an error in the files or in their values. Then the
  function adds one message at the end of a buffer:
  `file:line: message`, without a line end. The buffer is the `msg`
  argument of a parse, and `msg` of the context in an evaluation. It
  can be NULL: then there is only the code.

  ```
  project.arbo:14: '(' without ')'
  project.arbo:20: ${IDF_TARGET} is 'esp32', which is not a number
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
- On an error, nothing changes: a failed parse leaves the nodes and the
  lines of the tree as they were, and a failed evaluation leaves its
  output as it was.
- The lookup function returns `ARBO_ENOENT` for a name that it does not
  know. arbo makes the error `unknown name 'X'` from it. For an error
  of its own, the function calls `arbo_error()` and returns its result.
  Every other code goes to the caller of the evaluation as it is.
- `arbo_parse_file()` returns the code of the file error when the file
  cannot be read, for example `ARBO_ENOENT`. It writes no message then.
- Every function that returns a code can return `ARBO_ENOMEM`.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).

## Limits

- At most `ARBO_MAX_DEPTH` (64) `if` statements can be inside each
  other. The same limit holds for `(` and `!` in one expression.
- Blocks and the levels of a name have no limit.
- A lookup function runs on the C stack of the evaluation that calls
  it. `ARBO_MAX_LOOKUPS` limits this depth.
- Not in this version: a function that changes a tree after the parse,
  a cache of lookup values, a check for loops in all branches, and the
  parts that arbo.md has not decided yet (reading another file and
  line continuation).

## Threads

An evaluation does not change the tree. So threads can evaluate the
same tree at the same time, each with its own context and output. A
parse changes the tree.

## Files

| File | Contents |
|---|---|
| `arbo.md` | The format of arbo files |
| `tree.c` | Nodes, lines, `arbo_find()`, `arbo_path()` |
| `parse.c` | `arbo_parse()` |
| `eval.c` | The evaluation and the lookups |
| `file.c` | `arbo_parse_file()`, the only code that needs io |
| `error.c` | `arbo_strerror()` |
| `internal.h` | The structs that only arbo uses; not part of the API |

The unit tests are in `t/arbo.c`. The rules for the code are in
[docs/coding.md](../../docs/coding.md).

## API

See `arbo.h`:

- `enum arbo_error`
- `arbo_strerror()`
- `struct arbo`, `struct arbo_node`, `struct arbo_line`
- `ARBO_INIT`
- `arbo_init()`
- `arbo_release()`
- `arbo_parse()`
- `arbo_parse_file()`
- `arbo_child()`
- `arbo_find()`
- `arbo_path()`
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
- `arbo_error()`
- `ARBO_MAX_DEPTH`, `ARBO_MAX_LOOKUPS`

## Uses

These modules of bazo:

- alloc
- compiler
- error
- io
- sbuf
- smap
- svec
