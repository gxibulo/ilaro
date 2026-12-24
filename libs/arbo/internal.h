#ifndef ARBO_INTERNAL_H
#define ARBO_INTERNAL_H

#include <stdarg.h>
#include <stddef.h>

#include "arbo/arbo.h"
#include "bazo/compiler/compiler.h"
#include "bazo/sbuf/sbuf.h"

/* The parts of a tree that only arbo uses. They are not part of the API. */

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
 * @pieces:    An operand: its text.
 * @nr_pieces: An operand: number of elements in @pieces.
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
 * arbo_file_add() - Add a file without items to a tree.
 * @t:    The tree. It gets a root of its own, if it has none.
 * @name: Name of the file.
 * @out:  Set to the file.
 *
 * Return: 0, or ARBO_ENOMEM. Then the files and the nodes of @t do not
 * change.
 */
int arbo_file_add(struct arbo *t, const char *name, struct arbo_item **out)
	BAZO_MUST_CHECK;

/**
 * arbo_file_remove() - Remove a file from a tree and free it.
 * @t:    The tree.
 * @file: The file.
 */
void arbo_file_remove(struct arbo *t, struct arbo_item *file);

/**
 * arbo_include_add() - Add an `include` line, with a file without items.
 * @parent: The file, the block or the branch that gets the line.
 * @before: The item of @parent that the line goes before. NULL for the
 *          end.
 * @path:   The path in the line. NULL for an include of an evaluated tree:
 *          the lines of its file are written in its place.
 * @name:   Name of the file. NULL for a line without a file, because the
 *          line is in this file.
 * @out:    Set to the include. arbo_first() of it is the file.
 *
 * Return: 0, or ARBO_ENOMEM. Then the tree does not change.
 */
int arbo_include_add(struct arbo_item *parent, struct arbo_item *before,
		     const struct arbo_piece *path, const char *name,
		     struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_include_name() - Get the name of the file next to another file.
 * @file: The file with the `include` line.
 * @path: The path in the line.
 * @name: Gets the path from the directory of @file, in its normal form, or
 *        @path when it is absolute. The old content is lost, also on an
 *        error.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_include_name(const struct arbo_item *file, const char *path,
		      struct bazo_sbuf *name) BAZO_MUST_CHECK;

/**
 * arbo_include_find() - Find the file of an `include` line.
 * @file: The file with the line.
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
int arbo_include_find(const struct arbo_item *file, const char *path,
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
 * arbo_first_own() - Get the first item in an item, in the same file.
 * @it: The item.
 *
 * Return: arbo_first(), but NULL for an include: its lines are in another
 * file.
 */
static inline struct arbo_item *arbo_first_own(const struct arbo_item *it)
{
	return it->kind == ARBO_INCLUDE ? NULL : arbo_first(it);
}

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
 * @kind:   What the item is. Not ARBO_FILE and not ARBO_INCLUDE: see
 *          arbo_file_add() and arbo_include_add().
 * @levels: The levels of the name of a value or a block. NULL in the
 *          other items.
 * @nr:     Number of elements in @levels.
 * @out:    Set to the item.
 *
 * A value and a block get their node, which is made when the tree does
 * not have it. A new value has no @words: call arbo_item_set_pieces().
 *
 * Return: 0, or ARBO_ENOMEM. Then the tree does not change.
 */
int arbo_item_add(struct arbo_item *parent, struct arbo_item *before,
		  enum arbo_kind kind, const struct arbo_piece *levels,
		  size_t nr, struct arbo_item **out) BAZO_MUST_CHECK;

/**
 * arbo_item_remove() - Take an item out of its parent and free it.
 * @item: The item. Not a file.
 *
 * The items in it are freed too, and each node that no item names
 * anymore.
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
 * picked in the same way. The lines keep their order, so the nodes do not
 * change. The call makes one pass over the items and needs no memory.
 */
void arbo_items_expand(struct arbo_item *parent, arbo_pick_fn *pick);

/**
 * typedef arbo_same_fn - Tells whether an item joins the item before it.
 * @prev: An item.
 * @item: The next item of the same list. The two are blocks of one node,
 *        or `if` statements with the same number of branches.
 *
 * Return: 1 when the lines of @item go to @prev, 0 when @item stays.
 */
typedef int arbo_same_fn(const struct arbo_item *prev,
			 const struct arbo_item *item);

/**
 * arbo_items_merge() - Join items of a list with the item before them.
 * @parent: A file, a block or a branch.
 * @same:   Called for each two items in a row that can be joined.
 *
 * The lines of a joined block go to the end of the block before it. The
 * lines of each branch of a joined `if` statement go to the end of the
 * same branch of the statement before it: this can change the order of
 * the lines of a node, and the lines of the nodes are put in the new
 * order. The joined item is freed. The call makes one pass over the items,
 * and it joins all items of a row at once. It needs no memory.
 */
void arbo_items_merge(struct arbo_item *parent, arbo_same_fn *same);

/**
 * arbo_item_move() - Move an item, with the items in it, to another place.
 * @item:   The item. It is not a file and not a branch.
 * @to:     The item that gets it: a file, a block or a branch of the same
 *          tree, which is not @item and not in @item. The names in @to
 *          start from the same node as the names around @item.
 * @before: The item of @to that @item goes before. NULL for the end.
 *
 * The lines keep their nodes. The lines of the nodes are put in the new
 * order. In another file, the items get the @lineno 0, but not the items of
 * an included file: they stay in their file. The call needs no memory.
 */
void arbo_item_move(struct arbo_item *item, struct arbo_item *to,
		    struct arbo_item *before);

/**
 * arbo_put_place() - Add the place of a line to a buffer: "file:line".
 * @sb:     The buffer.
 * @file:   The file with the line.
 * @lineno: Number of the line, or 0: then the place is only "file".
 *
 * Return: 0, or ARBO_ENOMEM. Then @sb does not change.
 */
int arbo_put_place(struct bazo_sbuf *sb, const struct arbo_item *file,
		   size_t lineno) BAZO_MUST_CHECK;

/**
 * arbo_verror() - Write the message of an error.
 * @msg:    Gets "file:line: message" at its end, and for each `include`
 *          that led to the file a line "  included from file:line". It may
 *          be NULL.
 * @file:   The file, or NULL for a message without a place.
 * @lineno: Number of the line, or 0: then the place is only "file".
 * @fmt:    printf() format of the message.
 * @ap:     Arguments for @fmt.
 *
 * Return: ARBO_EDATA. ARBO_ENOMEM, or ARBO_EINVAL when vsnprintf() fails,
 * when the message cannot be written: then @msg does not change.
 */
int arbo_verror(struct bazo_sbuf *msg, const struct arbo_item *file,
		size_t lineno, const char *fmt, va_list ap) BAZO_PRINTF(4, 0);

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
