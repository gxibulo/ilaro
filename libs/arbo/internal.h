#ifndef ARBO_INTERNAL_H
#define ARBO_INTERNAL_H

#include <stdarg.h>
#include <stddef.h>

#include "arbo/arbo.h"
#include "bazo/compiler/compiler.h"
#include "bazo/list/list.h"
#include "bazo/sbuf/sbuf.h"

/* The parts of the trees that only arbo uses. They are not part of the API. */

/**
 * define ARBO_PIECE_LOOKUP - Flag of a piece: it is a lookup.
 *
 * @s is the name as it is written, with the `.` or the `^` at its start.
 */
#define ARBO_PIECE_LOOKUP 1u

/**
 * define ARBO_PIECE_WORD - Flag of a piece: it is the first piece of a word.
 */
#define ARBO_PIECE_WORD 2u

/**
 * define ARBO_PIECE_LONE - Flag of a piece: the word is only this lookup,
 * outside quotes. Such a word gives all the words of the value.
 */
#define ARBO_PIECE_LONE 4u

/**
 * define ARBO_PIECE_QUOTED - Flag of the first piece of a word: the word
 * has quotes in the file. It is written with quotes again.
 */
#define ARBO_PIECE_QUOTED 8u

/**
 * struct arbo_piece - A part of a word: text, or a lookup.
 * @s:     The text, or the name of the lookup as it is written, with a 0
 *         byte at the end.
 * @len:   Number of bytes in @s.
 * @flags: The ARBO_PIECE flags.
 *
 * A word is one or more pieces: `-I${dir}/include` has three. The levels
 * of a name are pieces too: each level is one piece with its text.
 */
struct arbo_piece {
	const char *s;
	size_t len;
	unsigned flags;
};

/**
 * enum arbo_op - What a node of an expression is.
 * @ARBO_OP_OPERAND: A lookup, a string in quotes or a number.
 * @ARBO_OP_DEFINED: `defined` with one lookup.
 * @ARBO_OP_NOT:     `!` with one operand.
 * @ARBO_OP_AND:     `&&` with two or more operands.
 * @ARBO_OP_OR:      `||` with two or more operands.
 * @ARBO_OP_EQ:      `==`
 * @ARBO_OP_NE:      `!=`
 * @ARBO_OP_LT:      `<`
 * @ARBO_OP_GT:      `>`
 * @ARBO_OP_LE:      `<=`
 * @ARBO_OP_GE:      `>=`
 * @ARBO_OP_TEXT_EQ: `eq`
 * @ARBO_OP_TEXT_NE: `ne`
 */
enum arbo_op {
	ARBO_OP_OPERAND,
	ARBO_OP_DEFINED,
	ARBO_OP_NOT,
	ARBO_OP_AND,
	ARBO_OP_OR,
	ARBO_OP_EQ,
	ARBO_OP_NE,
	ARBO_OP_LT,
	ARBO_OP_GT,
	ARBO_OP_LE,
	ARBO_OP_GE,
	ARBO_OP_TEXT_EQ,
	ARBO_OP_TEXT_NE
};

/**
 * struct arbo_expr - A node of an expression.
 * @op:        What the node is.
 * @lone:      An operand: 1 when it is only `${name}`, without quotes.
 * @pieces:    An operand: its text. ARBO_OP_DEFINED: the lookup.
 * @nr_pieces: Number of elements in @pieces. 0 for the other operators.
 * @first:     An operator: its first operand.
 * @next:      The next operand of the same operator, or NULL.
 */
struct arbo_expr {
	enum arbo_op op;
	int lone;
	const struct arbo_piece *pieces;
	size_t nr_pieces;
	const struct arbo_expr *first;
	const struct arbo_expr *next;
};

/**
 * struct arbo_cond - A parsed expression, in one block of memory.
 * @mem:  The memory. The owner frees it with free().
 * @root: The top node of the expression.
 * @text: The expression, as it is written to a file.
 */
struct arbo_cond {
	void *mem;
	const struct arbo_expr *root;
	const char *text;
};

/**
 * struct arbo_name - A parsed name.
 * @levels: The levels: one piece for each level, with its text.
 * @nr:     Number of elements in @levels.
 * @buf:    The memory of the text.
 */
struct arbo_name {
	struct arbo_piece *levels;
	size_t nr;
	char *buf;
};

/**
 * define ARBO_ITEM_TIGHT - Flag of a comment line: its text is written
 * without a space after `#`.
 */
#define ARBO_ITEM_TIGHT 1u

/**
 * struct arbo_branch - A branch of an `if` in a node tree.
 * @up:     The branch around the `if`, or NULL.
 * @nr:     Its number in the `if`, counted from 0. All branches of an `if`
 *          are elements of one array.
 * @total:  Number of branches of the `if`.
 * @depth:  Number of branches from the outermost one to this one.
 * @expr:   The expression, or NULL in `else`.
 * @node:   The node of the block around the `if`: the search for the names
 *          of @expr starts there.
 * @file:   The file with the branch.
 * @lineno: Number of the line in @file.
 *
 * A file that is included at two places has two of these for each branch.
 */
struct arbo_branch {
	const struct arbo_branch *up;
	size_t nr;
	size_t total;
	size_t depth;
	const struct arbo_expr *expr;
	const struct arbo_node *node;
	const struct arbo_file *file;
	size_t lineno;
};

/**
 * struct arbo_included - A file that is included in a node.
 * @next:   The next one, or NULL.
 * @name:   The name of the file. Two files are the same when this is the
 *          same pointer.
 * @branch: The branch around the `include` line, or NULL.
 */
struct arbo_included {
	struct arbo_included *next;
	const char *name;
	const struct arbo_branch *branch;
};

struct arbo_mem;

/**
 * struct arbo_tree - A node tree.
 * @root:     The root. It is the first member, so a pointer to it is also a
 *            pointer to the tree.
 * @mem:      The memory of all parts of the tree.
 * @files:    The files of the tree, each one after the file with its
 *            `include` line.
 * @nr_files: Number of elements in @files.
 * @alloc:    Number of elements @files has room for.
 */
struct arbo_tree {
	struct arbo_node root;
	struct arbo_mem *mem;
	struct arbo_file **files;
	size_t nr_files;
	size_t alloc;
	size_t nr_nodes;	/* nodes made so far, also removed ones */
};

/**
 * arbo_tree_new() - Make a tree that has only the root.
 *
 * Return: the tree, or NULL when memory runs out. Free it with
 * arbo_free_nodes().
 */
struct arbo_tree *arbo_tree_new(void);

/**
 * arbo_tree_file() - Add a file to a tree.
 * @t:      The tree.
 * @name:   Name of the file. It is not copied.
 * @from:   The file with the `include` line, or NULL.
 * @lineno: Number of this line.
 *
 * Return: the file, or NULL when memory runs out.
 */
struct arbo_file *arbo_tree_file(struct arbo_tree *t, const char *name,
				 const struct arbo_file *from, size_t lineno);

/**
 * arbo_tree_str() - Copy a string into the memory of a tree.
 * @t: The tree.
 * @s: The string.
 *
 * Return: the copy, or NULL when memory runs out.
 */
const char *arbo_tree_str(struct arbo_tree *t, const char *s);

/**
 * arbo_tree_node() - Find or make a node.
 * @t:    The tree.
 * @node: The node where the path starts.
 * @path: The path. It is a valid name.
 *
 * Return: the node, or NULL when memory runs out.
 */
struct arbo_node *arbo_tree_node(struct arbo_tree *t, struct arbo_node *node,
				 const char *path);

/**
 * arbo_tree_child() - Find a child of a node.
 * @node: The node.
 * @name: The name of the child.
 * @len:  Length of the name. More text can follow it.
 *
 * Return: the child, or NULL.
 */
struct arbo_node *arbo_tree_child(const struct arbo_node *node,
				  const char *name, size_t len);

/**
 * arbo_tree_drop() - Take a node out of its tree.
 * @node: The node. It is not the root, and it has no lines and no children.
 */
void arbo_tree_drop(struct arbo_node *node);

/**
 * arbo_tree_line() - Add a line to a list of a node.
 * @t:      The tree.
 * @list:   @values or @blocks of the node.
 * @nr:     The number of lines in this list. It grows by one.
 * @file:   The file with the line.
 * @lineno: Number of the line.
 *
 * Return: the line, or NULL when memory runs out.
 */
struct arbo_line *arbo_tree_line(struct arbo_tree *t, struct bazo_list *list,
				 size_t *nr, const struct arbo_file *file,
				 size_t lineno);

/**
 * arbo_tree_words() - Give words to a value line.
 * @t:      The tree.
 * @line:   The line.
 * @pieces: The words. The tree gets a copy.
 * @nr:     Number of elements in @pieces.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_tree_words(struct arbo_tree *t, struct arbo_line *line,
		    const struct arbo_piece *pieces, size_t nr)
	BAZO_MUST_CHECK;

/**
 * struct arbo_text - The words of a value line, in one block of memory.
 * @size:     Size of the block in bytes. 0 when it does not fit in size_t.
 * @nr_words: Number of words, or 0 when one of them has a lookup.
 * @plain:    1 when no word has a lookup.
 * @pieces:   The words as they are written.
 * @words:    The words, followed by NULL. NULL when @plain is 0.
 */
struct arbo_text {
	size_t size;
	size_t nr_words;
	int plain;
	struct arbo_piece *pieces;
	const char **words;
};

/**
 * arbo_text_size() - Get the size of the block of memory for some words.
 * @text:   Gets @size, @nr_words and @plain.
 * @pieces: The words.
 * @nr:     Number of elements in @pieces.
 */
void arbo_text_size(struct arbo_text *text, const struct arbo_piece *pieces,
		    size_t nr);

/**
 * arbo_text_copy() - Copy words into a block of memory.
 * @text:   The result of arbo_text_size(). It gets @pieces and @words.
 * @mem:    The block. It has @size bytes.
 * @pieces: The words.
 * @nr:     Number of elements in @pieces.
 */
void arbo_text_copy(struct arbo_text *text, void *mem,
		    const struct arbo_piece *pieces, size_t nr);

/**
 * arbo_include_find() - Find the file of an `include` line.
 * @file: Name of the file with the line.
 * @path: The path in the line.
 * @dirs: Directories to search after the one of @file, and NULL at the end.
 *        It may be NULL.
 * @name: Gets the path of the file, in its normal form. The old content is
 *        lost, also on an error.
 * @id:   Gets the text of bazo_file_id() for the file. The old content is
 *        lost, also on an error.
 *
 * Return: 0, or the code of the error of the last file that was tried, for
 * example ARBO_ENOENT.
 */
int arbo_include_find(const char *file, const char *path,
		      const char *const *dirs, struct bazo_sbuf *name,
		      struct bazo_sbuf *id) BAZO_MUST_CHECK;

/**
 * arbo_include_shorten() - Remove "a/.." from the path of a file.
 * @name: The path from arbo_include_find(). It does not change when the
 *        short path is not the same file, because "a" is a symbolic link.
 * @id:   The text of bazo_file_id() for the file.
 *
 * Without this, the path gets longer with each file that includes the next
 * one with "../".
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_include_shorten(struct bazo_sbuf *name, const char *id)
	BAZO_MUST_CHECK;

/**
 * arbo_place_ok() - Check the place for a new item.
 * @parent: The item that gets the new item.
 * @before: The item that the new item goes before, or NULL.
 *
 * Return: 1 when @parent is a file, a block or a branch, and @before is
 * NULL or an item of @parent. 0 when not.
 */
int arbo_place_ok(const struct arbo_item *parent,
		  const struct arbo_item *before);

/**
 * arbo_item_add() - Make an item and put it at a place.
 * @parent: The file, the block or the branch that gets the item. For a
 *          branch: its `if` statement.
 * @before: The item of @parent that the new item goes before. NULL for
 *          the end.
 * @kind:   What the item is. Not ARBO_FILE: see arbo_new_items().
 * @levels: The levels of the name of a value or a block. NULL in the
 *          other items.
 * @nr:     Number of elements in @levels.
 * @out:    Set to the item.
 *
 * A new value has no @words: call arbo_item_set_pieces().
 *
 * Return: 0, or ARBO_ENOMEM. Then the items do not change.
 */
int arbo_item_add(struct arbo_item *parent, struct arbo_item *before,
		  enum arbo_kind kind, const struct arbo_piece *levels,
		  size_t nr, struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_item_remove() - Take an item out of its parent and free it.
 * @item: The item, which is not a file. The items in it are freed too.
 */
void arbo_item_remove(struct arbo_item *item);

/**
 * arbo_item_set_pieces() - Set the words of a value.
 * @item:   The value.
 * @pieces: The words. The item gets a copy.
 * @nr:     Number of elements in @pieces.
 *
 * The item gets @words when no piece is a lookup.
 *
 * Return: 0, or ARBO_ENOMEM. Then @item does not change.
 */
int arbo_item_set_pieces(struct arbo_item *item,
			 const struct arbo_piece *pieces, size_t nr)
	BAZO_MUST_CHECK;

/**
 * arbo_item_set_comment() - Set the text of a comment line.
 * @item:  The comment line.
 * @text:  The text. The item gets a copy, without the spaces at the end.
 * @len:   Number of bytes in @text.
 * @tight: 1 when the text is written without a space after `#`.
 *
 * Return: 0, or ARBO_ENOMEM. Then @item does not change.
 */
int arbo_item_set_comment(struct arbo_item *item, const char *text,
			  size_t len, int tight) BAZO_MUST_CHECK;

/**
 * arbo_item_set_cond() - Give an expression to a branch.
 * @item: The branch. An expression that it has is freed.
 * @cond: The expression. The item owns its memory after the call.
 */
void arbo_item_set_cond(struct arbo_item *item, const struct arbo_cond *cond);

/**
 * typedef arbo_pick_fn - Tells whether an `if` statement goes away.
 * @stmt: An `if` statement with one branch.
 *
 * Return: 1 when the lines of @stmt take its place, 0 when @stmt stays.
 */
typedef int arbo_pick_fn(const struct arbo_item *stmt);

/**
 * arbo_items_expand() - Put the lines of `if` statements in their place.
 * @parent: A file, a block or a branch.
 * @pick:   Called for each `if` statement with one branch among the items
 *          of @parent. The answer for a statement does not change during
 *          the call.
 *
 * The items of the branch of a picked statement take the place of the
 * statement, and the statement is freed. Statements among these items are
 * picked in the same way. The call makes one pass over the items and needs
 * no memory.
 */
void arbo_items_expand(struct arbo_item *parent, arbo_pick_fn *pick);

/**
 * typedef arbo_same_fn - Tells whether an item joins the item before it.
 * @prev: An item.
 * @item: The next item of the same list. The two are blocks with the same
 *        name, or `if` statements with the same number of branches.
 *
 * Return: 1 when the lines of @item go to @prev, 0 when @item stays.
 */
typedef int arbo_same_fn(const struct arbo_item *prev,
			 const struct arbo_item *item);

/**
 * arbo_items_pick() - Keep only the lines of a node.
 * @parent: The item with the lines: a file, a block or a branch.
 * @node:   Path of the node from @parent, as "site.blog".
 *
 * The lines in a block of the node take the place of the block. The other
 * lines go away. An `if` statement stays when it still has a line.
 */
void arbo_items_pick(struct arbo_item *parent, const char *node);

/**
 * arbo_items_merge() - Join items of a list with the item before them.
 * @parent: A file, a block or a branch.
 * @same:   Called for each two items in a row that can be joined.
 *
 * The lines of a joined block go to the end of the block before it. The
 * lines of each branch of a joined `if` statement go to the end of the
 * same branch of the statement before it. The joined item is freed. The call
 * makes one pass over the items, and it joins all items of a row at once. It
 * needs no memory.
 */
void arbo_items_merge(struct arbo_item *parent, arbo_same_fn *same);

/**
 * arbo_item_move() - Move an item, with the items in it, to another place.
 * @item:   The item. It is not a file and not a branch.
 * @to:     The item that gets it: a file, a block or a branch, which is not
 *          @item and not in @item.
 * @before: The item of @to that @item goes before. NULL for the end.
 *
 * In another file, the items get the @lineno 0. The call needs no memory.
 */
void arbo_item_move(struct arbo_item *item, struct arbo_item *to,
		    struct arbo_item *before);

/**
 * arbo_put_place() - Add the place of a line to a buffer: "file:line".
 * @sb:     The buffer.
 * @file:   Name of the file with the line.
 * @lineno: Number of the line, or 0: then the place is only "file".
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_put_place(struct bazo_sbuf *sb, const char *file, size_t lineno)
	BAZO_MUST_CHECK;

/**
 * arbo_put_from() - Add the `include` lines that led to a file to a message.
 * @sb:   The message.
 * @file: The file.
 *
 * Adds a line "  included from file:line" for each of them.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_put_from(struct bazo_sbuf *sb, const struct arbo_file *file)
	BAZO_MUST_CHECK;

/**
 * arbo_verror() - Write the message of an error.
 * @msg:    Gets "file:line: message" at its end, and the lines of
 *          arbo_put_from(). It may be NULL.
 * @file:   The file, or NULL for a message without a place.
 * @lineno: Number of the line, or 0: then the place is only "file".
 * @fmt:    printf() format of the message.
 * @ap:     Arguments for @fmt.
 *
 * Return: ARBO_EDATA. ARBO_ENOMEM, or ARBO_EINVAL when vsnprintf() fails,
 * when the message cannot be written: then @msg does not change.
 */
int arbo_verror(struct bazo_sbuf *msg, const struct arbo_file *file,
		size_t lineno, const char *fmt, va_list ap)
	BAZO_PRINTF(4, 0);

/**
 * arbo_scan_name() - Parse the name of a new line.
 * @name: The name, as it is written in a file.
 * @out:  Set to the levels. Free it with arbo_name_release().
 *
 * A name that is only a keyword, such as "if", is not valid: a line with
 * this name is not a value line and not the start of a block.
 *
 * Return: 0, ARBO_EINVAL when @name is not a valid name, or ARBO_ENOMEM.
 */
int arbo_scan_name(const char *name, struct arbo_name *out) BAZO_MUST_CHECK;

/**
 * arbo_name_release() - Free the memory of a parsed name.
 * @name: The name.
 */
void arbo_name_release(struct arbo_name *name);

/**
 * arbo_scan_expr() - Parse an expression.
 * @expr: The expression, as it is written in a file after `if`.
 * @out:  Set to the expression. The caller owns its memory.
 *
 * Return: 0, ARBO_EINVAL when @expr is not a valid expression or has a
 * newline, or ARBO_ENOMEM.
 */
int arbo_scan_expr(const char *expr, struct arbo_cond *out) BAZO_MUST_CHECK;

#endif
