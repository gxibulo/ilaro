# arbo

arbo is a simple text format for data that people write and read:
configuration, build descriptions and the inputs of other tools. A file
describes a tree of named nodes that hold values. Conditions choose the
lines that count, and lookups take values from the program that reads
the file. arbo does not give the nodes a meaning. The program does, so
one format and one parser serve many programs.

## Why a new format

ESP-IDF describes a project in several formats, each with its own syntax
and its own parser. arbo is meant to express these four. The spi_flash
component alone has three of them: `CMakeLists.txt`, `Kconfig` and
`linker.lf`.

| Data | Format | Read by |
|---|---|---|
| Config options | Kconfig | esp-idf-kconfig, in Python |
| Config values | sdkconfig | esp-idf-kconfig, in Python |
| Build | CMake | CMake |
| Linker placement | ldgen fragments | ldgen, in Python |

Kconfig, CMake and ldgen all need conditions, and each writes them in its
own way. This is the same test, "the target is esp32 or esp32s2", in real
lines of ESP-IDF, and in arbo:

```
Kconfig  default y if IDF_TARGET_ESP32 || IDF_TARGET_ESP32S2
CMake    if(CONFIG_IDF_TARGET_ESP32 OR CONFIG_IDF_TARGET_ESP32S2)
CMake    if(${target} STREQUAL "esp32" OR ${target} STREQUAL "esp32s2")
ldgen    if IDF_TARGET_ESP32 = y || IDF_TARGET_ESP32S2 = y:
arbo     if ${IDF_TARGET} eq "esp32" || ${IDF_TARGET} eq "esp32s2"
```

sdkconfig has no conditions. Values for one target go into a separate
file, such as `sdkconfig.defaults.esp32s2`.

General formats do not fit either:

- JSON has no comments, and every name and text needs quotes.
- In YAML, indentation is part of the data: a wrong indent gives another
  tree, not an error. A value also gets a type from how it looks:
  PyYAML 6.0.3 reads `no` and `off` as false, `010` as 8, and the version
  `1.10` as the number 1.1.
- TOML needs quotes around text, so `a = esp32` is an error. A table
  cannot be declared twice in a file.
- None of them has conditions. Tools add their own language in strings.
  For example, 20 component manifests (`idf_component.yml`) in ESP-IDF
  have lines such as `- if: "target != linux"`.

## Goals

- One format for config options, config values, build descriptions,
  linker placement and the inputs of other tools.
- Generic. The only keywords are `if`, `elif`, `else` and `endif`. Each
  program gives the nodes their meaning.
- Simple. There are nine kinds of lines, and the whole grammar is under
  40 lines.
- Easy to read without docs: words as in the shell, conditions as in the
  C preprocessor, and expressions as in C, with `eq` and `ne` for text.
- One syntax for conditions and lookups in all files.
- The program gives the values for conditions and lookups. So one file
  serves every target and every configuration, and a config editor can
  evaluate it again after each change.
- Strict. A mistake gives an error with `file:line`, not other data. For
  example, a condition without `${}`, `\n` and `$NAME` are errors.
- Long text, such as a help text, needs no escapes.
- One parser in C99 that needs only bazo, the base library of ilaro.

arbo is not a programming language. It has no loops, no functions and no
types. Every value is text, and it stays text: `1.10` stays `1.10`, and
`no` stays `no`.

## Example

```
# The tick rate of FreeRTOS.
FREERTOS_HZ {
	type int
	prompt "configTICK_RATE_HZ"
	range 1 1000
	help
	| Sets the FreeRTOS tick interrupt frequency in Hz (see
	| configTICK_RATE_HZ documentation for more details).
}
FREERTOS_HZ 100

component.spi_flash {
	include include
	if ${IDF_TARGET} eq "linux"
		src linux/spi_flash_linux.c linux/flash_mmap.c
		requires esp_hal_mspi esp_mspi esp_blockdev
	else
		src spi_flash_chip_generic.c esp_flash_api.c
		requires hal esp_hal_mspi esp_mspi esp_blockdev
		if ${IDF_TARGET} eq "esp32s2"
			priv_requires esp_security
		endif
	endif
}
```

When the program gives `esp32s2` as the value of `IDF_TARGET`, the file
gives these values:

| Node | Words |
|---|---|
| `FREERTOS_HZ.type` | `int` |
| `FREERTOS_HZ.prompt` | `configTICK_RATE_HZ` |
| `FREERTOS_HZ.range` | `1` `1000` |
| `FREERTOS_HZ.help` | one word: the two text lines, joined with a newline |
| `FREERTOS_HZ` | `100` |
| `component.spi_flash.include` | `include` |
| `component.spi_flash.src` | `spi_flash_chip_generic.c` `esp_flash_api.c` |
| `component.spi_flash.requires` | `hal` `esp_hal_mspi` `esp_mspi` `esp_blockdev` |
| `component.spi_flash.priv_requires` | `esp_security` |

## Lines

A file is a list of lines. The first word or the first character of a
line tells what the line is:

| Line | Meaning |
|---|---|
| `name word ...` | a value line: the words are a value of the node `name` |
| `name {` | the start of a block: the names in it are under `name` |
| `}` | the end of a block |
| `if EXPR` | a condition, as `#if` in C |
| `elif EXPR` | as `#elif` in C |
| `else` | as `#else` in C |
| `endif` | as `#endif` in C |
| `\| text` | a line of text for the value line before it |
| `# text` | a comment |

- Spaces and tabs at the start of a line are skipped. Indentation has no
  meaning.
- Empty lines are skipped.
- A line never holds two statements, and there is no `;`. A block is
  never on one line.
- Only text lines give a value over several lines.
- A line ends with LF. A CR before the LF is removed, so files with CR LF
  line ends work.
- A UTF-8 byte order mark at the start of a file is skipped.
- A NUL byte is an error.

## Comments

`#` starts a comment when it is at the start of a line, or after a space
or a tab outside quotes. The comment runs to the end of the line. In text
lines and in other places, `#` is a normal character: `a#b` is one word.

## Names

A name is one or more levels with dots between them:
`component.spi_flash.src`.

- A level has ASCII letters, digits, `_` and `-`.
- A level with other characters is written in quotes:
  `file."main.c".cflags`. In the quotes, the rules of
  [Quotes and escapes](#quotes-and-escapes) apply, but there are no
  lookups.
- A level is not empty: `a."".b` is an error.
- `if`, `elif`, `else` and `endif` are keywords when they are the whole
  first word of a line, without quotes. A node with one of these names
  needs quotes: `"if" 1`. `ifx 1` and `if.x 1` are value lines, and
  `if(${A})` is a condition.
- `elseif` and `elsif` are reserved in the same place. A line that
  starts with one of them is an error, because the keyword is `elif`. A
  node with one of these names needs quotes: `"elseif" 1`.

## Values

A value line is a name and the words after it. Spaces and tabs separate
the words. `src a.c b.c` gives the node `src` a value with the two words
`a.c` and `b.c`. A name alone gives a value with no words.

- A word is always text: `cflags CFLAGS` gives the word `CFLAGS`. Only
  `${name}` refers to a value, see [Lookups](#lookups).

## Quotes and escapes

- Quotes do not change a word: `esp32` and `"esp32"` are the same word.
  A word needs quotes only for the characters in the next point, and
  when it is empty: `""`.
- Quotes keep spaces, tabs, `#`, `'`, `{` and `}` in a word:
  `prompt "Tick rate"` gives one word.
- Quotes can be in the middle of a word, and they are removed:
  `-DNAME="a b"` gives the word `-DNAME=a b`.
- `\` takes the next character as it is, in quotes and outside them. `\"`
  gives a quote, `\\` a backslash, `\$` a dollar sign, and `\#` a `#` at
  the start of a word.
- `\` before a letter or a digit is an error. These are kept for later,
  for example `\n`.
- A quote ends on the same line. For text over several lines, use text
  lines.
- Outside quotes, `{` and `}` are allowed only in `name {`, in `}` and in
  `${name}`.
- Outside quotes, `'` is an error, because arbo has only one kind of
  quotes: `-DX='a b'` would be two words. Write `-DX="a b"`. For the
  character itself, write `"'"` or `\'`.

Example: `run sh -c "echo \"\$HOME\""` gives the node `run` the words
`sh`, `-c` and `echo "$HOME"`.

## Lookups

`${name}` is the value of `name`. The program that reads the file gives
this value, see [Evaluation](#evaluation). `${name}` is the only way to
refer to a value.

- A word that is only `${name}`, outside quotes, gives all the words of
  the value. A value with no words gives no word.
- In quotes or in a longer word, the words of the value are joined with
  one space.
- The value is used as it is. Quotes, `\` and `${` in it are not read
  again.
- `$` must be followed by `{`. Write `\$` for a dollar sign.
- The name in `${}` has only levels without quotes.
- Lookups work in the words of value lines and in expressions. Names and
  text lines have no lookups.
- A name that the program does not know is an error.
- An empty value is not an error. It is a value with no words or with
  one empty word, as the value lines `VAR` and `VAR ""` give. In quotes,
  in a longer word and in an expression, both are the empty text.

Example: when `CFLAGS` is `-Wall -g` and `dir` is `src`, this line

```
cflags ${CFLAGS} "${CFLAGS}" -I${dir}/include
```

gives the words `-Wall`, `-g`, `-Wall -g` and `-Isrc/include`.

## Text lines

A value line with no words can be followed by text lines. A text line
starts with `|`. The text lines give the value one word: the lines,
joined with newlines.

- The text after `|` is kept as it is written: no escapes, no comments
  and no lookups. One space right after `|` is removed.
- A line with only `|` is an empty line of the text.
- There is no newline after the last line.
- Text lines follow the value line and each other directly. Any other
  line ends the text, also an empty line or a comment.

## Blocks

`name {` starts a block and `}` ends it. Every name in the block gets
`name.` in front. These two files give the same tree:

```
component.spi_flash {
	src a.c
}
```

```
component.spi_flash.src a.c
```

- Only a comment may follow `{` on its line. `}` is alone on its line,
  apart from a comment.
- Blocks can be nested.
- A block makes its node, also when the block is empty.

## Conditions

`if`, `elif`, `else` and `endif` work as `#if`, `#elif`, `#else` and
`#endif` in C. Only the first branch whose expression is true counts. If
no expression is true, the `else` branch counts, if there is one. The
lines of the other branches are dropped.

```
if ${IDF_TARGET} eq "esp32"
	IDF_FIRMWARE_CHIP_ID 0x0000
elif ${IDF_TARGET} eq "esp32s2"
	IDF_FIRMWARE_CHIP_ID 0x0002
else
	IDF_FIRMWARE_CHIP_ID 0xFFFF
endif
```

- A branch can have any lines: value lines, blocks and conditions.
- A condition does not add a level to the names in it.
- An `if` and its `endif` are in the same block of the same file.
- `else if`, `elseif` and `elsif` are errors. Write `elif`.

## Expressions

Expressions use the syntax of C, with two more operators for text, `eq`
and `ne`. The operators, from the highest priority to the lowest:

| Operator | Meaning |
|---|---|
| `!` | not |
| `==` `!=` `<` `>` `<=` `>=` `eq` `ne` | compare: numbers, or text with `eq` and `ne` |
| `&&` | and |
| `\|\|` | or |

The eight comparison operators have the same priority. Parentheses
group: `(${A} || ${B}) && ${C}`. Spaces and tabs between the parts are
optional.

The operands are:

- `${name}`: the words of the value, joined with one space.
- A string in quotes, with the same escapes and lookups as in words:
  `"esp32"`.
- An integer, decimal (`100`) or hexadecimal (`0x10`), with an optional
  `-` in front.

Rules:

- Text needs quotes. A word without quotes, such as `esp32`, is an
  error. So a missing `${}` gives an error, as in
  `if IDF_TARGET eq "esp32"`, and missing quotes too, as in
  `if ${IDF_TARGET} eq esp32`.
- Every operand is text. A text is a number when it has the form of an
  integer above. Quotes do not change this: `"16" == 16` is true. A
  leading `0` does not mean octal, as it does in C: `010` is ten.
- The operator decides how the two sides are compared. The form of the
  values does not.
- `==`, `!=`, `<`, `>`, `<=` and `>=` compare numbers. Both sides must be
  numbers, and text is an error. `0x10 == 16` is true, and
  `${IDF_TARGET} == "esp32"` is an error.
- `eq` and `ne` compare text byte by byte. `"esp32" eq "ESP32"` is false.
  When `X` is `16`, `${X} == 0x10` is true and `${X} eq 0x10` is false.
- The result of a comparison cannot be compared again without
  parentheses: `1 < ${X} < 10` is an error. Write
  `1 < ${X} && ${X} < 10`.
- `!` stands before a lookup, a string, a number, `(` or another `!`.
  `!${A} == 1` is an error, because C reads it as `(!${A}) == 1` and
  Kconfig as `!(${A} == 1)`. Write the parentheses.
- A value that is tested as true or false must be a number. This is the
  whole expression of `if` and `elif`, the operand of `!`, and both
  sides of `&&` and `||`. As in C, 0 is false and every other number is
  true. Text and the empty value are errors: when `IDF_TARGET` is
  `esp32`, `if ${IDF_TARGET}` is an error. Write
  `if ${IDF_TARGET} ne ""`.
- A bool is `1` or `0`. arbo does not know words such as `n` or `false`:
  they are text, so they are errors in a test. A program with such
  words converts them to `1` or `0` when arbo needs a number, see
  [The lookup](#the-lookup).
- `!`, the comparisons, `&&` and `||` give `1` or `0`.
- As in C, `&&` and `||` do not evaluate their right side when the left
  side decides the result.
- Numbers are 64-bit and signed. In a comparison of numbers and in a
  test, a number out of this range is an error.

## The tree

Parsing builds one tree from one or more files.

- Every name is a path from the root of the tree. A block adds its name
  in front of the names in it.
- Lines with the same path are the same node, also in different blocks
  and files. `a.b 1` and a block `a {` with `c 2` give one node `a` with
  the children `b` and `c`.
- A node can have values and children. In the example, `FREERTOS_HZ` has
  the value `100` and the children `type`, `prompt`, `range` and `help`.
- A node keeps all its values in the order of the lines, each with its
  file name and line number. What two values of one node mean is up to
  the program. For example, a build tool can add up all `src` values, and
  a config tool can take the last value of an option.
- The children of a node are in the order of their first line.

## Evaluation

The parser reads arbo files in two steps.

1. **Parse.** It reads the files and builds the tree. It checks the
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
  the same node again with other values, for example a config editor
  after each change.
- Parse reports only syntax errors. Evaluation reports the other errors,
  such as text next to `==`, a name the program does not know or a
  loop, and only in the lines it tests.
- An error in either step gives `file:line: message`.

### The lookup

For each `${name}`, arbo asks the program for the value. It gives the
program the name and a context. The context tells:

- Which names are looked up now, in the order of the requests, and
  where each `${name}` is written: the block and `file:line`.
- How the value is used: as a number or as text. arbo needs a number
  when `${name}` is tested as true or false, and when it is one side of
  `==`, `!=`, `<`, `>`, `<=` or `>=`. In all other places the value is
  text: in words, in strings in quotes, and on the sides of `eq` and
  `ne`. So a config tool can give `1` for a bool in `if ${A}`, and `y`
  in a word.

A program can know the value at once, as a build tool knows
`IDF_TARGET`. Or the value depends on other values of the tree. Then
the program asks arbo, and it passes the context on:

- It asks for the values of a node. arbo evaluates the node, and asks
  the program for each `${name}` that it meets.
- It asks for the value of another name. arbo asks the program for it.

arbo adds a name to the context before it asks the program for it. When
the context already has the same name, written in the same block, its
value needs itself. This is a loop. arbo reports it as an error, with
the names in the context. The block is part of the rule, because a
program can search a name from the block where `${name}` is written.
Then `${cflags}` in two blocks is two names.

A program that needs the value of a name for itself asks arbo in the
same way, without a context. Then arbo starts a new context.

### Example: a config tool

A config tool keeps its options in arbo files. arbo does not know the
names `default` and `force` in the examples below. The tool gives them
their meaning.

```
A {
	default 1
}
B {
	if ${A}
		default 1
	endif
}
C {
	if ${B}
		default 10
	else
		default 20
	endif
}
```

No option has a value from the user, and the tool needs `C`:

1. The tool asks arbo for the value of `C`. arbo starts a context with
   `C` and asks the tool for `C`.
2. The tool asks arbo for the values of `C.default`.
3. arbo tests `if ${B}`. It adds `B` to the context and asks the tool
   for `B`.
4. The tool asks arbo for the values of `B.default`.
5. arbo tests `if ${A}`. It adds `A` to the context and asks the tool
   for `A`.
6. The tool asks arbo for the values of `A.default`. No condition is
   around the line, so the result is `1`, and `A` is `1`.
7. `if ${A}` is true. `B.default` gives `1`, so `B` is `1`.
8. `if ${B}` is true. `C.default` gives `10`, so `C` is `10`.

This file has a loop:

```
A {
	if ${B}
		default 1
	endif
}
B {
	if ${A}
		default 1
	endif
}
```

The value of `A` needs `B`, and the value of `B` needs `A`. When the
tool needs `A`, arbo tests `if ${B}`, then `if ${A}`, and then
`if ${B}` again. This `${B}` is already in the context, so arbo reports
a loop: `loop: B -> A -> B`.

### Example: a forced value

In Kconfig, the line `select T` in the option `X` forces `T` to `y`
when `X` is `y`. The line is in `X`, so a tool must search all options
for the ones that select `T`. In arbo, a file writes the forced value
at `T`:

```
X {
	type bool
}
if ${X}
	T.force 1
endif
```

- Lines with the same path are the same node, so any file can add a
  value to `T`.
- For the value of `T`, the tool first asks arbo for the values of
  `T.force`. arbo tests only the conditions around these lines. If a
  line is kept, `T` has its value. If not, `T` has the value from the
  user or its default.
- The line is outside the block of `X`. In the block, it would name
  the node `X.T.force`.
- The forced value is not the plain value `T 1`. The plain value of an
  option is its config value, as `FREERTOS_HZ 100` in the
  [Example](#example). A forced value wins over the config value, so
  it has a name of its own.

## Grammar

The grammar uses the notation of the XML 1.0 specification, section 6.
`?` is optional, `*` is zero or more, `+` is one or more, `|` is a
choice, and `A - B` is A but not B. `[...]` is one byte from the set,
and `[^...]` one byte that is not in the set. `#x9` is the tab byte,
`#x20` the space and `#x0` the NUL byte.

### Lines

One line, without its line end:

```
line       ::= S* (statement (S+ comment | S*) | comment | text)?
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
level      ::= plain | '"' (qchar | escape)+ '"'
plain      ::= ([A-Za-z0-9] | '_' | '-')+

word       ::= ((wchar - '#') | part) (wchar | part)*
part       ::= escape | lookup | string
wchar      ::= [^#x20#x9"'\${}#x0]
string     ::= '"' (qchar | escape | lookup)* '"'
qchar      ::= [^"\$#x0]
escape     ::= '\' [^A-Za-z0-9#x0]
lookup     ::= '${' plain ('.' plain)* '}'

S          ::= #x20 | #x9
```

- The first word of a line is the longest match of `name`. It is a
  keyword only when the whole match is `if`, `elif`, `else` or `endif`,
  and reserved only when the whole match is `elseif` or `elsif`. No
  statement starts with a reserved word, so such a line is an error.
- In `text`, one space right after `|` is not part of the text.

### Expressions

```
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

### Files

A file is a list of items, and an item is made of lines. Here
`value-line` is a line with a `value`, `text-line` a line with a `text`,
and so on.

```
file       ::= item*
item       ::= value-line text-line*
             | block-line item* end-line
             | if-line item* (elif-line item*)* (else-line item*)? endif-line
```

- Empty lines and comment lines can be between any two lines, but not
  before a text line.
- Text lines follow only a value line without words.

## Not decided yet

- Reading another file from a file, as `source` does in Kconfig.
- Continuing a long line on the next line.
