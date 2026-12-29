#ifndef ARBO_H
#define ARBO_H

#include <stddef.h>
#include <stdint.h>

#include "bazo/compiler/compiler.h"
#include "bazo/error/error.h"
#include "bazo/list/list.h"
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
 * @ARBO_E2BIG:        Argument list too long.
 * @ARBO_ENOEXEC:      Exec format error.
 * @ARBO_EAGAIN:       Resource temporarily unavailable.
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
	ARBO_E2BIG = BAZO_E2BIG,
	ARBO_ENOEXEC = BAZO_ENOEXEC,
	ARBO_EAGAIN = BAZO_EAGAIN,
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
 * define ARBO_MAX_DEPTH - Limit for the nesting of `if` and of `(`.
 *
 * At most this many `if` statements can be inside each other, also when
 * some of them are around an `include` line. The same limit holds for `(`
 * and `!` inside each other in one expression.
 */
#define ARBO_MAX_DEPTH 64

/**
 * define ARBO_MAX_LOOKUPS - Limit for lookups that need each other.
 *
 * At most this many lookups can be in one context: a lookup whose value
 * needs a second lookup, whose value needs a third one, and so on.
 */
#define ARBO_MAX_LOOKUPS 100

/*
 * arbo works with three trees:
 *
 * 1. The items are the lines of one file. arbo_parse_text() makes them
 *    from a text. An `include` is one item: no other file is read.
 * 2. The nodes are the names with their lines. arbo_expand_items() makes
 *    them from the items. It puts the lines of the included files in place.
 * 3. The final nodes have only values: no conditions and no lookups.
 *    arbo_eval_nodes() makes them from the nodes.
 *
 * Each tree has its own memory. A change of one tree does not change
 * another one, and a tree can be freed while the other ones stay.
 */

struct arbo_branch;
struct arbo_ctx;
struct arbo_expr;
struct arbo_included;
struct arbo_node;
struct arbo_piece;

/**
 * enum arbo_kind - What an item is.
 * @ARBO_FILE:    A file. Its items are the lines of the file.
 * @ARBO_VALUE:   A value line `name word ...`, with its text lines.
 * @ARBO_BLOCK:   A block, from `name {` to `}`, with the items in it.
 * @ARBO_IF:      An `if` statement, from `if` to `endif`. Its items are its
 *                branches.
 * @ARBO_BRANCH:  An `if`, `elif` or `else` line, with the items after it.
 * @ARBO_INCLUDE: An `include` line.
 * @ARBO_COMMENT: A comment line.
 * @ARBO_BLANK:   An empty line, or a row of empty lines.
 */
enum arbo_kind {
	ARBO_FILE,
	ARBO_VALUE,
	ARBO_BLOCK,
	ARBO_IF,
	ARBO_BRANCH,
	ARBO_INCLUDE,
	ARBO_COMMENT,
	ARBO_BLANK
};

/**
 * struct arbo_item - A part of a file: a line, with the items inside it.
 * @kind:      What the item is.
 * @parent:    The item that holds this one. NULL in a file.
 * @link:      The link of the item in @items of @parent. Not used in a file.
 * @items:     The items in a file, a block, a branch or an `if`, in the
 *             order of the lines.
 * @nr_items:  Number of items in @items.
 * @file:      The file that the item is in. In a file: the file itself.
 * @name:      In a file: its name. In a value and in a block: the name, as
 *             it is written in the file. NULL in the other items.
 * @nr_levels: Number of levels in the name of a value or a block.
 * @words:     In a value: the words, followed by NULL. NULL when a word has
 *             a lookup. In an include: the path, as the only word.
 * @nr_words:  Number of strings in @words.
 * @is_text:   In a value: 1 when its one word is written as text lines.
 * @expr:      In a branch: the expression of `if` or `elif`. NULL in
 *             `else` and in the other items.
 * @comment:   In a comment: its text, without `#`.
 * @lineno:    Number of the line in the text that was parsed. 0 in an item
 *             that a program added.
 * @pieces:    For arbo: the words as they are written.
 * @nr_pieces: For arbo: number of elements in @pieces.
 * @cond:      For arbo: the expression of a branch.
 * @mem:       For arbo: the memory of @words, or of @expr.
 * @flags:     For arbo: how a comment is written.
 *
 * An item tree is the text of one file: the top item is the file, which has
 * the kind ARBO_FILE and no @parent.
 */
struct arbo_item {
	enum arbo_kind kind;
	struct arbo_item *parent;
	struct bazo_list link;
	struct bazo_list items;
	size_t nr_items;
	struct arbo_item *file;
	const char *name;
	size_t nr_levels;
	const char **words;
	size_t nr_words;
	int is_text;
	const char *expr;
	const char *comment;
	size_t lineno;
	struct arbo_piece *pieces;
	size_t nr_pieces;
	const struct arbo_expr *cond;
	void *mem;
	unsigned flags;
};

/**
 * struct arbo_file - A file of a node tree. It is the place of its lines.
 * @name:   Name of the file.
 * @from:   The file with the `include` line, or NULL when no `include` line
 *          gave the file: the first file, and the @file of arbo_set_value().
 * @lineno: Number of the `include` line in @from. 0 when a program added
 *          this line.
 * @nr:     For arbo: its number in the tree, counted from 0.
 *
 * A file that is included at more than one place has a struct arbo_file for
 * each place.
 */
struct arbo_file {
	const char *name;
	const struct arbo_file *from;
	size_t lineno;
	size_t nr;
};

/**
 * struct arbo_line - A value line, or the first line of a block, in a node.
 * @link:      The link in @values or in @blocks of the node.
 * @file:      The file with the line.
 * @lineno:    Number of the line in the file. 0 when a program added it.
 * @words:     A value line: the words, followed by NULL. NULL when a word
 *             has a lookup: arbo_eval() gives the words of such a line.
 * @nr_words:  Number of strings in @words.
 * @is_text:   A value line: 1 when its one word is written as text lines.
 * @branch:    For arbo: the branch of the `if` around the line, or NULL.
 * @pieces:    For arbo: the words as they are written.
 * @nr_pieces: For arbo: number of elements in @pieces.
 */
struct arbo_line {
	struct bazo_list link;
	const struct arbo_file *file;
	size_t lineno;
	const char *const *words;
	size_t nr_words;
	int is_text;
	const struct arbo_branch *branch;
	const struct arbo_piece *pieces;
	size_t nr_pieces;
};

/**
 * struct arbo_node - A node of a tree.
 * @name:        The last level of the path. Empty in the root.
 * @parent:      The node above, or NULL in the root.
 * @link:        The link of the node in @children of @parent.
 * @children:    The nodes below, in the order of their first line.
 * @nr_children: Number of nodes in @children.
 * @values:      The value lines of the node (struct arbo_line), in the
 *               order of the lines.
 * @nr_values:   Number of lines in @values.
 * @blocks:      The first lines of the blocks of the node (struct
 *               arbo_line).
 * @nr_blocks:   Number of lines in @blocks.
 * @index:       For arbo: the children by name.
 * @included:    For arbo: the files that are included in the node.
 * @nr:          For arbo: the number of the node in its tree.
 *
 * A node tree has all lines, also the ones in a branch that is false:
 * arbo_eval() tells which value lines count. In a final tree of
 * arbo_eval_nodes(), every line counts and has its @words.
 */
struct arbo_node {
	const char *name;
	struct arbo_node *parent;
	struct bazo_list link;
	struct bazo_list children;
	size_t nr_children;
	struct bazo_list values;
	size_t nr_values;
	struct bazo_list blocks;
	size_t nr_blocks;
	struct bazo_smap index;
	struct arbo_included *included;
	size_t nr;
};

/**
 * ARBO_FOR_EACH_ITEM() - Loop over the items in an item.
 * @item:   Variable of the type `struct arbo_item *`. It is the item in
 *          each round.
 * @parent: The file, the block, the branch or the `if` statement.
 *
 * The loop does not go into the items. The body must not remove or move
 * @item: for that, see arbo_next(). When the loop ends without a break,
 * @item is NULL.
 */
#define ARBO_FOR_EACH_ITEM(item, parent) \
	BAZO_LIST_FOR_EACH_ENTRY(item, &(parent)->items, struct arbo_item, \
				 link)

/**
 * ARBO_FOR_EACH_VALUE() - Loop over the value lines of a node.
 * @line: Variable of the type `struct arbo_line *`. It is the value line in
 *        each round.
 * @node: The node. Not NULL.
 *
 * When the loop ends without a break, @line is NULL.
 */
#define ARBO_FOR_EACH_VALUE(line, node) \
	BAZO_LIST_FOR_EACH_ENTRY(line, &(node)->values, struct arbo_line, link)

/**
 * ARBO_FOR_EACH_BLOCK() - Loop over the first lines of the blocks of a node.
 * @line: Variable of the type `struct arbo_line *`. It is the first line of
 *        a block in each round.
 * @node: The node. Not NULL.
 *
 * When the loop ends without a break, @line is NULL.
 */
#define ARBO_FOR_EACH_BLOCK(line, node) \
	BAZO_LIST_FOR_EACH_ENTRY(line, &(node)->blocks, struct arbo_line, link)

/**
 * ARBO_FOR_EACH_CHILD() - Loop over the nodes directly under a node.
 * @child: Variable of the type `struct arbo_node *`. It is the node below
 *         in each round.
 * @node:  The node above. Not NULL.
 *
 * When the loop ends without a break, @child is NULL.
 */
#define ARBO_FOR_EACH_CHILD(child, node) \
	BAZO_LIST_FOR_EACH_ENTRY(child, &(node)->children, struct arbo_node, \
				 link)

/**
 * arbo_first() - Get the first item in an item.
 * @parent: A file, a block, a branch or an `if` statement.
 *
 * Return: the first item of @parent->items, or NULL when there is none.
 */
static inline struct arbo_item *arbo_first(const struct arbo_item *parent)
{
	return BAZO_LIST_FIRST_ENTRY(&parent->items, struct arbo_item, link);
}

/**
 * arbo_last() - Get the last item in an item.
 * @parent: A file, a block, a branch or an `if` statement.
 *
 * Return: the last item of @parent->items, or NULL when there is none.
 */
static inline struct arbo_item *arbo_last(const struct arbo_item *parent)
{
	return BAZO_LIST_LAST_ENTRY(&parent->items, struct arbo_item, link);
}

/**
 * arbo_next() - Get the item after an item.
 * @item: An item that is not a file.
 *
 * For example, arbo_add_value(item->parent, arbo_next(item), ...) adds a
 * line after @item. A loop that removes items reads the next item first.
 *
 * Return: the next item in the same parent, or NULL when @item is the last
 * one.
 */
static inline struct arbo_item *arbo_next(const struct arbo_item *item)
{
	return BAZO_LIST_NEXT_ENTRY(item, &item->parent->items,
				    struct arbo_item, link);
}

/**
 * arbo_prev() - Get the item before an item.
 * @item: An item that is not a file.
 *
 * Return: the previous item in the same parent, or NULL when @item is the
 * first one.
 */
static inline struct arbo_item *arbo_prev(const struct arbo_item *item)
{
	return BAZO_LIST_PREV_ENTRY(item, &item->parent->items,
				    struct arbo_item, link);
}

/**
 * arbo_parse_text() - Parse the text of an arbo file into items.
 * @name: Name of the file, for the messages. The items have a copy.
 * @buf:  The text. It may be NULL when @len is 0.
 * @len:  Number of bytes in @buf.
 * @node: Path of a node, as "site.blog": the result has only the lines in
 *        this node, as if they were the whole file. NULL for all lines.
 * @out:  Set to the file: the top item. Free it with arbo_free_items().
 * @msg:  Gets "name:line: message" at its end when the result is
 *        ARBO_EDATA. It may be NULL.
 *
 * Checks the syntax of every line, also in branches that are false later.
 * It does not test conditions, does not look up names and does not read the
 * file of an `include`.
 *
 * The lines in a node are the lines in all its blocks, and also a line such
 * as `site.blog.dir /srv`, which gets the name `dir`. The `if` statements
 * around them stay. The result has no items when the text has no such line.
 * To change a file, parse it with NULL: the result has no other lines.
 *
 * Return: 0, ARBO_EDATA for an error in the text, or ARBO_ENOMEM.
 */
int arbo_parse_text(const char *name, const char *buf, size_t len,
		    const char *node, struct arbo_item **out,
		    struct bazo_sbuf *msg) BAZO_MUST_CHECK;

/**
 * arbo_parse_file() - Read an arbo file and parse it into items.
 * @path: Path of the file. It is also the name of the file.
 * @node: Path of a node, or NULL for all lines, as in arbo_parse_text().
 * @out:  Set to the file, as in arbo_parse_text().
 * @msg:  Gets the message when the result is ARBO_EDATA, as in
 *        arbo_parse_text(). It may be NULL.
 *
 * Return: 0, ARBO_EDATA or ARBO_ENOMEM as in arbo_parse_text(), or the code
 * of the error when the file cannot be read, for example ARBO_ENOENT.
 */
int arbo_parse_file(const char *path, const char *node,
		    struct arbo_item **out, struct bazo_sbuf *msg)
	BAZO_MUST_CHECK;

/**
 * arbo_new_items() - Make a file without lines.
 * @name: Name of the file. The items have a copy.
 * @out:  Set to the file, as in arbo_parse_text().
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_new_items(const char *name, struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_free_items() - Free a file with all its items.
 * @file: The top item, or NULL.
 */
void arbo_free_items(struct arbo_item *file);

/**
 * arbo_expand_items() - Make a node tree from the items of a file.
 * @file: The file. It does not change.
 * @dirs: Directories for `include`, and NULL at the end. arbo looks for a
 *        file next to the file with the line first, and then in these. It
 *        may be NULL.
 * @out:  Set to the root. Free it with arbo_free_nodes().
 * @msg:  Gets "file:line: message" at its end when the result is
 *        ARBO_EDATA. For a line of an included file, each `include` that
 *        led to it adds a line "  included from file:line". It may be NULL.
 *
 * The lines of an included file go to the place of the `include` line. In an
 * `if`, they count only when the `if` is true. An `include` line adds
 * nothing in two cases:
 *
 * - Its block has the file from another line in the same `if`. Under another
 *   `if`, the lines of the file are there again.
 * - Its block gets the lines of this file now: the line is in the file, or
 *   in one that the file includes.
 *
 * A block that includes its own file is not added to itself.
 *
 * It does not test conditions and does not look up names. So it reads every
 * file, and it is an error when one cannot be read. Each file is read once.
 *
 * Two calls with the same items make two trees, which have nothing in
 * common.
 *
 * Return: 0, ARBO_EDATA for an error in an included file or in an `include`
 * line, or ARBO_ENOMEM.
 */
int arbo_expand_items(const struct arbo_item *file, const char *const *dirs,
		      struct arbo_node **out, struct bazo_sbuf *msg)
	BAZO_MUST_CHECK;

/**
 * arbo_free_nodes() - Free a node tree.
 * @root: The root of a tree from arbo_expand_items() or arbo_eval_nodes(),
 *        or NULL.
 */
void arbo_free_nodes(struct arbo_node *root);

/**
 * arbo_child() - Find a node directly under a node.
 * @node: The node above, or NULL.
 * @name: The name of the child: one level of a path.
 *
 * Return: the node, or NULL when @node is NULL or has no such child.
 */
struct arbo_node *arbo_child(const struct arbo_node *node, const char *name);

/**
 * arbo_find() - Find a node by its path.
 * @from: The node where the path starts, for example the root, or NULL.
 * @path: The path, as it is written in a file: levels with dots between
 *        them, as "program.edit.sources".
 *
 * Return: the node, or NULL when @from is NULL, when there is no such
 * node, or when @path is not a valid name.
 */
struct arbo_node *arbo_find(const struct arbo_node *from, const char *path);

/**
 * arbo_path() - Add the path of a node to a buffer.
 * @node: The node.
 * @sb:   The buffer. On an error, it does not change.
 *
 * The path is written as in an arbo file: the levels with dots between
 * them. The path of the root is empty. arbo_find() takes the path that
 * arbo_path() writes.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_path(const struct arbo_node *node, struct bazo_sbuf *sb)
	BAZO_MUST_CHECK;

/**
 * arbo_in_same_if() - Is a line in the `if`s of another line?
 * @line:  A line of a node tree.
 * @other: Another line of the same tree.
 *
 * Return: 1 when each `if` around @line is also around @other, in the same
 * branch, or when @line is in no `if`. So @line counts each time when @other
 * counts. Else 0.
 */
int arbo_in_same_if(const struct arbo_line *line,
		    const struct arbo_line *other);

/**
 * arbo_copy_node() - Copy a node into another node of its tree.
 * @node:   The node. It does not change.
 * @parent: The node that gets the copy.
 * @name:   The name of the copy: one level, without a dot. @parent has no
 *          node with this name.
 * @line:   A line of the tree: the copy is in the same `if`s. NULL: it is in
 *          no `if`.
 * @out:    Set to the copy. It may be NULL.
 *
 * The copy has all lines of @node and of the nodes under it, and their
 * `if`s. A name in it is searched from the copy, as if the lines were in
 * @parent in the file. Each line has the place of its line in the files, for
 * the messages.
 *
 * Return: 0, ARBO_ENOMEM, or ARBO_EINVAL when @name is not a valid name or
 * @parent has it already, when the nodes are not in the same tree, when the
 * copy would be inside @node, or when more than ARBO_MAX_DEPTH `if`s would be
 * inside each other.
 */
int arbo_copy_node(const struct arbo_node *node, struct arbo_node *parent,
		   const char *name, const struct arbo_line *line,
		   struct arbo_node **out) BAZO_MUST_CHECK;

/**
 * arbo_remove_node() - Remove a node from its tree.
 * @node: The node. It is not the root.
 *
 * All its lines and the nodes under it are removed too. The memory is freed
 * with the tree.
 */
void arbo_remove_node(struct arbo_node *node);

/**
 * arbo_set_value() - Give a node of a node tree one value.
 * @parent: The node where the path @name starts, for example the root.
 * @name:   The name, as it is written in a file, for example "flags" or
 *          "cc.flags". A node that is not in the tree is added.
 * @text:   The value, as it is written in a file after the name. It can have
 *          several words, quotes and lookups.
 * @file:   The place of the value in the messages, for example the name of a
 *          file or "the command line".
 * @lineno: Number of the line in @file, or 0 for a place without lines.
 *
 * The value takes the place of all value lines of the node, also of the ones
 * in an `if`. The nodes under it stay.
 *
 * Return: 0, ARBO_EINVAL when @name or @text is not valid, or ARBO_ENOMEM.
 * On an error, the values do not change.
 */
int arbo_set_value(struct arbo_node *parent, const char *name,
		   const char *text, const char *file, size_t lineno)
	BAZO_MUST_CHECK;

/**
 * arbo_get_words() - Get the words of a value line as they are written.
 * @line:  The value line.
 * @words: Gets the words at its end. On an error, it does not change.
 *
 * A word has its lookups in it, as `${dir}/log.txt`. So a program can read a
 * line of a node tree before the evaluation. A word is written as between
 * quotes, but without the quotes: `"`, `\` and the `$` of a `${` that is no
 * lookup have a `\` before them, and a newline is `\n`. arbo_set_value()
 * gives the same word for this text in quotes.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_get_words(const struct arbo_line *line, struct bazo_svec *words)
	BAZO_MUST_CHECK;

/**
 * arbo_add_items() - Parse lines of arbo text and add them at a place.
 * @parent: The file, the block or the branch that gets the items.
 * @before: An item of @parent: the new items go before it. NULL: they go
 *          to the end of @parent.
 * @buf:    The text: whole lines, as in a file. A block and an `if` that
 *          start in it also end in it. It may be NULL when @len is 0.
 * @len:    Number of bytes in @buf.
 * @msg:    Gets the message when the result is ARBO_EDATA, as in
 *          arbo_parse_text(). It has the name of the file of @parent and
 *          the number of the line in @buf. It may be NULL.
 *
 * It adds everything that a file can have. So it also adds what the other
 * arbo_add functions cannot, for example a word with a lookup. The new
 * items have the @lineno 0. On an error, the items do not change.
 *
 * Return: 0, ARBO_EDATA for an error in the text, ARBO_EINVAL when @parent
 * cannot hold lines or @before is not in @parent, or ARBO_ENOMEM.
 */
int arbo_add_items(struct arbo_item *parent, struct arbo_item *before,
		   const char *buf, size_t len, struct bazo_sbuf *msg)
	BAZO_MUST_CHECK;

/**
 * arbo_add_value() - Add a value line.
 * @parent: The file, the block or the branch that gets the line.
 * @before: An item of @parent: the new line goes before it. NULL: it goes
 *          to the end of @parent.
 * @name:   The name, as it is written in a file, for example "sources" or
 *          "program.edit.sources". The names of the blocks around @parent
 *          come before it. A level has only letters, digits and `_`. A
 *          name that is only a keyword, such as "if", is not valid.
 * @words:  The words of the value. A word is plain text: arbo writes the
 *          quotes and the escapes that it needs, and "${x}" is not a
 *          lookup. It may be NULL when @nr is 0.
 * @nr:     Number of strings in @words.
 * @out:    Set to the new item. It may be NULL.
 *
 * On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL when @name is not a valid name, when @parent
 * cannot hold items or when @before is not in @parent, or ARBO_ENOMEM.
 */
int arbo_add_value(struct arbo_item *parent, struct arbo_item *before,
		   const char *name, const char *const *words, size_t nr,
		   struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_add_text() - Add a value line with text lines.
 * @parent: The file, the block or the branch that gets the line.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @name:   The name, as in arbo_add_value().
 * @text:   The text. A newline starts the next text line.
 * @out:    Set to the new item. It may be NULL.
 *
 * The value has one word, @text. It is written as text lines, also when
 * @text has only one line. On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL as in arbo_add_value(), or ARBO_ENOMEM.
 */
int arbo_add_text(struct arbo_item *parent, struct arbo_item *before,
		  const char *name, const char *text, struct arbo_item **out)
	BAZO_MUST_CHECK;

/**
 * arbo_add_block() - Add a block without lines.
 * @parent: The file, the block or the branch that gets the block.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @name:   The name, as in arbo_add_value().
 * @out:    Set to the new block. It may be NULL.
 *
 * On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL as in arbo_add_value(), or ARBO_ENOMEM.
 */
int arbo_add_block(struct arbo_item *parent, struct arbo_item *before,
		   const char *name, struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_add_if() - Add an `if` statement with one branch.
 * @parent: The file, the block or the branch that gets the statement.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @expr:   The expression, as it is written in a file after `if`, for
 *          example "${os} eq \"linux\"". It has no newline. arbo_quote()
 *          writes a string for it.
 * @out:    Set to the `if` branch, which takes the lines. Its @parent is
 *          the `if` statement. It may be NULL.
 *
 * On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL when @expr is not a valid expression, when
 * ARBO_MAX_DEPTH `if` statements are around @parent already, when @parent
 * cannot hold items or when @before is not in @parent, or ARBO_ENOMEM.
 */
int arbo_add_if(struct arbo_item *parent, struct arbo_item *before,
		const char *expr, struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_add_elif() - Add an `elif` branch to an `if` statement.
 * @cond: The `if` statement, or one of its branches.
 * @expr: The expression, as in arbo_add_if().
 * @out:  Set to the new branch. It may be NULL.
 *
 * The new branch goes after the other `elif` branches, before `else`. On
 * an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL when @expr is not a valid expression or @cond is
 * not an `if` statement or a branch, or ARBO_ENOMEM.
 */
int arbo_add_elif(struct arbo_item *cond, const char *expr,
		  struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_add_else() - Add the `else` branch to an `if` statement.
 * @cond: The `if` statement, or one of its branches.
 * @out:  Set to the new branch. It may be NULL.
 *
 * On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL when the statement has an `else` branch already
 * or @cond is not an `if` statement or a branch, or ARBO_ENOMEM.
 */
int arbo_add_else(struct arbo_item *cond, struct arbo_item **out)
	BAZO_MUST_CHECK;

/**
 * arbo_add_include() - Add an `include` line.
 * @parent: The file, the block or the branch that gets the line.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @path:   The path, as it is written after `include`. It is plain text:
 *          arbo writes the quotes that it needs.
 * @out:    Set to the new item. It may be NULL.
 *
 * The file is not read. On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL when @path is empty, when @parent cannot hold
 * lines or when @before is not in @parent, or ARBO_ENOMEM.
 */
int arbo_add_include(struct arbo_item *parent, struct arbo_item *before,
		     const char *path, struct arbo_item **out)
	BAZO_MUST_CHECK;

/**
 * arbo_add_comment() - Add a comment line.
 * @parent: The file, the block or the branch that gets the line.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @text:   The text, without `#`. It has no newline. Spaces, tabs and
 *          carriage returns at its end are dropped, as in a file.
 * @out:    Set to the new item. It may be NULL.
 *
 * The line is written as `# text`. On an error, the items do not change.
 *
 * Return: 0, ARBO_EINVAL when @text has a newline, when @parent cannot hold
 * items or when @before is not in @parent, or ARBO_ENOMEM.
 */
int arbo_add_comment(struct arbo_item *parent, struct arbo_item *before,
		     const char *text, struct arbo_item **out)
	BAZO_MUST_CHECK;

/**
 * arbo_add_blank() - Add an empty line.
 * @parent: The file, the block or the branch that gets the line.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @out:    Set to the new item. It may be NULL.
 *
 * arbo_write() writes at most one empty line in a row, and none at the
 * start or at the end of a file, a block or a branch. On an error, the
 * items do not change.
 *
 * Return: 0, ARBO_EINVAL when @parent cannot hold items or @before is not
 * in @parent, or ARBO_ENOMEM.
 */
int arbo_add_blank(struct arbo_item *parent, struct arbo_item *before,
		   struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_set_words() - Change the words of a value line.
 * @item:  The value line. On an error, it does not change.
 * @words: The new words, plain text as in arbo_add_value(). It may be
 *         NULL when @nr is 0.
 * @nr:    Number of strings in @words.
 *
 * A value with text lines keeps them when @nr is 1.
 *
 * Return: 0, ARBO_EINVAL when @item is not a value line, or ARBO_ENOMEM.
 */
int arbo_set_words(struct arbo_item *item, const char *const *words,
		   size_t nr) BAZO_MUST_CHECK;

/**
 * arbo_set_expr() - Change the expression of an `if` or `elif` branch.
 * @branch: The branch. On an error, it does not change.
 * @expr:   The new expression, as in arbo_add_if().
 *
 * Return: 0, ARBO_EINVAL when @expr is not a valid expression or @branch is
 * not an `if` or `elif` branch, or ARBO_ENOMEM.
 */
int arbo_set_expr(struct arbo_item *branch, const char *expr)
	BAZO_MUST_CHECK;

/**
 * arbo_set_comment() - Change the text of a comment line.
 * @item: The comment line. On an error, it does not change.
 * @text: The new text, as in arbo_add_comment().
 *
 * Return: 0, ARBO_EINVAL when @item is not a comment line or @text has a
 * newline, or ARBO_ENOMEM.
 */
int arbo_set_comment(struct arbo_item *item, const char *text)
	BAZO_MUST_CHECK;

/**
 * arbo_move() - Move an item, with the items in it, to another place.
 * @item:   The item: a value line, a block, an `if` statement, an include,
 *          a comment or an empty line.
 * @parent: The file, the block or the branch that gets the item. It can
 *          be in another file.
 * @before: An item of @parent: @item goes before it. NULL: it goes to the
 *          end of @parent.
 *
 * For example, arbo_add_if() and arbo_move() put a line under a new
 * condition. The item stays at its address. In another file, @item and the
 * items in it get the @lineno 0.
 *
 * The call needs no memory. On an error, the items do not change.
 *
 * Return: 0, or ARBO_EINVAL when @item is a file or a branch, when @parent
 * cannot hold items or is in @item, when @before is not in @parent, or when
 * the move puts more than ARBO_MAX_DEPTH `if` statements inside each other.
 */
int arbo_move(struct arbo_item *item, struct arbo_item *parent,
	      struct arbo_item *before) BAZO_MUST_CHECK;

/**
 * arbo_remove() - Remove an item, with the items in it, and free it.
 * @item: The item: a value line, a block, an `if` statement, a branch that
 *        is not the first one of its `if`, an include, a comment or an
 *        empty line. For a file, see arbo_free_items().
 *
 * Return: 0, or ARBO_EINVAL when @item is a file or the first branch of an
 * `if` statement. Then nothing changes.
 */
int arbo_remove(struct arbo_item *item) BAZO_MUST_CHECK;

/**
 * arbo_simplify() - Join the blocks and the conditions that say the same.
 * @item: The item. The items in it change, at every depth.
 *
 * It makes these changes, which keep what the lines mean:
 *
 * - Two `if` statements in a row with the same expressions become one.
 * - An `if` statement without `elif` and `else` goes away when it is in a
 *   branch with the same expression. Its lines stay. A block between the
 *   two stops this, because a lookup can depend on its block.
 * - Two blocks in a row with the same name become one.
 *
 * Two items are in a row when no line is between them, also no comment
 * and no empty line.
 *
 * It assumes that an expression has the same value at every line of one
 * block. This holds when the value of a name depends only on the name and
 * on the block where `${name}` is written.
 *
 * An evaluation gives the same values in the same order, before and after.
 * When statements with `elif` or `else` are joined, lines of different
 * branches change places.
 *
 * An `if` statement or a block that goes away is freed, with its branches.
 * The other items stay at their addresses. The call needs no memory, so it
 * cannot fail.
 */
void arbo_simplify(struct arbo_item *item);

/**
 * arbo_write() - Add the text of an item to a buffer.
 * @item: A file: the result is the text of the whole file. Another item:
 *        the result is its lines and the lines of the items in it. A
 *        branch is not valid.
 * @sb:   The buffer. On an error, it does not change.
 *
 * The text has one form for every tree: a tab for each block and each
 * branch around a line, one space between words, quotes only where they
 * are needed or where the file had them, and at most one empty line in a
 * row. arbo_parse_text() of the text of a file gives the same items again.
 *
 * Return: 0, ARBO_EINVAL when @item is a branch, or ARBO_ENOMEM.
 */
int arbo_write(const struct arbo_item *item, struct bazo_sbuf *sb)
	BAZO_MUST_CHECK;

/**
 * arbo_write_file() - Write the items of a file to a file on the disk.
 * @file: The file: the top item.
 * @path: Path of the file on the disk. It is replaced when it exists.
 *
 * Return: 0, ARBO_EINVAL when @file is not a file, ARBO_ENOMEM, or the code
 * of the error when the file cannot be written, for example ARBO_EACCES.
 */
int arbo_write_file(const struct arbo_item *file, const char *path)
	BAZO_MUST_CHECK;

/**
 * arbo_quote() - Add text to a buffer as a string in quotes.
 * @text: The text.
 * @sb:   The buffer. On an error, it does not change.
 *
 * Writes `"`, @text and `"`. In @text, `"`, `\` and the `$` of `${` get
 * `\` before them. A newline, a carriage return and a tab are written as
 * `\n`, `\r` and `\t`. Use it for text in an expression, or in a line for
 * arbo_add_items().
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_quote(const char *text, struct bazo_sbuf *sb) BAZO_MUST_CHECK;

/**
 * enum arbo_use - How arbo uses the value of a lookup.
 * @ARBO_TEXT:    As text: in a word, in a string in quotes, and next to
 *                `eq` or `ne`.
 * @ARBO_NUMBER:  As a number: `${name}` is tested as true or false, or it
 *                is next to `==`, `!=`, `<`, `>`, `<=` or `>=`. A value that
 *                is not an integer is an error.
 * @ARBO_DEFINED: Not at all: `defined ${name}` asks only if there is a
 *                value. arbo does not use the words, and ARBO_ENOENT is not
 *                an error.
 */
enum arbo_use {
	ARBO_TEXT,
	ARBO_NUMBER,
	ARBO_DEFINED
};

/**
 * typedef arbo_lookup_fn - Give the value of a name.
 * @ctx:   The context of this lookup. Pass it to every arbo function that
 *         the function calls.
 * @name:  The name, as it is written in `${name}`, without the `.` and the
 *         `^` at its start. These only set @from of the context. It can
 *         have `*`, `**` and more `^` in it, see arbo_lookup_default().
 * @value: The function adds the words of the value at its end. It may
 *         hold other words already.
 * @data:  @data of the context.
 *
 * The function can call arbo_lookup_default() for a name that it does not
 * handle itself.
 *
 * The value can depend on @name, and on @use, @block, @from, @file and
 * @lineno of the context. It must not depend on @up or @depth, because
 * arbo_eval_nodes() evaluates each node only once.
 *
 * Return: 0, ARBO_ENOENT when it does not know @name, ARBO_EDATA when it
 * has written a message with arbo_error(), or another ARBO_E* code.
 */
typedef int arbo_lookup_fn(const struct arbo_ctx *ctx,
			   const char *name, struct bazo_svec *value,
			   void *data);

/**
 * struct arbo_ctx - The context of an evaluation.
 * @lookup: Gives the values of the names. NULL: arbo searches the tree for
 *          each name, as arbo_lookup_default() does.
 * @data:   Passed to @lookup.
 * @msg:    Gets the message when a result is ARBO_EDATA. It may be NULL.
 * @up:     The context that this lookup was made in. NULL in the context
 *          of the program.
 * @name:   The name that is looked up, without the `.` and the `^` at its
 *          start. NULL in the context of the program.
 * @use:    How arbo uses the value of @name.
 * @block:  The node that has the `${name}` in it. For a value line, it is
 *          the node above the node of the line. For a condition, it is the
 *          node of the block around the `if`, or the root. NULL when the
 *          program asked for @name without a node.
 * @from:   The node where the search for @name starts. For `${name}`, it is
 *          @block, and for `${.name}` the root. Each `^` of `${^name}` starts
 *          one node higher. NULL above the root, and when @block is NULL.
 * @file:   The file where `${name}` is written, or NULL.
 * @lineno: The line where `${name}` is written. 0 when the program asked
 *          for @name, or added the line.
 * @depth:  Number of lookups in the context.
 * @final:  For arbo: the final tree that arbo_eval_nodes() makes, or NULL.
 *
 * The program makes a context with ARBO_CTX_INIT and passes it to an
 * evaluation. For each lookup, arbo makes a new context under it and
 * passes it to @lookup. So @up leads from a lookup to the lookups that
 * wait for it.
 *
 * A lookup is a loop when one of these lookups has the same @name and the
 * same @from, and was asked with the same @lookup and @data: then the value
 * of @name needs itself. arbo reports a loop as an error.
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
	const struct arbo_node *from;
	const struct arbo_file *file;
	size_t lineno;
	size_t depth;
	struct arbo_final *final;
};

/**
 * ARBO_CTX_INIT() - Initializer for the context of a program.
 * @fn:  The lookup function, or NULL for the search in the tree.
 * @arg: Passed to @fn.
 * @buf: struct bazo_sbuf pointer for the messages, or NULL.
 */
#define ARBO_CTX_INIT(fn, arg, buf) \
	{ .lookup = (fn), .data = (arg), .msg = (buf) }

/**
 * arbo_ctx_init() - Make the context of a program.
 * @ctx:    The context.
 * @lookup: The lookup function, or NULL for the search in the tree.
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
 * arbo_eval_nodes() - Evaluate a node tree into a final tree.
 * @root: The root of the node tree. It does not change.
 * @ctx:  The context, as in arbo_eval().
 * @out:  Set to the root of the final tree. Free it with arbo_free_nodes().
 *
 * The final tree has the kept lines, with their @words after the lookups. A
 * node of @root without a kept line is in it only when a node under it has
 * one. The nodes have the same order as in @root, and each line has the
 * place of its line in the files.
 *
 * Each node is evaluated only once, also when many lines use its value.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * ARBO_EINVAL when @root is not a root, or the code of the lookup function.
 */
int arbo_eval_nodes(const struct arbo_node *root, const struct arbo_ctx *ctx,
		    struct arbo_node **out) BAZO_MUST_CHECK;

/**
 * arbo_write_nodes() - Add the text of a final tree to a buffer.
 * @node: The root, or another node of the tree: then the result has only
 *        the lines of this node and of the nodes under it.
 * @sb:   The buffer. On an error, it does not change.
 *
 * Each value line has the whole name, as "site.blog.dir /srv". The lines are
 * in the order of the nodes, which can be another one than in the files.
 * arbo_parse_text() and arbo_expand_items() of the text give the same nodes
 * again.
 *
 * Return: 0, ARBO_EINVAL when a line is in an `if`, because the tree is not
 * a final tree, or ARBO_ENOMEM.
 */
int arbo_write_nodes(const struct arbo_node *node, struct bazo_sbuf *sb)
	BAZO_MUST_CHECK;

/**
 * arbo_lookup() - Ask for the value of a name, as `${name}` does.
 * @ctx:   The context: the one of the program, or the one that the lookup
 *         function got.
 * @from:  The node where the search for @name starts, for example the
 *         root of the tree. It may be NULL.
 * @name:  The name, as it is written in `${name}`, with all its `.`, `^`
 *         and `*`.
 * @use:   How the caller uses the value.
 * @value: Gets the words of the value at its end. On an error, it does not
 *         change.
 *
 * Calls the lookup function of @ctx with a new context under @ctx. Without
 * a lookup function, it searches the tree, as arbo_lookup_default() does.
 * A loop is an error, see struct arbo_ctx.
 *
 * With ARBO_DEFINED, @value does not change. The result is 0 when there is a
 * value, and ARBO_ENOENT without a message when not. With another @use, an
 * unknown name is ARBO_EDATA.
 *
 * Return: 0, ARBO_ENOENT only with ARBO_DEFINED, ARBO_EDATA with a message in
 * @msg of the context, ARBO_ENOMEM, or the code of the lookup function.
 */
int arbo_lookup(const struct arbo_ctx *ctx, const struct arbo_node *from,
		const char *name, enum arbo_use use, struct bazo_svec *value)
	BAZO_MUST_CHECK;

/**
 * arbo_lookup_default() - Search the tree for the value of a name.
 * @ctx:   The context that the lookup function got.
 * @name:  The name that the function got, or another one, as "flags",
 *         "cc.path" or "site.*.dir". It does not start with `.`.
 * @value: Gets the words of the value at its end. On an error, it does not
 *         change.
 *
 * This is the lookup of a context without a lookup function. A lookup
 * function calls it for a name that it does not handle itself.
 *
 * It starts at @from of @ctx and goes step by step through @name: `x.` goes
 * down to the child x, `*.` down to each child, `**.` to the node itself and
 * to all nodes below it, and `^` goes up. The last step has no `.` after it.
 * A node is not there when all lines in it and below it are in false
 * branches.
 *
 * Without a star, the steps lead to one node, and its kept value lines give
 * the value. When it has none, the same steps are done from the node above
 * @from, and so on up to the root.
 *
 * A star gives a list: the words of all nodes where the steps lead to, in the
 * order of the tree, each node only once. The list can be empty. Only the
 * steps before the first star are done again from the nodes above @from.
 *
 * A kept value line without words is a value too, one with no words.
 *
 * When @use of @ctx is ARBO_DEFINED, it evaluates no value, and @value does
 * not change. Then a list without any value is ARBO_ENOENT too.
 *
 * Return: 0, ARBO_ENOENT when there is no value, ARBO_EDATA with a message in
 * @msg of the context, ARBO_ENOMEM, or the code of the lookup function.
 */
int arbo_lookup_default(const struct arbo_ctx *ctx, const char *name,
			struct bazo_svec *value) BAZO_MUST_CHECK;

/**
 * arbo_error() - Write the message of an error in a lookup function.
 * @ctx: The context that the lookup function got.
 * @fmt: printf() format of the message.
 * @...: Arguments for @fmt.
 *
 * Adds "file:line: message" to @msg of the context, with the place where
 * `${name}` is written, and the lines for the includes, as in
 * arbo_expand_items(). The place is only "file" for a line that a program
 * added. When the program asked for the name, the place is the one of the
 * nearest lookup above, or the message has no place.
 *
 * Return: ARBO_EDATA, for the lookup function to return. ARBO_ENOMEM, or
 * ARBO_EINVAL when vsnprintf() fails, when the message cannot be written.
 */
int arbo_error(const struct arbo_ctx *ctx, const char *fmt, ...)
	BAZO_PRINTF(2, 3);

#endif
