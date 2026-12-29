# arbo

arbo is a simple text format for configuration files and other data that
people write and programs read. It looks like this:

```
# My web server.
port 8080
title "My first site"
log {
	file /var/log/web.log
	level 1
}
```

- To write arbo files, read the [Tutorial](#tutorial). It is short, and
  it is enough for most files.
- To read arbo files in a C program, see [Use](#use). This directory has
  the library.
- [Format](#format) and [Library](#library) have all rules and details.
  Look there when you have a question.

## How to write a lookup

`${name}` is a lookup: it stands for the words of another name in the file.
So you write a value once and use it in many places. The signs `.`, `^`, `*`
and `**` tell arbo in which blocks it looks for the name.

In this example, the word of each `dir` says where it is:

```
port 80
dir root
site {
	dir site
	blog {
		dir blog
		# the lookups of the table are here
		new {
			dir new
		}
		old {
			dir old
		}
	}
	shop {
		dir shop
	}
}
```

| You write      | You get                                                  | In the example     |
|----------------|----------------------------------------------------------|--------------------|
| `${dir}`       | `dir` of this block                                      | `blog`             |
| `${port}`      | not in this block: `port` of the nearest block around it | `80`               |
| `${old.dir}`   | `dir` of the block `old` in this block                   | `old`              |
| `${^dir}`      | one block up, `dir`                                      | `site`             |
| `${^shop.dir}` | one block up, `dir` of the block `shop`                  | `shop`             |
| `${.dir}`      | `dir` at the root, outside of all blocks                 | `root`             |
| `${*.dir}`     | `dir` of each block in this block                        | `new` `old`        |
| `${^*.dir}`    | one block up, `dir` of each block                        | `blog` `shop`      |
| `${**.dir}`    | `dir` of this block and all blocks in it, at all levels  | `blog` `new` `old` |
| `${.**.dir}`   | each `dir` in the file                                   | all six words      |

- Without a star, you get one value. arbo looks in this block first, then in
  the block around it, and so on, up to the root. When no block has the name,
  this is an error.
- With a star, you get a list: the words of all names that arbo finds. The
  list can be empty, and this is not an error.
- In an `if`, `defined ${name}` tells if arbo finds a value. See
  [Default values](#default-values).
- You can combine the signs in other ways too. [Lookups](#lookups) has all
  rules, with an example for each one.

## Tutorial

This tutorial writes the configuration file of a small web server. It
starts with one line, and each step adds one new thing.

### Names and words

The smallest file has one line:

```
port 8080
```

`port` is the name, and `8080` is its value. Write one line for each
name. A value can have more than one word:

```
port 8080
index index.html index.txt
```

The value of `index` is two words, `index.html` and `index.txt`. A name
has only letters, digits and `_`, but a word can have any character.

Spaces separate the words. So a word with a space in it needs quotes. A
line that starts with `#` is a comment:

```
# This value is one word.
title "My first site"
```

In quotes, write `\"` for `"` and `\\` for `\`.

### The same name again

Two computers can use the server. Write one line for each of them, with
the same name:

```
allow 10.0.0.1
allow 10.0.0.2
```

The second line does not replace the first one. `allow` has two values,
and the program gets both.

### Groups

The log has a file and a level. Both names are in the group `log`. Write
the name of the group first, and then a dot:

```
log.file /var/log/web.log
log.level 1
```

A block is another way to write the same two lines. It has the name of
the group only once:

```
log {
	file /var/log/web.log
	level 1
}
```

`{` is the last character of its line, and `}` is alone on its line.
Spaces and tabs at the start of a line have no meaning. They only make
the block easy to see.

A group can have groups in it. This server has two sites:

```
site {
	blog {
		dir /srv/blog
	}
	shop {
		dir /srv/shop
	}
}
```

This is the same as:

```
site.blog.dir /srv/blog
site.shop.dir /srv/shop
```

The name of a block can also have dots, as in `site.blog {`.

### Use a value again

Both sites are in the directory `/srv`. Give this directory a name, and
write `${name}` where you need its value:

```
base /srv
site.blog.dir ${base}/blog
site.shop.dir ${base}/shop
```

This is the same as:

```
base /srv
site.blog.dir /srv/blog
site.shop.dir /srv/shop
```

To move both sites, change only the first line.

The shop moves to another disk. So its block gets a `base` of its own.
arbo looks for the name in the same block first, and then outside of it:

```
base /srv
site.blog {
	dir ${base}/blog
}
site.shop {
	base /mnt/disk2
	dir ${base}/shop
}
```

Now `site.shop.dir` is `/mnt/disk2/shop`, and `site.blog.dir` is still
`/srv/blog`. When arbo finds no value for a name, it reports an error.

### Values of other blocks

One more computer can use the shop. So the shop gets an `allow` of its own,
with the words from outside of its block and a new one:

```
allow 10.0.0.1
allow 10.0.0.2
site.shop {
	allow ${^allow} 10.0.0.3
}
```

`^` means that arbo starts one block up. Without it, the line asks for its
own value, and this is an error. Now `site.shop.allow` has three words:
`10.0.0.1`, `10.0.0.2` and `10.0.0.3`.

The server copies the directories of all sites to another disk. `*` stands
for each name in `site`:

```
site.blog.dir /srv/blog
site.shop.dir /srv/shop
backup ${site.*.dir}
```

`backup` has two words, `/srv/blog` and `/srv/shop`. With a third site, it has
three words, and its line stays the same.

[Lookups](#lookups) has all rules for `${}`, with examples.

### Choose lines

During a test, the log needs more details. So its level depends on
`debug`:

```
debug 1
if ${debug}
	log.level 3
else
	log.level 1
endif
```

The lines after `if` count only when the condition is true. 0 is false,
and every other number is true. Here `debug` is 1, so this is the same
as:

```
debug 1
log.level 3
```

A condition can also compare text. `eq` means equal, and `ne` means not
equal. The text needs quotes:

```
language de
if ${language} eq "de"
	title "Willkommen"
elif ${language} eq "fr"
	title "Bienvenue"
else
	title "Welcome"
endif
```

Numbers have `==`, `!=`, `<`, `>`, `<=` and `>=`. `&&` means "and", `||`
means "or", and `!` means "not". For example,
`${port} < 1024 && !${debug}` is true when the port is less than 1024
and `debug` is 0.

### Long text

The shop is closed, and its message has two lines. Write such a text
under its name, with `|` at the start of each line:

```
message
	| The shop is closed today.
	| Please come back tomorrow.
```

The value is one word: the whole text.

### The whole file

This is all that most files need. The steps together give this file:

```
# My web server.
port 8080
index index.html index.txt
base /srv
debug 0

# These computers can use the server.
allow 10.0.0.1
allow 10.0.0.2

log {
	file /var/log/web.log
	if ${debug}
		level 3
	else
		level 1
	endif
}

site.blog {
	title "My first site"
	dir ${base}/blog
}

site.shop {
	title "My shop"
	dir ${base}/shop
	allow ${^allow} 10.0.0.3
	message
		| The shop is closed today.
		| Please come back tomorrow.
}

backup ${site.*.dir}
```

The program gets these names and words:

```
port 8080
index index.html index.txt
base /srv
debug 0
allow 10.0.0.1
allow 10.0.0.2
log.file /var/log/web.log
log.level 1
site.blog.title "My first site"
site.blog.dir /srv/blog
site.shop.title "My shop"
site.shop.dir /srv/shop
site.shop.allow 10.0.0.1 10.0.0.2 10.0.0.3
site.shop.message "The shop is closed today.\nPlease come back tomorrow."
backup /srv/blog /srv/shop
```

Every arbo file works in this way. It is a list of names with their
words. A block makes the names shorter, `${}` uses words again, and `if`
chooses lines. This is the same in a file with thousands of names.

### More than one file

A file can get long. Then a part of it can go to another file. Here, the
lines of the shop are in the file `shop.arbo`:

```
title "My shop"
dir ${base}/shop
```

In the first file, `include shop.arbo` stands for these lines:

```
base /srv
site.shop {
	include shop.arbo
}
```

This is the same as:

```
base /srv
site.shop {
	title "My shop"
	dir ${base}/shop
}
```

Both files are in the same directory. For a file in another directory,
write its path, as in `include sites/shop.arbo`. An `include` can also be
in an `if`. Then the lines of the file count only when the condition is
true.

An included file can give a value that counts only when the first file has
none, see [Default values](#default-values).

### What the names mean

arbo does not know what `port` means. The program that reads the file
gives each name its meaning, and its documentation lists the names. For
example:

| Name | Meaning |
|---|---|
| `port` | The port of the server |
| `allow` | The address of a computer that can use the server. It can be on more than one line |
| `log.level` | How much the server writes to its log, from 1 to 3 |
| `site.NAME.dir` | The directory of a site. You choose `NAME`, such as `blog` |
| `backup` | The directories that the server copies to another disk |

Another program has other names, but you write its file in the same way.

`base` and `debug` are not names of the server. This file has them only
for `${}`.

## Use

### Read a file

This program reads [the file](#the-whole-file) of the tutorial. It knows
the names `port`, `allow` and `site.NAME.dir`:

```c
#include "arbo/arbo.h"
#include "bazo/io/io.h"
#include "bazo/os/os.h"

/* Print the words of all lines with one name. */
static void print(const char *title, const struct arbo_node *node)
{
	const struct arbo_line *line;
	size_t i;

	if (!node)
		return;
	bazo_printf("%s:", title);
	ARBO_FOR_EACH_VALUE(line, node)
		for (i = 0; i < line->nr_words; i++)
			bazo_printf(" %s", line->words[i]);
	bazo_printf("\n");
}

int bazo_main(int argc, char **argv)
{
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo_item *file = NULL;
	struct arbo_node *nodes = NULL;
	struct arbo_node *values = NULL;
	const struct arbo_node *sites;
	const struct arbo_node *site;
	int err;

	if (argc != 2)
		bazo_die("usage: %s FILE", argv[0]);
	err = arbo_parse_file(argv[1], NULL, &file, &msg);
	if (!err)
		err = arbo_expand_items(file, NULL, &nodes, &msg);
	if (!err)
		err = arbo_eval_nodes(nodes, &ctx, &values);
	if (err == ARBO_EDATA)
		bazo_die("%s", msg.buf);
	if (err)
		bazo_die("%s: %s", argv[1], arbo_strerror(err));

	print("port", arbo_find(values, "port"));
	print("allow", arbo_find(values, "allow"));
	sites = arbo_find(values, "site");
	if (sites) {
		ARBO_FOR_EACH_CHILD(site, sites)
			print(site->name, arbo_find(site, "dir"));
	}

	arbo_free_nodes(values);
	arbo_free_nodes(nodes);
	arbo_free_items(file);
	bazo_sbuf_release(&msg);
	return 0;
}
```

It prints:

```text
port: 8080
allow: 10.0.0.1 10.0.0.2
blog: /srv/blog
shop: /srv/shop
```

1. `arbo_parse_file()` reads the file and parses its lines. The NULL means
   all lines, see
   [One file for several programs](#one-file-for-several-programs).
2. `arbo_expand_items()` puts the lines of the included files in their
   places, and makes a tree of the names in all lines. The NULL is for a
   list of directories, see [Included files](#included-files).
3. `arbo_eval_nodes()` makes a second tree: the plain list of names and
   words, as at the end of the tutorial.
4. `arbo_find()` finds a name, and the program uses its words. This is
   how the program gives the name its meaning.

[Three trees](#three-trees) tells more about these steps.

[Build](#build) has the compiler command.

### Choose the names

To use arbo in your program, choose the names for its data and describe
them to the users. The format stays the same. Decide these things:

- **Unknown names.** For arbo, `prot 8080` is a correct line. So a
  program should report the names that it does not know. The program
  above ignores them.
- **More lines with one name.** The program can use all lines, as for
  `allow`. It can also use only the last one, or report an error.
- **Names that the user chooses**, such as `NAME` in `site.NAME.dir`.
  Use them when there can be many things of one kind. The program has no
  names of its own at this level.
- **Values from the program.** A program can add a line to the lines of a
  file, for example with `arbo_add_value()`. A program that adds
  `language de` gives `${language}` a value in the files of its users.
- **A rule of its own for `${}`**, when the search of arbo is not
  enough. See [The lookup function](#the-lookup-function).
- **Directories for `include`.** arbo looks next to the file with the
  line. A program can give more directories, for example for the files
  that it brings with it. See [Included files](#included-files).

### Change a file

This code adds a line at the end of a file. The comments, the empty
lines and the conditions of the file stay:

```c
static const char *const address[] = { "10.0.0.3" };
struct arbo_item *file;
int err;

if ((err = arbo_parse_file("server.arbo", NULL, &file, NULL)) ||
    (err = arbo_add_value(file, NULL, "allow", address, 1, NULL)) ||
    (err = arbo_write_file(file, "server.arbo")))
	bazo_die("server.arbo: %s", arbo_strerror(err));
arbo_free_items(file);
```

arbo reads and writes only this one file, and not the files that it
includes. [Change the items](#change-the-items) tells how to add a line at
another place, and how to make a new file.

## Format

This section has all rules of the format. In the examples, a comment
tells the result of the line after it, or why this line is an error.

### Lines

The start of a line tells what the line is:

| Line | Meaning |
|---|---|
| `name word ...` | A value line: one value of the name |
| `name {` | The start of a block |
| `}` | The end of a block |
| `if EXPR` | The start of a condition |
| `elif EXPR` | The next branch of a condition |
| `else` | The last branch of a condition |
| `endif` | The end of a condition |
| `include PATH` | The lines of another file |
| `\| text` | A line of text for the value line before it |
| `# text` | A comment |

- Spaces and tabs at the start of a line have no meaning. An empty line
  has no meaning.
- A line cannot go on in the next line, and it cannot have two
  statements.
- Nothing can follow `}`, `else`, `endif` and the expression of `if` and
  `elif` on their line, also no comment.
- A line ends with LF or CR LF.
- A file is UTF-8 text. arbo does not check this. A byte order mark at
  the start is skipped, and a NUL byte is an error.

### Names

A name is one or more levels with dots between them. A level has ASCII
letters, digits and `_`:

```
site.blog.dir /srv/blog
# a level can start with a digit
disk.0.size 500
# error: a level is empty
a..b 1
# error: `-` is not a character of a name
my-site.port 80
# error: a space, a tab or `{` follows a name
a.b=1
```

- `Log` and `log` are two names.
- `if`, `elif`, `else`, `endif` and `include` at the start of a line are
  keywords, so a name cannot be only one of them. `elseif` and `elsif`
  are errors there. With more levels, all of them are normal: `if.x 1`.
- Text with other characters is a value, not a name:

```
site.blog {
	host my-blog.example.com
	dir /srv/my-blog
}
```

### Words

Everything after the name is words. Spaces and tabs separate them. Only
two things are special in a word: `"` starts a string in quotes, and
`${` starts a [lookup](#lookups). Every other character is text:

```
# three words: `30`, `#` and `seconds`
timeout 30 # seconds
# one word: `*.{html,txt}`
files *.{html,txt}
# one word: `C:\Users\me`
path C:\Users\me
# one word: `it's`
note it's
# one word, the text `010`
mode 010
```

Quotes keep spaces and tabs in a word. In quotes, `\` takes the next
character as it is, and `\n`, `\r` and `\t` are a newline, a carriage
return and a tab:

```
# one empty word
empty ""
# one word: `name=my site`
cookie name="my site"
# three words: `sh`, `-c` and `echo "hello"`
run sh -c "echo \"hello\""
# one word: `C:\Program Files`
path "C:\\Program Files"
# one word: `${dir}`, no lookup
text "\${dir}"
# error: a quote ends on its line
title "My first site
# error: `\U` is not an escape
path "C:\Users"
# error: `\` is a normal character here, so the quote does not end
say \"hello
```

- `blog` and `"blog"` are the same word.
- In quotes, `\` before another letter or before a digit is an error.

### Text lines

Text lines follow a value line without words. They give it one word: the
text lines with a newline between them.

```
message
	| The server is closed today.
	|
	| A "quote", a \, a # and ${name} are normal text here.
```

- One space after `|` is not part of the text. The rest of the line is
  taken as it is.
- Any other line ends the text, also an empty line or a comment. A line
  with only `|` is an empty line of the text.
- The same word can be written in quotes, with `\n` for each newline.

### Blocks

`name {` starts a block and `}` ends it. Every name in the block gets
`name.` in front:

```
site {
	blog {
		# the name `site.blog.dir`
		dir /srv/blog
	}
}
```

A line starts a block only when it has a name and `{`, and nothing more.
In every other line, `{` is a word:

```
# four words: `{`, `level`, `2` and `}`
log { level 2 }
# two words: `blog` and `{`
site blog {
# one word: `{`
open "{"
```

### Lookups

`${name}` is the value of `name`: the words of all lines with this name
that count.

```
index index.html index.txt
base /srv
# alone: all words, `index.html` and `index.txt`
all ${index}
# in quotes: one word, `index.html index.txt`
one "${index}"
# in a longer word: one word, `/srv/blog`
dir ${base}/blog
# no lookup: two words, `5$` and `$base`
cost 5$ $base
```

- In quotes and in a longer word, the words of the value are joined with
  one space.
- A value without words is not an error. Alone, it gives no word. In
  quotes and in a longer word, it is the empty text.
- The value is not read again: `"`, `\` and `${` in it are normal text.
- Lookups work in words and in expressions, but not in names and in text
  lines.

The text in `${}` is a path: it says how arbo goes through the blocks. There
are two kinds of paths:

- A path without a star asks for one value. When there is none, this is an
  error.
- A path with a `*` or a `**` asks for a list. The list can be empty.

#### The steps of a path

arbo starts in the block with the `${}`. Each step goes to another block:

| Step             | arbo goes                                           |
|------------------|-----------------------------------------------------|
| `name.`          | down, into the block `name`                         |
| `^`              | up, into the block around this one                  |
| `*.`             | down, into each block                               |
| `**.`            | into this block and all blocks in it, at all levels |
| `.` at the start | to the root: outside of all blocks                  |

The path ends with a name without a dot. The words of this name are the
result.

[How to write a lookup](#how-to-write-a-lookup) has an example for each step.
A path can have more steps. In the same example:

| Lookup in `site.blog` | arbo goes to                                       | Words                            |
|-----------------------|----------------------------------------------------|----------------------------------|
| `${^^dir}`            | `site`, then the root                              | `root`                           |
| `${.site.shop.dir}`   | the root, `site`, then `shop`                      | `shop`                           |
| `${old.^dir}`         | `old`, then back to `site.blog`                    | `blog`                           |
| `${*.^dir}`           | `new` and `old`, then back to `site.blog`          | `blog`, only once                |
| `${^*.old.dir}`       | `site`, then `blog` and `shop`, then `old` in each | `old`                            |
| `${^**.dir}`          | `site`, then `site` and all blocks in it           | `site` `blog` `new` `old` `shop` |
| `${old.*}`            | `old`, then each name in it                        | `old`                            |

After a star, a block that has no place for the next step gives nothing. This
is not an error: in `${^*.old.dir}`, the block `shop` has no `old`.

#### One value: arbo tries again from the block around it

When a path without a star finds no value, arbo tries the same path again
from the block around it, and so on, up to the root. It uses the first value
that it finds:

```
log.file /var/log/web.log
log.level 1
site {
	log.level 3
	blog {
		# one word: `3`
		level ${log.level}
		# one word: `/var/log/web.log`
		file ${log.file}
	}
}
```

| Try                 | `${log.level}`                  | `${log.file}`                  |
|---------------------|---------------------------------|--------------------------------|
| 1. from `site.blog` | `site.blog.log.level`: no value | `site.blog.log.file`: no value |
| 2. from `site`      | `site.log.level`: `3`           | `site.log.file`: no value      |
| 3. from the root    | not needed                      | `log.file`: `/var/log/web.log` |

- When the last try finds nothing, this is an error, such as
  `unknown name 'log.file'`.
- A block can change one name of a group, as `site` does with `log.level`. The
  other names of `log` come from the root. So arbo gives no message when you
  forget a name in `site.log` and the `log` at the root has it.
- With a `.` at the start, there is only one try. `${.log.level}` is `1`.

A `^` is one step up in each try. With it, a line can add words to a value
from outside of its block:

```
allow 10.0.0.1
site {
	blog {
		# two words: `10.0.0.1` and `10.0.0.2`
		allow ${^allow} 10.0.0.2
	}
}
```

| Try                 | `${^allow}`                          |
|---------------------|--------------------------------------|
| 1. from `site.blog` | up to `site`, `site.allow`: no value |
| 2. from `site`      | up to the root, `allow`: `10.0.0.1`  |

Without the `^`, the line asks for its own value. This is an error:
`loop: allow -> allow`.

#### A list: arbo does not try again

A path with a star gives the words of all names that it finds. They have the
order of the file, with all names of one block together. When arbo finds
nothing, the list is empty:

```
admin.page admin.html
site {
	blog {
		title "My blog"
		dir /srv/blog
	}
	shop {
		title "My shop"
		dir /srv/shop
		test 1
	}
	# two words: `My blog` and `My shop`
	titles ${*.title}
	# no word: arbo does not try the root, where `admin` has a `page`
	pages ${*.page}
	# one word: `/srv/shop`, the `dir` of each block that has a `test`
	tests ${*.test.^dir}
}
```

A typing error after a star, as in `${*.titel}`, also gives an empty list. arbo
gives no message.

Only the steps before the first star are tried again from the blocks around.
So a block can use a list from outside:

```
disk {
	fast.size 100
	big.size 800
}
site.blog {
	# two words: `100` and `800`, because the root has a `disk`
	sizes ${disk.*.size}
	# error: `unknown name 'disc.*.size'`, because no block has a `disc`
	wrong ${disc.*.size}
}
```

A `**` also goes into the block of its line. So a line can find itself. Write
`*.**.` for only the blocks below:

```
site {
	blog {
		dir /srv/blog
		old.dir /srv/old
	}
	# error: `loop: **.dir -> **.dir`, because `site.dir` is this line
	dir ${**.dir}
	# two words: `/srv/blog` and `/srv/old`
	dir ${*.**.dir}
}
```

A star is a whole name. So `${s*.dir}` is an error.

#### Lines that do not count

A line in a false branch is not there, for each step of a path:

```
debug 0
log.level 1
site {
	if ${debug}
		log.level 3
		blog.test 1
	endif
	blog.dir /srv/blog
	shop.dir /srv/shop
	shop.test 1
	# one word: `1`, because `site.log.level` is not there
	level ${log.level}
	# one word: `/srv/shop`, because `site.blog.test` is not there
	tests ${*.test.^dir}
}
```

#### The block where arbo starts

arbo starts in the block of the line that has the `${}`. A line with dots in
its name is in a block too:

```
base /srv
dir ${base}/www
site.blog.base /mnt
# one word: `/mnt/blog`, because this line is in the block `site.blog`
site.blog.dir ${base}/blog
site.shop {
	base /data
	# one word: `/srv/www`, because the `${base}` in the line `dir` starts
	# at the root
	copy ${^dir}
}
```

- In an expression, arbo starts in the block around the `if`.
- A program can have a rule of its own for `${}`, see
  [The lookup function](#the-lookup-function).

### Conditions

`if`, `elif`, `else` and `endif` work as `#if`, `#elif`, `#else` and
`#endif` in C. Only the lines of the first true branch count. When no
branch is true, the lines after `else` count.

- A branch can have values, blocks, `include` lines and other conditions
  in it.
- A condition adds no level to a name.
- An `if` and its `endif` are in the same block.
- `else if` is an error. Write `elif`.

### Expressions

The operators, from the highest priority to the lowest:

| Operator | Meaning |
|---|---|
| `defined` | Is there a value? Only before `${name}` |
| `!` | Not |
| `==` `!=` `<` `>` `<=` `>=` | Compare numbers |
| `eq` `ne` | Compare text. The same priority as `==` |
| `&&` | And |
| `\|\|` | Or |

An operand is `${name}`, a number such as `100`, `0x10` or `-1`, or text
in quotes, with the escapes and lookups of a word. Parentheses group.

| Expression | True when |
|---|---|
| `${debug}` | `debug` is a number that is not 0 |
| `${port} >= 1024` | `port` is 1024 or more |
| `${language} eq "de"` | `language` is the text `de` |
| `${name} ne ""` | `name` is not empty |
| `defined ${name}` | `name` has a value, also an empty one |
| `(${a} \|\| ${b}) && !${c}` | `a` or `b` is true, and `c` is not |

- A word without quotes, such as `de`, is an error.
- The operator decides how two values are compared. When `size` is `16`,
  `${size} == 0x10` is true, and `${size} eq "0x10"` is false.
- `==`, `!=`, `<`, `>`, `<=` and `>=` need a number on both sides.
  `${language} == "de"` is an error.
- A true or false value must be a number: 0 is false, and every other
  number is true. `yes`, `false` and an empty value are errors.
- Quotes do not matter: `"16" == 16` is true. A 0 at the start does not
  mean octal: `010` is ten. Numbers are 64-bit and signed.
- `&&` and `||` do not evaluate the right side when the left side
  decides the result.
- `1 < ${x} < 10` is an error. Write `1 < ${x} && ${x} < 10`.
- `!${a} == 1` is an error. Write `!(${a} == 1)` or `(!${a}) == 1`.

#### Default values

`defined ${name}` is true when arbo finds a value for `${name}`. A name
without a value is not an error there. So a file can give a value only when the
blocks around it have none. For example, this is `site.arbo`:

```
if !defined ${^timeout}
	timeout 30
endif
```

This file includes it in two blocks:

```
news {
	# no block around has a `timeout`, so `news.timeout` is 30
	include site.arbo
}
site {
	timeout 60
	blog {
		# there is no `site.blog.timeout`, and `${timeout}` is 60 here
		include site.arbo
	}
}
```

- The `^` is necessary. Without it, the condition asks for the line in its own
  `if`. This is an error: `loop: timeout -> timeout`.
- The value itself does not matter. It can also be 0 or have no words. arbo does
  not evaluate it, so an error in it is not reported here.
- The place of the line in the file does not matter. It can also come after the
  `if`.
- A name that has only a block is not a value: in this example,
  `defined ${site.blog}` is false.
- A path with a star is true when it finds at least one value, as in
  `defined ${site.*.timeout}`.

### Include

`include PATH` stands for the lines of another file. They count as if
they were written at its place. For example, this is `site.arbo`:

```
index index.html
dir ${base}/www
```

This file includes it in two blocks:

```
base /srv
site.blog {
	# `site.blog.dir` is `/srv/www`
	include site.arbo
}
site.shop {
	base /mnt/disk2
	# `site.shop.dir` is `/mnt/disk2/www`
	include site.arbo
}
```

- The path is one word. A path with a space in it needs quotes. Write
  `/` between the directories, on every system.
- arbo looks for the file in the directory of the file with the
  `include` line. When it is not there, arbo looks in the directories
  that the program gives, in their order. An absolute path is used as
  it is.
- A block and an `if` end in the file where they start.
- A block has the lines of a file one time. A second `include` of the same
  file in the same block adds nothing, also when it is in another file. So
  every file can include all files that it needs. Blocks with the same
  name are one block, and the lines outside of all blocks are one block
  too.
- In one block, a file is not included in itself. An `include` of a file
  that the line is in adds nothing, also when there are other files between
  them. So two files can include each other, see
  [Files that need each other](#files-that-need-each-other).
- A link to a file is the same file.

An `include` can be in an `if`. Then every line of the file counts only
when this branch counts:

```
if ${language} eq "de"
	include german.arbo
else
	include english.arbo
endif
```

arbo reads all files before it tests a condition or does a lookup. So a
file must exist, also when its `include` is in a false branch. The path
cannot have a lookup. And a file cannot change the condition around its
`include`:

```
# error: a path cannot have `${}`
include ${language}.arbo
# error when `debug.arbo` has the line `debug 1`: `loop: debug -> debug`
if ${debug}
	include debug.arbo
endif
```

#### The same file in two `if`s

A second `include` adds nothing only when it is in the same `if` as the
first one. In another `if`, or outside of the `if`, it adds the lines of
the file again. When `${debug}` is true, this file has the lines of
`log.arbo` two times:

```
if ${debug}
	include log.arbo
endif
include log.arbo
```

The two `include` lines can also be in different files. Here, `blog.arbo`
and `shop.arbo` include `log.arbo`, each one in an `if` of its own:

```
# blog.arbo
if ${blog_log}
	include log.arbo
endif
```

```
# shop.arbo
if ${shop_log}
	include log.arbo
endif
```

A file that includes both has the lines of `log.arbo` two times when both
conditions are true. Two `if`s are never the same one, also when they have
the same expression.

So write the `include` of a file that others include too without an `if`.
Put the `if` around the lines that use it, or in the file, around its own
lines.

#### Files that need each other

Here, the log needs the mail server, and the mail server has a log of its
own:

```
# log.arbo
include mail.arbo
log {
	file ${dir}/log.txt
}
```

```
# mail.arbo
mail {
	dir /srv/mail
	include log.arbo
}
```

This file has two logs. `log.file` is `/srv/log.txt`, and `mail.log.file`
is `/srv/mail/log.txt`:

```
dir /srv
include log.arbo
```

`log.arbo` is included in the block `mail` too, because this is another
block. There, it includes `mail.arbo` again. A block is not put into itself,
so this adds the other lines of `mail.arbo`, but not the block `mail`: there
is no `mail.mail`.

### The tree

A file and all files that it includes are one tree. Each level of a name
is a node.

- Lines with the same name are at the same node, also from different
  blocks and files.
- A node can have values and other nodes under it: `log 1` and
  `log.level 3` give `log` both.
- A node keeps all its values, in the order of the lines, each with its
  file and line number.

### Evaluation

1. **Parse.** arbo reads the lines of all files and checks their syntax,
   also in false branches. It tests no condition and does no lookup.
2. **Evaluate.** For each line that the program asks for, arbo tests the
   conditions around it, also the ones around the `include` of its file.
   When the line counts, arbo does its lookups.

So a syntax error is always found. Other errors, such as an unknown
name, are found only in the lines and conditions that arbo evaluates.
The parsed tree does not change, so a program can evaluate it again with
other values.

## Library

`arbo.h` describes every function and every struct. This section tells
how they work together.

### Build

Add the `libs` directory of ilaro to the include path. Compile every
`libs/arbo/*.c` file, and the files of bazo as `libs/bazo/README.md`
says:

```sh
cc -std=c99 -Ilibs -o prog prog.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
```

The unit tests are in `t/arbo.c`. The rules for the code are in
[docs/coding.md](../../docs/coding.md).

### Three trees

A program reads a file in three steps. Each step makes a tree:

| Tree | Made by | Content |
|---|---|---|
| Items | `arbo_parse_file()`, `arbo_parse_text()` | The lines of one file, as they are written |
| Nodes | `arbo_expand_items()` | The names with their lines, also the lines of the included files |
| Final nodes | `arbo_eval_nodes()` | The names with the lines that count, and their words after the lookups |

For example, this file has two lines for one name:

```
debug 0
# The log of the server.
log {
	level 1
}
if ${debug}
	log.level 3
endif
```

```text
items                               nodes

file        server.arbo             (root)
  value       debug 0                 debug      values: `debug 0`
  comment     The log of the ...      log        blocks: `log {`
  block       log                       level    values: `level 1`
    value       level 1                                  `log.level 3`
  if
    branch      ${debug}            final nodes
      value       log.level 3
                                    (root)
                                      debug      values: `debug 0`
                                      log        blocks: `log {`
                                        level    values: `level 1`
```

- The trees have nothing in common. A change of the items does not change
  the nodes: a program that needs them makes them again. Two calls with
  the same items make two trees. Each tree can be freed when the program
  does not need it, also before the other ones.
- A program that only changes a file, for example to add a line, needs
  only the items. An `include` is one item. arbo does not read its file for
  the items.
- `arbo_find(root, "log.level")` finds a node by its name, and
  `arbo_child(node, "level")` finds a node one level down. They return
  NULL when there is no such node.
- A node exists when a line has its name, also in a false branch. A final
  node exists when one of its lines counts, or a line of a node under it.
- Read the fields of the structs, but change items and nodes only with the
  functions of arbo. An item or a node stays at its address until it is
  removed.

| List | Loop | Count |
|---|---|---|
| The items in an item | `ARBO_FOR_EACH_ITEM(item, parent)` | `parent->nr_items` |
| The value lines of a node | `ARBO_FOR_EACH_VALUE(line, node)` | `node->nr_values` |
| The blocks of a node | `ARBO_FOR_EACH_BLOCK(line, node)` | `node->nr_blocks` |
| The nodes under a node | `ARBO_FOR_EACH_CHILD(child, node)` | `node->nr_children` |

The body of `ARBO_FOR_EACH_ITEM()` must not remove or move the current
item. To do this, write a loop that reads `arbo_next(item)` first.

### One file for several programs

Several programs can have their lines in one file, each program in its
own block:

```
web {
	port 8080
	log.file /var/log/web.log
}
backup {
	base /srv
	dir ${base}/blog
	dir ${base}/shop
}
```

The second argument of `arbo_parse_file()` is the path of a node. The
backup program reads only the lines in `backup`:

```c
err = arbo_parse_file("host.arbo", "backup", &file, &msg);
```

It gets these lines, as if they were the whole file:

```
base /srv
dir ${base}/blog
dir ${base}/shop
```

- The path can have more levels, as `host.backup`.
- The lines come from all blocks of the node, and also from a line such as
  `backup.dir /srv/mail`. The `if`s around them stay.
- All other lines are not there. So a lookup does not find a name outside
  of the node, `${.base}` is the name in the node, and arbo does not read
  a file that only another program includes.
- arbo checks the syntax of all lines of the file, also of the lines of
  the other programs.
- arbo does not look for the node in the included files. When the file
  itself does not have it, the result is a file without items, and no
  error.
- To change the file, read all its lines, with NULL. When a program
  writes only the lines of its node, the file loses all other lines.

### Read the values

| Function | Result |
|---|---|
| `arbo_eval_nodes()` | The final tree, with all lines that count |
| `arbo_eval()` | The values of one node |
| `arbo_eval_one()` | The value of a node that can have only one |

- The final tree has no conditions, no lookups and no comments. Each
  value line has its words in `line->words`, and `arbo_write_nodes()`
  gives the text of the tree.
- In the node tree, `line->words` is NULL when a word has a lookup. A
  loop over this tree also finds the nodes of false branches.
- `arbo_eval()` tests only the conditions around the lines of its node,
  each `if` once. It is for a program that needs a few names of a large
  file, or that evaluates a node again with other values.
- The node can be NULL. Then there are no values. So
  `arbo_eval(arbo_find(...), ...)` needs no check between the calls.

### The lookup function

The context, `struct arbo_ctx`, tells arbo how to find the value of a
`${name}`. Without a lookup function, arbo searches the tree. A program
with a rule of its own gives the context a function. arbo calls it for
each `${name}`, and the function adds the words of the value.

With this function, `${env.HOME}` is the environment variable `HOME`.
For all other names, the function calls the search of arbo:

```c
static int lookup(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	const char *text;

	(void)data;
	if (strncmp(name, "env.", 4))
		return arbo_lookup_default(ctx, name, value);
	text = getenv(name + 4);
	if (!text)
		return arbo_error(ctx, "no variable '%s'", name + 4);
	return bazo_svec_push(value, text);
}
```

```c
struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, NULL, &msg);
```

- The function passes its context to every arbo function that it calls.
  So arbo knows which lookups wait for each other, and it reports a
  value that needs itself: `server.arbo:1: loop: b -> a -> b`.
- The function returns `ARBO_ENOENT` for a name that it does not know.
  Then arbo reports `unknown name 'X'`. For an error of its own, it
  returns the result of `arbo_error()`.
- `ctx->block` is the node with the `${name}` in it, and `ctx->from` is the
  node where the search starts. A `.` and a `^` before the name only change
  `ctx->from`, so the function gets the name without them. It gets a `*`,
  and a `^` after a dot, as they are written.
- `ctx->use` is `ARBO_NUMBER` when arbo needs a number, as in
  `if ${debug}`, and `ARBO_TEXT` when it needs text. So a function can give
  `1` for a condition and `yes` for a word.
- `ctx->use` is `ARBO_DEFINED` for `defined ${name}`. Then only the result of
  the function counts: 0 is true, and `ARBO_ENOENT` is false. arbo does not
  use the words.
- `arbo_eval_nodes()` evaluates each node only once, also when many lines
  use its value. So the function must give the same value each time for a
  `${name}` on one line. The value must not depend on `ctx->up` or
  `ctx->depth`.

`arbo_lookup()` asks for a value in the same way as `${name}`. This call
gives the `base` of a site or, when the site has none, the `base` outside
of it:

```c
err = arbo_lookup(&ctx, site, "base", ARBO_TEXT, &value);
```

### Change the nodes

A program can change the node tree before it evaluates it. In this file,
the block `log` is for all sites, and each site has its own `dir`:

```
base /srv
# The log file of a site.
log {
	file ${dir}/log.txt
}
site {
	blog.dir ${base}/blog
	shop.dir ${base}/shop
}
```

This function copies `log` into each site, and then removes it:

```c
static int add_logs(struct arbo_node *nodes)
{
	struct arbo_node *log = arbo_find(nodes, "log");
	struct arbo_node *site;
	int err = 0;

	ARBO_FOR_EACH_CHILD(site, arbo_find(nodes, "site"))
		if (!err)
			err = arbo_copy_node(log, site, "log", NULL, NULL);
	arbo_remove_node(log);
	return err;
}
```

A program can also give a name another value, for example a value from its
command line:

```c
err = arbo_set_value(nodes, "base", "/data", "the command line", 0);
```

After both changes, `arbo_eval_nodes()` gives this tree:

```
base /data
site.blog.dir /data/blog
site.blog.log.file /data/blog/log.txt
site.shop.dir /data/shop
site.shop.log.file /data/shop/log.txt
```

- A copy is evaluated in its new place, as if its lines were there in the
  file. The place in a message is the line in the file. When a site has no
  `dir`, the message is `server.arbo:4: unknown name 'dir'`.
- `arbo_copy_node()` can put the copy into the `if`s of a line. Then the
  copy counts only when this line counts. `arbo_in_same_if()` tells if a
  line counts each time when another line counts.
- `arbo_set_value()` takes the value as it is written in a file, so it can
  have several words and lookups. It takes the place of all value lines of
  the name, also of the ones in an `if`.
- `arbo_get_words()` gives the words of a line as they are written, for
  example `${dir}/log.txt`. So a program can compare them before the
  evaluation.
- The program must make a valid tree. arbo reports an error in a copy as it
  reports an error in the file.
- A change of the nodes does not change the items, and so not the file.

### Change the items

This code makes a new file:

```c
static const char *const port[] = { "8080" };
static const char *const high[] = { "3" };
static const char *const low[] = { "1" };
struct arbo_item *file;
struct arbo_item *block;
struct arbo_item *branch;
int err;

if ((err = arbo_new_items("server.arbo", &file)) ||
    (err = arbo_add_comment(file, NULL, "My web server.", NULL)) ||
    (err = arbo_add_value(file, NULL, "port", port, 1, NULL)) ||
    (err = arbo_add_block(file, NULL, "log", &block)) ||
    (err = arbo_add_if(block, NULL, "${debug}", &branch)) ||
    (err = arbo_add_value(branch, NULL, "level", high, 1, NULL)) ||
    (err = arbo_add_else(branch, &branch)) ||
    (err = arbo_add_value(branch, NULL, "level", low, 1, NULL)) ||
    (err = arbo_write_file(file, "server.arbo")))
	bazo_die("server.arbo: %s", arbo_strerror(err));
```

```
# My web server.
port 8080
log {
	if ${debug}
		level 3
	else
		level 1
	endif
}
```

- A new item goes into `parent`: a file, a block or a branch. It goes
  before the item `before`, or to the end when `before` is NULL.
- Names and expressions are written as in a file. A word is plain text:
  arbo writes the quotes that it needs, and `"${x}"` is not a lookup.
- `arbo_add_items()` adds lines of arbo text at a place. This is the
  way to add a word with a lookup. `arbo_quote()` writes text in quotes
  for such a line and for an expression.
- `arbo_add_include()` adds an `include` line. It does not make or read
  the file.
- `arbo_move()` moves an item to another place, also into another block
  or into another file.
- No function changes a name or the path of an `include`. Remove the
  item and add a new one.
- An added line has the `lineno` 0. A message about it has only the name
  of the file.
- On an error, the items do not change. `ARBO_EINVAL` tells that an
  argument is wrong, for example a name with a `-`.

### Write

`arbo_write()` writes every file in one form. This file:

```
   # settings
site.blog{
      index   "index.html"   index.txt


   cookie name="my site" "\#1"
   if(${language}eq"de")&&!${debug}
 title   Willkommen
   endif
}
```

is written as:

```
# settings
site.blog {
	index "index.html" index.txt

	cookie "name=my site" "#1"
	if (${language} eq "de") && !${debug}
		title Willkommen
	endif
}
```

- The names, words, lookups, conditions and comments stay, in the same
  order. Only spaces, tabs, empty lines and line ends change, and
  escapes that a word does not need go away.
- A word keeps its quotes. Then they are around the whole word. A word
  that needs quotes gets them.
- A value with one word that has a newline is written as text lines.
- A parse of the written text gives the same values, and a second write
  gives the same text.

`arbo_write_nodes()` writes the text of a final tree. Each line has the
whole name, as the last list in [The whole file](#the-whole-file). The
lines are in the order of the nodes: all values of a name are next to each
other.

### Included files

`arbo_expand_items()` takes a list of directories for `include`, with NULL
at the end. The list can also be NULL:

```c
static const char *const dirs[] = { "/etc/server", "/usr/share/server",
				    NULL };

err = arbo_expand_items(file, dirs, &nodes, &msg);
```

- `line->file->name` and `line->lineno` are the place of a line. In an
  included file, `line->file->from->name` and `line->file->lineno` are the
  place of the `include` line.
- The name of an included file is its path, so a program can open it.
  This path has no `a/..`: when `shop/shop.arbo` includes
  `../base/base.arbo`, the name is `base/base.arbo`. But when `shop` is a
  symbolic link, this can be another file. Then the name stays
  `shop/../base/base.arbo`.
- One call reads each file one time, also when several files include it.
- To change an included file, read this file with `arbo_parse_file()`,
  change its items and write it.
- A node tree has one first file. A program with two files makes a file
  with two `include` lines, for example with `arbo_new_items()` and
  `arbo_add_include()`. The file does not have to be on the disk.

An `include` is an item with one word, the path. This function prints the
paths in a file:

```c
static void print_includes(const struct arbo_item *parent)
{
	const struct arbo_item *item;

	ARBO_FOR_EACH_ITEM(item, parent) {
		if (item->kind == ARBO_INCLUDE)
			bazo_printf("%s\n", item->words[0]);
		print_includes(item);
	}
}
```

### Simplify

`arbo_simplify()` is for a program that adds each line with a condition
of its own. It joins `if` statements in a row that have the same
expressions, and blocks in a row that have the same name. It also
removes an `if` that is in a branch with the same expression.

An evaluation gives the same values before and after. This is true only
when a name has the same value at every line of one block. A lookup
function must follow this rule.

### Errors

- A function returns 0 or a negative `ARBO_E*` code, and
  `arbo_strerror()` gives its text. On an error, the arguments do not
  change.
- `ARBO_EDATA` is an error in a file or in a value. Then the function
  also adds a message to a buffer, the first error only:

  ```text
  server.arbo:14: '(' without ')'
  server.arbo:20: ${language} is 'de', which is not a number
  ```

- The message for a line of an included file also has the `include`
  lines that led to it. The same line can be right at one place and
  wrong at another one:

  ```text
  site.arbo:2: unknown name 'base'
    included from server.arbo:4
  ```

- Every other code has the name and the value of a bazo code. So arbo
  and a lookup function can return the code of a bazo function as it is.
- `arbo_parse_file()` gives no message when it cannot read the file. The
  code tells the reason, for example `ARBO_ENOENT`. For an included file
  that it cannot read, `arbo_expand_items()` gives `ARBO_EDATA` and a
  message.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).

### Limits

- 64 `if` statements can be inside each other, and 64 `(` and `!` in one
  expression (`ARBO_MAX_DEPTH`). An `if` around an `include` counts for the
  lines of its file too, and an `if` around a copy for the lines of the copy.
- There is no limit for the size of a tree. Files that include each other
  in `if`s or in blocks can make a very large one. When each of 8 files
  includes the 7 other files, the tree has the lines of 8 files. With each
  `include` in an `if`, it has the lines of 13,700 files, see
  [The same file in two `if`s](#the-same-file-in-two-ifs). With the
  `include` lines of each file in a block, it has the lines of 95,901 files,
  see [Files that need each other](#files-that-need-each-other).
- 100 lookups can wait for each other (`ARBO_MAX_LOOKUPS`). They need
  about 400 KB of stack, or up to 2 MB with many parentheses.
- A value can be very large. When each name has the value of the name before
  it twice, as in `b ${a} ${a}`, the number of words doubles with each name.
  20 such names have 2,000,000 words. So a program that reads files from an
  unknown source needs a limit for time and memory.
- `arbo_eval()`, `arbo_eval_one()` and `arbo_lookup()` keep no values. When
  each name uses the name before it twice, their work doubles with each name,
  also when the values are small. For 20 such names, `arbo_eval()` needs
  2,000,000 lookups, and `arbo_eval_nodes()` 40.
- `arbo_write_file()` writes into the file itself. When the write fails,
  the file can have only a part of the text.

### Speed

- A call that adds, moves or removes one item takes less than one
  microsecond, also in the middle of a file with 1,000,000 lines.
- For a file with 1,000,000 lines, `arbo_parse_text()` takes about 110
  ms, `arbo_expand_items()` 60 ms and `arbo_eval_nodes()` 130 ms, on a
  laptop with an AMD Ryzen 7 PRO 6850U.
- For 100 files with 4,000 lines, `arbo_expand_items()` takes about 2 ms,
  with the time to read the files.

### Threads

`arbo_expand_items()`, an evaluation and the functions that write do not
change the tree that they read. So threads can use the same tree at the
same time, each with its own context and output. All functions that add,
set, move, remove or simplify items change them.

## Grammar

The notation is the one of the XML 1.0 specification, section 6. `[...]`
is one byte of a set, `[^...]` is one byte that is not in the set, and
`A - B` is A but not B. `#x9` is the tab byte, `#x20` the space and
`#x0` the NUL byte.

One line, without its line end:

```text
line       ::= S* (statement S* | comment | text)?
statement  ::= value | block | end | if | elif | else | endif | include

value      ::= first (S+ word)*
block      ::= first S* '{'
end        ::= '}'
if         ::= 'if' expr
elif       ::= 'elif' expr
else       ::= 'else'
endif      ::= 'endif'
include    ::= 'include' S+ word
first      ::= name - (keyword | reserved)
keyword    ::= 'if' | 'elif' | 'else' | 'endif' | 'include'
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
lookup     ::= '${' '.'? step ('.' step)* '}'
step       ::= '^'* (level | '*' | '**')

S          ::= #x20 | #x9
```

- The first word of a line is the longest match of `name`. It is a
  keyword or reserved only when the whole match is.
- A line that matches `block` is a block, also when it matches `value`.
- `${` always starts a `lookup`: a `$` is a `wchar` or a `qchar` only
  when no `{` follows it.
- In `text`, one space right after `|` is not part of the text.
- The `word` of an `include` is not empty and has no `lookup`.

An expression. The longest match wins: `<=` is one operator.

```text
expr       ::= S* or
or         ::= and (S* '||' S* and)*
and        ::= term (S* '&&' S* term)*
term       ::= not | compare
not        ::= '!' S* (not | primary)
compare    ::= primary (S* cmpop S* primary)?
cmpop      ::= '==' | '!=' | '<' | '>' | '<=' | '>=' | 'eq' | 'ne'
primary    ::= lookup | string | number | defined | '(' expr S* ')'
defined    ::= 'defined' S* lookup
number     ::= '-'? ('0' [xX] [0-9A-Fa-f]+ | [0-9]+)
```

A file is a list of items. `value-line` is a line with a `value`, and so
on. Text lines follow only a value line without words:

```text
file       ::= item*
item       ::= value-line text-line*
             | block-line item* end-line
             | if-line item* (elif-line item*)* (else-line item*)? endif-line
             | include-line
             | comment-line
             | empty-line
```

## Not decided yet

- Continuing a long line on the next line.

## API

See `arbo.h`:

- Items: `struct arbo_item`, `enum arbo_kind`, `arbo_parse_text()`,
  `arbo_parse_file()`, `arbo_new_items()`, `arbo_free_items()`,
  `ARBO_FOR_EACH_ITEM()`, `arbo_first()`, `arbo_last()`, `arbo_next()`,
  `arbo_prev()`
- Nodes: `struct arbo_node`, `struct arbo_line`, `struct arbo_file`,
  `arbo_expand_items()`, `arbo_free_nodes()`, `arbo_find()`,
  `arbo_child()`, `arbo_path()`, `ARBO_FOR_EACH_VALUE()`,
  `ARBO_FOR_EACH_BLOCK()`, `ARBO_FOR_EACH_CHILD()`
- Change nodes: `arbo_copy_node()`, `arbo_remove_node()`,
  `arbo_set_value()`, `arbo_get_words()`, `arbo_in_same_if()`
- Evaluate: `arbo_eval_nodes()`, `arbo_eval()`, `arbo_eval_one()`,
  `struct arbo_values`, `struct arbo_value`, `ARBO_VALUES_INIT`,
  `arbo_values_init()`, `arbo_values_release()`
- Lookups: `struct arbo_ctx`, `ARBO_CTX_INIT()`, `arbo_ctx_init()`,
  `arbo_lookup_fn`, `enum arbo_use`, `arbo_lookup()`,
  `arbo_lookup_default()`, `arbo_error()`
- Add items: `arbo_add_items()`, `arbo_add_value()`, `arbo_add_text()`,
  `arbo_add_block()`, `arbo_add_if()`, `arbo_add_elif()`,
  `arbo_add_else()`, `arbo_add_include()`, `arbo_add_comment()`,
  `arbo_add_blank()`
- Change items: `arbo_set_words()`, `arbo_set_expr()`,
  `arbo_set_comment()`, `arbo_move()`, `arbo_remove()`,
  `arbo_simplify()`
- Write: `arbo_write()`, `arbo_write_file()`, `arbo_write_nodes()`,
  `arbo_quote()`
- Errors: `enum arbo_error`, `arbo_strerror()`
- Limits: `ARBO_MAX_DEPTH`, `ARBO_MAX_LOOKUPS`

## Uses

These modules of bazo:

- alloc
- compiler
- error
- io
- list
- path
- sbuf
- smap
- svec
