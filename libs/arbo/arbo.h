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

struct arbo_ctx;
struct arbo_expr;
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
 * @ARBO_INCLUDE: An `include` line. Its one item is the file that it names.
 *                It has no item when the line is in this file itself.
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
 * @kind:        What the item is.
 * @parent:      The item that holds this one. For an included file, this
 *               is the include. NULL in a file of @files of the tree.
 * @link:        The link of the item in @items of @parent, or in @files of
 *               the tree.
 * @items:       The list of the items in a file, a block or a branch, in
 *               the order of the lines. In an `if`: its branches. In an
 *               include: its file, or nothing. Empty in the other items.
 * @nr_items:    Number of items in @items.
 * @file:        The file that the item is in. In a file: the file itself.
 * @block:       The node of the block that the item is in, or the root.
 * @node:        In a value and in a block: the node that it names. NULL in
 *               the other items.
 * @node_link:   In a value: its link in @values of @node. In a block: its
 *               link in @blocks of @node.
 * @name:        In a file: the name of the file. For an included file, it
 *               is the path of the file that was read. In a value and in a
 *               block: the name, as it is written in the file. NULL in the
 *               other items.
 * @words:       In a value: the words, followed by NULL. NULL when a word
 *               has a lookup: then only an evaluation gives the words. In
 *               an include: the path, as the only word. NULL in the other
 *               items, and in an include that arbo_eval_tree() made.
 * @nr_words:    Number of strings in @words.
 * @is_text:     In a value: 1 when its one word is written as text lines,
 *               also when the word has only one line.
 * @expr:        In a branch: the expression of `if` or `elif`, as it is
 *               written to a file. NULL in `else` and in the other items.
 * @comment:     In a comment: its text, without `#`, without the space
 *               after it and without spaces at its end. NULL in the other
 *               items.
 * @lineno:      Number of the line in the text that was parsed. The first
 *               line is 1. 0 in an item that a program added.
 * @pieces:      For arbo: the words as they are written.
 * @nr_pieces:   For arbo: number of elements in @pieces.
 * @cond:        For arbo: the expression of a branch.
 * @mem:         For arbo: the memory of @words, or of @expr.
 * @key:         For arbo: the place of the item in its list. An item has a
 *               smaller key than the items after it.
 * @flags:       For arbo: how a comment is written.
 *
 * A file, a block and a branch hold items. A value with a condition around
 * it counts only when an evaluation says so, also when it has @words.
 *
 * An item stays at its address until it is removed.
 *
 * Read the fields, but change them only with the functions of arbo.
 */
struct arbo_item {
	enum arbo_kind kind;
	struct arbo_item *parent;
	struct bazo_list link;
	struct bazo_list items;
	size_t nr_items;
	struct arbo_item *file;
	struct arbo_node *block;
	struct arbo_node *node;
	struct bazo_list node_link;
	const char *name;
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
	uint64_t key;
	unsigned flags;
};

/**
 * struct arbo_node - A node of a tree.
 * @name:        The last level of the path. Empty in the root.
 * @parent:      The node above, or NULL in the root.
 * @link:        The link of the node in @children of @parent.
 * @children:    The list of the nodes below, in the order of their first
 *               line.
 * @nr_children: Number of nodes in @children.
 * @values:      The list of the value lines of the node, in the order of
 *               the files and of their lines.
 * @nr_values:   Number of items in @values.
 * @blocks:      The list of the blocks of the node, in the same order.
 * @nr_blocks:   Number of items in @blocks.
 * @index:       For arbo: the children by name.
 * @first:       For arbo: the first item that names the node or a node
 *               under it.
 *
 * A node lives while an item names it or a node under it. Then it stays
 * at its address.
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
	struct arbo_item *first;
};

/**
 * struct arbo - The tree of one or more arbo files.
 * @root:     The root node. Never NULL. A tree without files has
 *            &arbo_empty as its root. The first file gives the tree a root
 *            of its own, and the removal of the last file frees it. So
 *            read @root again after these two.
 * @files:    The list of the files, in the order they were added. A tree
 *            without files holds no memory.
 * @nr_files: Number of files in @files.
 *
 * The items are the data of a tree: @files, and the items in each file.
 * They hold the lines, as they are written. The nodes are an index of the
 * items: @root, and the nodes under it. A node has no data of its own. Its
 * @values and @blocks are lists of the value lines and the blocks that
 * name it, and such an item points back with its @node. Nothing is copied.
 *
 * Every change is a change of items. arbo updates the nodes in the same
 * call, so they always fit the items.
 *
 * Each list is a struct bazo_list, see bazo/list/list.h. The files point
 * to @files. So a tree with files must stay at its address: do not copy
 * the struct.
 */
struct arbo {
	struct arbo_node *root;
	struct bazo_list files;
	size_t nr_files;
};

/* The @root of every tree without files. Do not write to it. */
extern struct arbo_node arbo_empty;

/**
 * ARBO_INIT() - Initializer for an empty struct arbo.
 * @t: The variable that gets the initializer.
 */
#define ARBO_INIT(t) \
	{ .root = &arbo_empty, .files = BAZO_LIST_INIT((t).files) }

/**
 * arbo_init() - Make a tree empty, without freeing anything.
 * @t: The tree.
 *
 * Same as ARBO_INIT(), for a tree that cannot use an initializer.
 */
void arbo_init(struct arbo *t);

/**
 * arbo_release() - Free the nodes and the items, and make a tree empty.
 * @t: The tree.
 */
void arbo_release(struct arbo *t);

/**
 * ARBO_FOR_EACH_FILE() - Loop over the files of a tree.
 * @file: Variable of the type `struct arbo_item *`. It is the file in each
 *        round.
 * @t:    Pointer to the tree.
 *
 * The body must not remove @file. When the loop ends without a break,
 * @file is NULL.
 */
#define ARBO_FOR_EACH_FILE(file, t) \
	BAZO_LIST_FOR_EACH_ENTRY(file, &(t)->files, struct arbo_item, link)

/**
 * ARBO_FOR_EACH_ITEM() - Loop over the items in an item.
 * @item:   Variable of the type `struct arbo_item *`. It is the item in
 *          each round.
 * @parent: The file, the block, the branch, the `if` statement or the
 *          include.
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
 * @item: Variable of the type `struct arbo_item *`. It is the value line
 *        in each round.
 * @node: The node. Not NULL.
 *
 * The body must not remove or move @item. When the loop ends without a
 * break, @item is NULL.
 */
#define ARBO_FOR_EACH_VALUE(item, node) \
	BAZO_LIST_FOR_EACH_ENTRY(item, &(node)->values, struct arbo_item, \
				 node_link)

/**
 * ARBO_FOR_EACH_BLOCK() - Loop over the blocks of a node.
 * @item: Variable of the type `struct arbo_item *`. It is the block in
 *        each round.
 * @node: The node. Not NULL.
 *
 * The body must not remove or move @item. When the loop ends without a
 * break, @item is NULL.
 */
#define ARBO_FOR_EACH_BLOCK(item, node) \
	BAZO_LIST_FOR_EACH_ENTRY(item, &(node)->blocks, struct arbo_item, \
				 node_link)

/**
 * ARBO_FOR_EACH_CHILD() - Loop over the nodes directly under a node.
 * @child: Variable of the type `struct arbo_node *`. It is the node below
 *         in each round.
 * @node:  The node above. Not NULL.
 *
 * The body must not add, remove or move an item. When the loop ends
 * without a break, @child is NULL.
 */
#define ARBO_FOR_EACH_CHILD(child, node) \
	BAZO_LIST_FOR_EACH_ENTRY(child, &(node)->children, struct arbo_node, \
				 link)

/**
 * arbo_first_file() - Get the first file of a tree.
 * @t: The tree.
 *
 * Return: the first item of @t->files, or NULL in a tree without files.
 */
static inline struct arbo_item *arbo_first_file(const struct arbo *t)
{
	return BAZO_LIST_FIRST_ENTRY(&t->files, struct arbo_item, link);
}

/**
 * arbo_last_file() - Get the last file of a tree.
 * @t: The tree.
 *
 * A new file goes to the end of @t->files. So after arbo_parse(),
 * arbo_parse_file() or arbo_add_file(), this is the new file.
 *
 * Return: the last item of @t->files, or NULL in a tree without files.
 */
static inline struct arbo_item *arbo_last_file(const struct arbo *t)
{
	return BAZO_LIST_LAST_ENTRY(&t->files, struct arbo_item, link);
}

/**
 * arbo_first() - Get the first item in an item.
 * @parent: A file, a block, a branch, an `if` statement or an include.
 *
 * Return: the first item of @parent->items, or NULL when there is none.
 */
static inline struct arbo_item *arbo_first(const struct arbo_item *parent)
{
	return BAZO_LIST_FIRST_ENTRY(&parent->items, struct arbo_item, link);
}

/**
 * arbo_last() - Get the last item in an item.
 * @parent: A file, a block, a branch, an `if` statement or an include.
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
 * arbo_parse() - Parse the text of an arbo file and add the file to a tree.
 * @t:    The tree. On an error, its nodes and items do not change.
 * @name: Name of the file, for the messages. The tree stores a copy.
 * @buf:  The text. It may be NULL when @len is 0.
 * @len:  Number of bytes in @buf.
 * @dirs: Directories for `include`, and NULL at the end. arbo looks for the
 *        file next to the file with the line first, and then in these. It
 *        may be NULL.
 * @msg:  Gets "name:line: message" at its end when the result is
 *        ARBO_EDATA. For a line of an included file, each `include` that
 *        led to it adds a line "  included from name:line". It may be NULL.
 *
 * Checks the syntax of every line, also in branches that are false later.
 * It does not test conditions and does not look up names. So it reads the
 * file of every `include`, and it is an error when one cannot be read. A
 * file is not included in itself, also not through other files: such a line
 * adds nothing.
 *
 * The new file is the last one of @t->files: arbo_last_file() gives it. The
 * included files are not in this list: each one is in its include. A
 * relative path in an `include` starts at the directory of @name.
 *
 * Return: 0, ARBO_EDATA for an error in the text or for an `include`, or
 * ARBO_ENOMEM.
 */
int arbo_parse(struct arbo *t, const char *name, const char *buf,
	       size_t len, const char *const *dirs, struct bazo_sbuf *msg)
	BAZO_MUST_CHECK;

/**
 * arbo_parse_file() - Read an arbo file and add it to a tree.
 * @t:    The tree. On an error, its nodes and items do not change.
 * @path: Path of the file. It is also the name of the file in the tree.
 * @dirs: Directories for `include`, or NULL, as in arbo_parse().
 * @msg:  Gets the message when the result is ARBO_EDATA, as in
 *        arbo_parse(). It may be NULL.
 *
 * Return: 0, ARBO_EDATA as in arbo_parse(), ARBO_ENOMEM, or the code of the
 * error when the file @path cannot be read, for example ARBO_ENOENT.
 */
int arbo_parse_file(struct arbo *t, const char *path,
		    const char *const *dirs, struct bazo_sbuf *msg)
	BAZO_MUST_CHECK;

/**
 * arbo_parse_items() - Parse lines of arbo text and add them at a place.
 * @parent: The file, the block or the branch that gets the items.
 * @before: An item of @parent: the new items go before it. NULL: they go
 *          to the end of @parent.
 * @buf:    The text: whole lines, as in a file. A block and an `if` that
 *          start in it also end in it. It may be NULL when @len is 0.
 * @len:    Number of bytes in @buf.
 * @dirs:   Directories for `include`, or NULL, as in arbo_parse().
 * @msg:    Gets the message when the result is ARBO_EDATA, as in
 *          arbo_parse(). It has the name of the file of @parent and the
 *          number of the line in @buf. It may be NULL.
 *
 * It adds everything that a file can have. So it also adds what the
 * arbo_add functions cannot, for example a word with a lookup, or an
 * `include` with the lines of its file. The new items have the @lineno 0,
 * but the lines of an included file have their numbers. On an error, the
 * tree does not change.
 *
 * Return: 0, ARBO_EDATA as in arbo_parse(), ARBO_EINVAL when @parent cannot
 * hold lines or @before is not in @parent, or ARBO_ENOMEM.
 */
int arbo_parse_items(struct arbo_item *parent, struct arbo_item *before,
		     const char *buf, size_t len, const char *const *dirs,
		     struct bazo_sbuf *msg) BAZO_MUST_CHECK;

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
 * arbo_add_file() - Add a file without lines to a tree.
 * @t:    The tree. On an error, it does not change.
 * @name: Name of the file, for the messages. The tree stores a copy.
 * @out:  Set to the file. It may be NULL.
 *
 * The new file is the last one of @t->files.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_add_file(struct arbo *t, const char *name, struct arbo_item **out)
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
 * On an error, the tree does not change.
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
 * @text has only one line. On an error, the tree does not change.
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
 * On an error, the tree does not change.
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
 * On an error, the tree does not change.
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
 * an error, the tree does not change.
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
 * On an error, the tree does not change.
 *
 * Return: 0, ARBO_EINVAL when the statement has an `else` branch already
 * or @cond is not an `if` statement or a branch, or ARBO_ENOMEM.
 */
int arbo_add_else(struct arbo_item *cond, struct arbo_item **out)
	BAZO_MUST_CHECK;

/**
 * arbo_add_include() - Add an `include` line, with a file without lines.
 * @parent: The file, the block or the branch that gets the line.
 * @before: An item of @parent, or NULL, as in arbo_add_value().
 * @path:   The path, as it is written after `include`. It is plain text:
 *          arbo writes the quotes that it needs.
 * @out:    Set to the new file, which takes the lines. Its @parent is the
 *          include. It may be NULL.
 *
 * This is for a program that makes the included file too. It reads no
 * file. arbo_write_file() writes the new file: its @name is the path from
 * the directory of the file with the line. To include a file that exists,
 * add the `include` line with arbo_parse_items().
 *
 * On an error, the tree does not change.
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
 * The line is written as `# text`. On an error, the tree does not change.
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
 * tree does not change.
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
 *          be in another file of the same tree.
 * @before: An item of @parent: @item goes before it. NULL: it goes to the
 *          end of @parent.
 *
 * The lines of @item keep their names and their nodes. So the names in
 * @parent must start from the same node as the names around @item. @item
 * can move into a branch, out of a branch and to another place in its
 * block, but not into the block of another node and not out of its block.
 * For example, arbo_add_if() and arbo_move() put a line under a new
 * condition.
 *
 * The item stays at its address. In another file, @item and the items in it
 * get the @lineno 0. An include moves with its file, and the lines of this
 * file keep their numbers. The path of the include does not change. So in a
 * file of another directory, a relative path names another file.
 *
 * The call needs no memory. On an error, the tree does not change.
 *
 * Return: 0, or ARBO_EINVAL when @item is a file or a branch, when @parent
 * cannot hold items or is in @item, when the names in @parent start from
 * another node, when @before is not in @parent, or when the move puts more
 * than ARBO_MAX_DEPTH `if` statements inside each other.
 */
int arbo_move(struct arbo_item *item, struct arbo_item *parent,
	      struct arbo_item *before) BAZO_MUST_CHECK;

/**
 * arbo_remove() - Remove an item, with the items in it, and free it.
 * @t:    The tree of @item.
 * @item: The item: a file of @t->files, a value line, a block, an `if`
 *        statement, a branch that is not the first one of its `if`, an
 *        include, a comment or an empty line.
 *
 * A node that no item names anymore is freed too, when no node is under
 * it. Pointers to @item, to the items in it and to these nodes are not
 * valid after the call.
 *
 * Return: 0, or ARBO_EINVAL when @item is not in @t, when it is the first
 * branch of an `if` statement, or when it is the file of an include. Then
 * nothing changes.
 */
int arbo_remove(struct arbo *t, struct arbo_item *item) BAZO_MUST_CHECK;

/**
 * arbo_simplify() - Join the blocks and the conditions that say the same.
 * @item: The item. The items in it change, at every depth, but not the
 *        items of an included file. For these, call it with that file.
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
 * branches change places, and the @values and the @children of the nodes
 * follow the new order of the lines.
 *
 * An `if` statement or a block that goes away is freed, with its branches.
 * The other items and the nodes stay at their addresses. The call needs no
 * memory, so it cannot fail.
 */
void arbo_simplify(struct arbo_item *item);

/**
 * arbo_write() - Add the text of an item to a buffer.
 * @item: A file: the result is the text of the whole file. Another item:
 *        the result is its lines and the lines of the items in it. An
 *        include: the result is the `include` line, without the lines of
 *        its file. A branch is not valid.
 * @sb:   The buffer. On an error, it does not change.
 *
 * The text has one form for every tree: a tab for each block and each
 * branch around a line, one space between words, quotes only where they
 * are needed or where the file had them, and at most one empty line in a
 * row. arbo_parse() of the text of a file gives the same file again.
 *
 * Return: 0, ARBO_EINVAL when @item is a branch, or ARBO_ENOMEM.
 */
int arbo_write(const struct arbo_item *item, struct bazo_sbuf *sb)
	BAZO_MUST_CHECK;

/**
 * arbo_write_file() - Write a file of a tree to a file on the disk.
 * @file: The file. It can be the file of an include.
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
 * arbo_parse_items().
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_quote(const char *text, struct bazo_sbuf *sb) BAZO_MUST_CHECK;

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
 * @name:  The name, as it is written in `${name}`, without the `.` or the
 *         `^` at its start. These only set @from of the context.
 * @value: The function adds the words of the value at its end. It may
 *         hold other words already.
 * @data:  @data of the context.
 *
 * The function can call arbo_lookup_default() for a name that it does not
 * handle itself.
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
 * @name:   The name that is looked up, without the `.` or the `^` at its
 *          start. NULL in the context of the program.
 * @use:    How arbo uses the value of @name.
 * @from:   The node where the search for @name starts. For a `${name}` in
 *          a value line, it is the node above the node of the line. For
 *          one in a condition, it is the node of the block around the
 *          `if`, or the root. `${.name}` starts at the root, and each `^`
 *          of `${^name}` starts one node higher. NULL above the root, and
 *          when the program asked for @name without a node.
 * @file:   The file where `${name}` is written, or NULL.
 * @lineno: The line where `${name}` is written. 0 when the program asked
 *          for @name, or added the line.
 * @depth:  Number of lookups in the context.
 * @node:   NULL, or a node that arbo evaluates as if it were in the node
 *          @parent: a search goes on from @node to @parent, and not to the
 *          node above @node.
 * @parent: The node above @node in this context, from the same tree. It
 *          must not be @node or a node in it: the search would not end.
 *
 * The program makes a context with ARBO_CTX_INIT and passes it to an
 * evaluation. For each lookup, arbo makes a new context under it and
 * passes it to @lookup. So @up leads from a lookup to the lookups that
 * wait for it.
 *
 * A lookup is a loop when one of these lookups has the same @name and the
 * same @from, and was asked with the same @lookup, @data, @node and
 * @parent: then the value of @name needs itself. arbo reports a loop as an
 * error.
 *
 * A lookup function can pass on a copy of its context with another @lookup,
 * @data, @node or @parent, for example to evaluate a node with other
 * values. It must not change the other fields.
 */
struct arbo_ctx {
	arbo_lookup_fn *lookup;
	void *data;
	struct bazo_sbuf *msg;
	const struct arbo_ctx *up;
	const char *name;
	enum arbo_use use;
	const struct arbo_node *from;
	const struct arbo_item *file;
	size_t lineno;
	size_t depth;
	const struct arbo_node *node;
	const struct arbo_node *parent;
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
 * @item:  The value line that gives the value.
 */
struct arbo_value {
	struct bazo_svec words;
	const struct arbo_item *item;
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
 * @item:  Set to the value line that gives the value, or to NULL when no
 *         line is kept. It may be NULL.
 *
 * Like arbo_eval(), but two kept lines are an error.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * or the code of the lookup function.
 */
int arbo_eval_one(const struct arbo_node *node,
		  const struct arbo_ctx *ctx, struct bazo_svec *words,
		  const struct arbo_item **item) BAZO_MUST_CHECK;

/**
 * arbo_eval_tree() - Evaluate all lines of a tree.
 * @t:   The tree.
 * @ctx: The context, as in arbo_eval().
 * @out: Another tree. It gets a file for each file of @t, with the kept
 *       value lines and blocks. On an error, it does not change.
 *
 * The new files have no conditions, no lookups, no comments and no empty
 * lines. A value line has its @words, and each item has the @lineno of
 * its line in @t. So arbo_write() gives the text of a file as it is for the
 * values of @ctx.
 *
 * An included file stays a file in its include, so its lines keep their
 * place. This include has no @words: arbo_write() writes the lines of its
 * file, and not the `include` line. So the text of a file is complete.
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
 * @from:  The node where the search for @name starts, for example the
 *         root of the tree. It may be NULL.
 * @name:  The name, as it is written in `${name}`. It can start with `.`
 *         or with `^`.
 * @use:   How the caller uses the value.
 * @value: Gets the words of the value at its end. On an error, it does not
 *         change.
 *
 * Calls the lookup function of @ctx with a new context under @ctx. Without
 * a lookup function, it searches the tree, as arbo_lookup_default() does.
 * A loop is an error, see struct arbo_ctx.
 *
 * Return: 0, ARBO_EDATA with a message in @msg of the context, ARBO_ENOMEM,
 * or the code of the lookup function.
 */
int arbo_lookup(const struct arbo_ctx *ctx, const struct arbo_node *from,
		const char *name, enum arbo_use use, struct bazo_svec *value)
	BAZO_MUST_CHECK;

/**
 * arbo_lookup_default() - Search the tree for the value of a name.
 * @ctx:   The context that the lookup function got.
 * @name:  The name: a path without `.` or `^` at its start, as "flags" or
 *         "cc.path".
 * @value: Gets the words of the value at its end. On an error, it does not
 *         change.
 *
 * This is the lookup of a context without a lookup function. A lookup
 * function calls it for a name that it does not handle itself.
 *
 * It looks for the node @name under @from of @ctx, then under the node
 * above it, and so on up to the root. The first node with a kept value
 * line gives the value: the words of all its kept value lines, in the
 * order of the lines. A kept line without words gives a value with no
 * words. A node without a kept value line gives no value, so the search
 * goes on.
 *
 * Return: 0, ARBO_ENOENT when no node gives a value, ARBO_EDATA with a
 * message in @msg of the context, ARBO_ENOMEM, or the code of the lookup
 * function.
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
 * `${name}` is written, and the lines for the includes, as in arbo_parse().
 * The place is only "file" for a line that a program added. When the
 * program asked for the name, the place is the one of the nearest lookup
 * above, or the message has no place.
 *
 * Return: ARBO_EDATA, for the lookup function to return. ARBO_ENOMEM, or
 * ARBO_EINVAL when vsnprintf() fails, when the message cannot be written.
 */
int arbo_error(const struct arbo_ctx *ctx, const char *fmt, ...)
	BAZO_PRINTF(2, 3);

#endif
