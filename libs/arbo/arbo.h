#ifndef ARBO_H
#define ARBO_H

#include <stddef.h>

#include "bazo/compiler/compiler.h"
#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"
#include "bazo/svec/svec.h"

/**
 * enum arbo_error - Error codes of arbo functions.
 * @ARBO_ENOMEM:       Cannot allocate memory.
 * @ARBO_EINVAL:       Invalid argument.
 * @ARBO_ENOENT:       No such file or directory. Also the code of a lookup
 *                    function for a name that it does not know.
 * @ARBO_EEXIST:       File exists.
 * @ARBO_EACCES:       Permission denied.
 * @ARBO_ENOTDIR:      Not a directory.
 * @ARBO_EISDIR:       Is a directory.
 * @ARBO_ENOTEMPTY:    Directory not empty.
 * @ARBO_ENAMETOOLONG: File name too long.
 * @ARBO_ELOOP:        Too many levels of symbolic links.
 * @ARBO_EMFILE:       Too many open files.
 * @ARBO_ENOSPC:       No space left on device.
 * @ARBO_EROFS:        Read-only file system.
 * @ARBO_EXDEV:        Invalid cross-device link.
 * @ARBO_EIO:          Input/output error.
 * @ARBO_EDATA:        Invalid data: an error in a file or in a value. The
 *                    function that returns it also gives a message.
 *
 * A function returns 0 on success and one of these codes on failure. The
 * values are negative and the same on every system.
 *
 * ARBO_EDATA is the only code that bazo does not have. Every other code
 * has the value and the meaning of the bazo code with the same name. So
 * arbo passes on the code of a bazo function as it is, and a lookup
 * function can do the same. ARBO_EDATA is -100, so that it stays apart
 * from the codes that bazo gets later.
 */
enum arbo_error {
	ARBO_ENOMEM = BAZO_ENOMEM,
	ARBO_EINVAL = BAZO_EINVAL,
	ARBO_ENOENT = BAZO_ENOENT,
	ARBO_EEXIST = BAZO_EEXIST,
	ARBO_EACCES = BAZO_EACCES,
	ARBO_ENOTDIR = BAZO_ENOTDIR,
	ARBO_EISDIR = BAZO_EISDIR,
	ARBO_ENOTEMPTY = BAZO_ENOTEMPTY,
	ARBO_ENAMETOOLONG = BAZO_ENAMETOOLONG,
	ARBO_ELOOP = BAZO_ELOOP,
	ARBO_EMFILE = BAZO_EMFILE,
	ARBO_ENOSPC = BAZO_ENOSPC,
	ARBO_EROFS = BAZO_EROFS,
	ARBO_EXDEV = BAZO_EXDEV,
	ARBO_EIO = BAZO_EIO,
	ARBO_EDATA = -100
};

/**
 * arbo_strerror() - Return the text of an error code.
 * @err: An ARBO_E* code.
 *
 * Return: a constant string. "Invalid data" for ARBO_EDATA, and the text
 * of bazo_strerror() for every other value: "Success" for 0, and "Unknown
 * error" for a value that is not a code.
 */
const char *arbo_strerror(int err);

/**
 * define ARBO_MAX_DEPTH - Limit for the nesting in a file.
 *
 * At most this many `if` statements can be open at one line of a file.
 * The same limit holds for `(` and `!` inside each other in one
 * expression.
 */
#define ARBO_MAX_DEPTH 64

/**
 * define ARBO_MAX_LOOKUPS - Limit for lookups that need each other.
 *
 * At most this many lookups can be in one context: a lookup whose value
 * needs a second lookup, whose value needs a third one, and so on.
 */
#define ARBO_MAX_LOOKUPS 100

struct arbo_ctx;
struct arbo_if;
struct arbo_node;
struct arbo_piece;

/**
 * struct arbo_line - A value line or a block line of a file.
 * @file:      Name of the file. The tree owns it.
 * @lineno:    Number of the line in the file. The first line is 1.
 * @node:      The node that the line names.
 * @block:     The node of the block that the line is in, or the root.
 * @is_block:  1 for a block line `name {`, 0 for a value line.
 * @words:     The words of the line, followed by NULL. NULL when a word
 *             has a lookup: then only an evaluation gives the words.
 * @nr_words:  Number of strings in @words.
 * @cond:      The `if` around the line, or NULL when there is none.
 * @branch:    For arbo: the branch of @cond that the line is in.
 * @pieces:    For arbo: the words as they are written.
 * @nr_pieces: For arbo: number of elements in @pieces.
 *
 * A line with a @cond counts only when an evaluation says so, also when
 * it has @words.
 */
struct arbo_line {
	const char *file;
	size_t lineno;
	struct arbo_node *node;
	struct arbo_node *block;
	int is_block;
	const char **words;
	size_t nr_words;
	struct arbo_if *cond;
	size_t branch;
	struct arbo_piece *pieces;
	size_t nr_pieces;
};

/**
 * struct arbo_node - A node of a tree.
 * @name:           The last level of the path. Empty in the root.
 * @parent:         The node above, or NULL in the root.
 * @children:       The nodes below, in the order of their first line. NULL
 *                  when there is none.
 * @nr_children:    Number of nodes in @children.
 * @values:         The value lines of the node, in the order of parsing.
 *                  NULL when there is none.
 * @nr_values:      Number of lines in @values.
 * @blocks:         The block lines `name {` of the node, in the order of
 *                  parsing. NULL when there is none.
 * @nr_blocks:      Number of lines in @blocks.
 * @index:          For arbo: the children by name.
 * @id:             For arbo: the number of the node in its tree.
 * @alloc_children: For arbo: number of slots in @children.
 * @alloc_values:   For arbo: number of slots in @values.
 * @alloc_blocks:   For arbo: number of slots in @blocks.
 *
 * A node stays at its address while its tree lives. @children, @values
 * and @blocks can move when a file is parsed.
 */
struct arbo_node {
	const char *name;
	struct arbo_node *parent;
	struct arbo_node **children;
	size_t nr_children;
	struct arbo_line **values;
	size_t nr_values;
	struct arbo_line **blocks;
	size_t nr_blocks;
	struct bazo_smap index;
	size_t id;
	size_t alloc_children;
	size_t alloc_values;
	size_t alloc_blocks;
};

/**
 * struct arbo - The tree of one or more arbo files.
 * @root:        The root node. Never NULL. The first parse gives the tree a
 *               root of its own, so read @root again after it.
 * @lines:       All value lines and block lines, in the order of parsing.
 *               NULL when there is none.
 * @nr_lines:    Number of lines in @lines.
 * @nodes:       For arbo: all nodes, in the order they were made.
 * @nr_nodes:    For arbo: number of nodes in @nodes.
 * @ifs:         For arbo: all `if` statements.
 * @nr_ifs:      For arbo: number of elements in @ifs.
 * @files:       For arbo: the file names.
 * @alloc_lines: For arbo: number of slots in @lines.
 * @alloc_nodes: For arbo: number of slots in @nodes.
 * @alloc_ifs:   For arbo: number of slots in @ifs.
 */
struct arbo {
	struct arbo_node *root;
	struct arbo_line **lines;
	size_t nr_lines;
	struct arbo_node **nodes;
	size_t nr_nodes;
	struct arbo_if **ifs;
	size_t nr_ifs;
	struct bazo_svec files;
	size_t alloc_lines;
	size_t alloc_nodes;
	size_t alloc_ifs;
};

/* The @root of every tree without nodes. Do not write to it. */
extern struct arbo_node arbo_empty;

/**
 * define ARBO_INIT - Initializer for an empty struct arbo.
 */
#define ARBO_INIT { .root = &arbo_empty, .files = BAZO_SVEC_INIT }

/**
 * arbo_init() - Make a tree empty, without freeing anything.
 * @t: The tree.
 *
 * Same as ARBO_INIT, for a tree that cannot use an initializer.
 */
void arbo_init(struct arbo *t);

/**
 * arbo_release() - Free the nodes and the lines, and make a tree empty.
 * @t: The tree.
 */
void arbo_release(struct arbo *t);

/**
 * arbo_parse() - Parse the text of an arbo file and add it to a tree.
 * @t:    The tree. On an error, its nodes and lines do not change.
 * @file: Name of the file, for the lines and for the message. The tree
 *        stores a copy.
 * @buf:  The text. It may be NULL when @len is 0.
 * @len:  Number of bytes in @buf.
 * @msg:  Gets "file:line: message" at its end when the result is
 *        ARBO_EDATA. It may be NULL.
 *
 * Checks the syntax of every line, also in branches that are false later.
 * It does not test conditions and does not look up names.
 *
 * Return: 0, ARBO_EDATA for an error in the text, or ARBO_ENOMEM.
 */
int arbo_parse(struct arbo *t, const char *file, const char *buf,
	       size_t len, struct bazo_sbuf *msg) BAZO_MUST_CHECK;

/**
 * arbo_parse_file() - Read an arbo file and add it to a tree.
 * @t:    The tree. On an error, its nodes and lines do not change.
 * @path: Path of the file.
 * @msg:  Gets "file:line: message" at its end when the result is
 *        ARBO_EDATA. It may be NULL.
 *
 * Return: 0, ARBO_EDATA for an error in the text, ARBO_ENOMEM, or the
 * code of the error when the file cannot be read, for example ARBO_ENOENT.
 */
int arbo_parse_file(struct arbo *t, const char *path,
		    struct bazo_sbuf *msg) BAZO_MUST_CHECK;

/**
 * arbo_child() - Find a node directly under a node.
 * @node: The node above, or NULL.
 * @name: One level of a path. It can have any characters.
 *
 * Return: the node, or NULL when @node is NULL or has no such child.
 */
struct arbo_node *arbo_child(const struct arbo_node *node, const char *name);

/**
 * arbo_find() - Find a node by its path.
 * @from: The node where the path starts, for example the root, or NULL.
 * @path: Levels with dots between them, as "component.spi_flash.src". A
 *        level has no quotes here, so it cannot have a dot. Use
 *        arbo_child() for such a level.
 *
 * Return: the node, or NULL when @from is NULL or there is no such node.
 */
struct arbo_node *arbo_find(const struct arbo_node *from, const char *path);

/**
 * arbo_path() - Add the path of a node to a buffer.
 * @node: The node.
 * @sb:   The buffer. On an error, it does not change.
 *
 * The path is written as in an arbo file: a level with other characters
 * than letters, digits, `_` and `-` is in quotes. The path of the root is
 * empty.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_path(const struct arbo_node *node, struct bazo_sbuf *sb)
	BAZO_MUST_CHECK;

/**
 * enum arbo_use - How arbo uses the value of a lookup.
 * @ARBO_TEXT:   As text: in a word, in a string in quotes, and next to
 *               `eq` or `ne`.
 * @ARBO_NUMBER: As a number: `${name}` is tested as true or false, or it
 *               is next to `==`, `!=`, `<`, `>`, `<=` or `>=`. A value that
 *               is not an integer is an error.
 */
enum arbo_use {
	ARBO_TEXT,
	ARBO_NUMBER
};

/**
 * typedef arbo_lookup_fn - Give the value of a name.
 * @ctx:   The context of this lookup. Pass it to every arbo function that
 *         the function calls.
 * @name:  The name, as it is written in `${name}`.
 * @value: The function adds the words of the value at its end. It may
 *         hold other words already.
 * @data:  @data of the context.
 *
 * Return: 0, ARBO_ENOENT when it does not know @name, ARBO_EDATA when it
 * has written a message with arbo_error(), or another ARBO_E* code.
 */
typedef int arbo_lookup_fn(const struct arbo_ctx *ctx,
			   const char *name, struct bazo_svec *value,
			   void *data);

/**
 * struct arbo_ctx - The context of an evaluation.
 * @lookup: Gives the values of the names. NULL when no name has a value.
 * @data:   Passed to @lookup.
 * @msg:    Gets the message when a result is ARBO_EDATA. It may be NULL.
 * @up:     The context that this lookup was made in. NULL in the context
 *          of the program.
 * @name:   The name that is looked up. NULL in the context of the program.
 * @use:    How arbo uses the value of @name.
 * @block:  The block where `${name}` is written: its node, or the root.
 *          NULL when the program asked for @name.
 * @file:   The file where `${name}` is written, or NULL.
 * @lineno: The line where `${name}` is written, or 0.
 * @depth:  Number of lookups in the context.
 *
 * The program makes a context with ARBO_CTX_INIT and passes it to an
 * evaluation. For each lookup, arbo makes a new context under it and
 * passes it to @lookup. So @up leads from a lookup to the lookups that
 * wait for it.
 *
 * A lookup is a loop when one of these lookups has the same @name and the
 * same @block, and was asked with the same @lookup and the same @data:
 * then the value of @name needs itself. arbo reports a loop as an error.
 *
 * A lookup function can pass on a copy of its context with another @lookup
 * or @data, for example to evaluate a node with other values. It must not
 * change the other fields.
 */
struct arbo_ctx {
	arbo_lookup_fn *lookup;
	void *data;
	struct bazo_sbuf *msg;
	const struct arbo_ctx *up;
	const char *name;
	enum arbo_use use;
	const struct arbo_node *block;
	const char *file;
	size_t lineno;
	size_t depth;
};

/**
 * ARBO_CTX_INIT() - Initializer for the context of a program.
 * @fn:  The lookup function, or NULL.
 * @arg: Passed to @fn.
 * @buf: struct bazo_sbuf pointer for the messages, or NULL.
 */
#define ARBO_CTX_INIT(fn, arg, buf) \
	{ .lookup = (fn), .data = (arg), .msg = (buf) }

/**
 * arbo_ctx_init() - Make the context of a program.
 * @ctx:    The context.
 * @lookup: The lookup function, or NULL.
 * @data:   Passed to @lookup.
 * @msg:    Buffer for the messages, or NULL.
 *
 * Same as ARBO_CTX_INIT(), for a context that cannot use an initializer.
 */
void arbo_ctx_init(struct arbo_ctx *ctx, arbo_lookup_fn *lookup,
		   void *data, struct bazo_sbuf *msg);

/**
 * struct arbo_value - One value of a node, after an evaluation.
 * @words: The words of the value, after the lookups.
 * @line:  The value line that gives the value.
 */
struct arbo_value {
	struct bazo_svec words;
	const struct arbo_line *line;
};

/**
 * struct arbo_values - The values of a node, after an evaluation.
 * @v:     The values, or NULL when @alloc is 0.
 * @nr:    Number of values.
 * @alloc: Number of slots in @v.
 */
struct arbo_values {
	struct arbo_value *v;
	size_t nr;
	size_t alloc;
};

/**
 * define ARBO_VALUES_INIT - Initializer for an empty struct arbo_values.
 */
#define ARBO_VALUES_INIT { .v = NULL, .nr = 0, .alloc = 0 }

/**
 * arbo_values_init() - Make values empty, without freeing anything.
 * @vals: The values.
 *
 * Same as ARBO_VALUES_INIT, for values that cannot use an initializer.
 */
void arbo_values_init(struct arbo_values *vals);

/**
 * arbo_values_release() - Free the values, and make them empty.
 * @vals: The values.
 */
void arbo_values_release(struct arbo_values *vals);

/**
 * arbo_eval() - Evaluate the value lines of one node.
 * @node: The node, or NULL for a node without value lines.
 * @ctx:  The context: the one of the program, or the one that the lookup
 *        function got.
 * @out:  Gets the values at its end, in the order of the lines. On an
 *        error, it does not change.
 *
 * For each value line of @node, it tests the conditions around the line.
 * It keeps a line of a true branch and does the lookups in its words. It
 * tests an `if` only once.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * or the code of the lookup function.
 */
int arbo_eval(const struct arbo_node *node, const struct arbo_ctx *ctx,
	      struct arbo_values *out) BAZO_MUST_CHECK;

/**
 * arbo_eval_one() - Evaluate a node that can have only one value.
 * @node:  The node, or NULL for a node without value lines.
 * @ctx:   The context, as in arbo_eval().
 * @words: Gets the words of the value at its end. On an error, it does not
 *         change.
 * @line:  Set to the value line that gives the value, or to NULL when no
 *         line is kept. It may be NULL.
 *
 * Like arbo_eval(), but two kept lines are an error.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * or the code of the lookup function.
 */
int arbo_eval_one(const struct arbo_node *node,
		  const struct arbo_ctx *ctx, struct bazo_svec *words,
		  const struct arbo_line **line) BAZO_MUST_CHECK;

/**
 * arbo_eval_tree() - Evaluate all lines of a tree.
 * @t:   The tree.
 * @ctx: The context, as in arbo_eval().
 * @out: Another tree. It gets the kept lines of @t, without conditions and
 *       lookups. On an error, its nodes and lines do not change.
 *
 * A node is in @out when a kept line names it or a node under it. In @out,
 * every value line has its @words.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * or the code of the lookup function.
 */
int arbo_eval_tree(const struct arbo *t,
		   const struct arbo_ctx *ctx, struct arbo *out)
	BAZO_MUST_CHECK;

/**
 * arbo_lookup() - Ask for the value of a name, as `${name}` does.
 * @ctx:   The context: the one of the program, or the one that the lookup
 *         function got.
 * @name:  The name.
 * @use:   How the caller uses the value.
 * @value: Gets the words of the value at its end. On an error, it does not
 *         change.
 *
 * Calls the lookup function of @ctx with a new context under @ctx. The
 * @block of the new context is NULL. A loop is an error, see struct arbo_ctx.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * or the code of the lookup function.
 */
int arbo_lookup(const struct arbo_ctx *ctx, const char *name,
		enum arbo_use use, struct bazo_svec *value)
	BAZO_MUST_CHECK;

/**
 * arbo_error() - Write the message of an error in a lookup function.
 * @ctx: The context that the lookup function got.
 * @fmt: printf() format of the message.
 * @...: Arguments for @fmt.
 *
 * Adds "file:line: message" to @msg of the context, with the place where
 * `${name}` is written. When the program asked for the name, the place
 * is the one of the nearest lookup above, or the message has no place.
 *
 * Return: ARBO_EDATA, for the lookup function to return. ARBO_ENOMEM, or
 * ARBO_EINVAL when vsnprintf() fails, when the message cannot be written.
 */
int arbo_error(const struct arbo_ctx *ctx, const char *fmt, ...)
	BAZO_PRINTF(2, 3);

#endif
