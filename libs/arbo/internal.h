#ifndef ARBO_INTERNAL_H
#define ARBO_INTERNAL_H

#include <stdarg.h>
#include <stddef.h>

#include "arbo/arbo.h"
#include "bazo/compiler/compiler.h"

/* The parts of a tree that only arbo uses. They are not part of the API. */

/**
 * define ARBO_PIECE_LOOKUP - Flag of a piece: it is a lookup, @s is the name.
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
 * struct arbo_piece - A part of a word: text, or a lookup.
 * @s:     The text, or the name of the lookup, with a 0 byte at the end.
 * @len:   Number of bytes in @s.
 * @flags: ARBO_PIECE_LOOKUP, ARBO_PIECE_WORD and ARBO_PIECE_LONE.
 *
 * A word is one or more pieces: `-I${dir}/include` has three.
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
 * struct arbo_branch - An `if`, `elif` or `else` line with its lines.
 * @expr:   The expression, or NULL for `else`.
 * @mem:    The memory that holds @expr, or NULL.
 * @lineno: Number of the `if`, `elif` or `else` line.
 */
struct arbo_branch {
	const struct arbo_expr *expr;
	void *mem;
	size_t lineno;
};

/**
 * struct arbo_if - An `if` statement, up to its `endif`.
 * @up:        The `if` around this one, or NULL.
 * @up_branch: The branch of @up that this `if` is in.
 * @depth:     Number of `if` statements around this one.
 * @block:     The node of the block that the `if` is in, or the root.
 * @file:      Name of the file.
 * @branches:  The `if` branch, the `elif` branches and the `else` branch.
 * @nr:        Number of elements in @branches.
 * @alloc:     Number of slots in @branches.
 */
struct arbo_if {
	struct arbo_if *up;
	size_t up_branch;
	size_t depth;
	struct arbo_node *block;
	const char *file;
	struct arbo_branch *branches;
	size_t nr;
	size_t alloc;
};

/**
 * struct arbo_mark - The size of a tree at one moment.
 * @nr_nodes: Number of nodes.
 * @nr_lines: Number of lines.
 * @nr_ifs:   Number of `if` statements.
 * @nr_files: Number of file names.
 */
struct arbo_mark {
	size_t nr_nodes;
	size_t nr_lines;
	size_t nr_ifs;
	size_t nr_files;
};

/**
 * arbo_start() - Get a tree ready for new lines.
 * @t:    The tree. It gets a root of its own, if it has none.
 * @mark: Set to the size of @t, for arbo_undo().
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_start(struct arbo *t, struct arbo_mark *mark)
	BAZO_MUST_CHECK;

/**
 * arbo_undo() - Remove everything that was added after a mark.
 * @t:    The tree.
 * @mark: The size to go back to.
 */
void arbo_undo(struct arbo *t, const struct arbo_mark *mark);

/**
 * arbo_add_file() - Add a file name to a tree.
 * @t:    The tree.
 * @name: The name.
 * @out:  Set to the copy of @name that the tree owns.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_add_file(struct arbo *t, const char *name, const char **out)
	BAZO_MUST_CHECK;

/**
 * arbo_get_child() - Find a node directly under a node, or make it.
 * @t:      The tree.
 * @parent: The node above.
 * @name:   The name of the node.
 * @out:    Set to the node.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_get_child(struct arbo *t, struct arbo_node *parent,
		   const char *name, struct arbo_node **out)
	BAZO_MUST_CHECK;

/**
 * arbo_add_line() - Add a line to a tree.
 * @t:      The tree.
 * @tmpl:   Gives @file, @lineno, @node, @block, @is_block, @cond and @branch
 *          of the line.
 * @pieces: The words of the line. The line gets a copy.
 * @nr:     Number of elements in @pieces.
 *
 * The line gets @words when no piece is a lookup.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_add_line(struct arbo *t, const struct arbo_line *tmpl,
		  const struct arbo_piece *pieces, size_t nr)
	BAZO_MUST_CHECK;

/**
 * arbo_add_if() - Add an `if` statement without branches to a tree.
 * @t:   The tree.
 * @out: Set to the statement. All its fields are 0.
 *
 * Return: 0, or ARBO_ENOMEM.
 */
int arbo_add_if(struct arbo *t, struct arbo_if **out)
	BAZO_MUST_CHECK;

/**
 * arbo_verror() - Write the message of an error.
 * @msg:    Gets "file:line: message" at its end, or NULL.
 * @file:   Name of the file, or NULL for a message without a place.
 * @lineno: Number of the line.
 * @fmt:    printf() format of the message.
 * @ap:     Arguments for @fmt.
 *
 * Return: ARBO_EDATA. ARBO_ENOMEM, or ARBO_EINVAL when vsnprintf() fails,
 * when the message cannot be written: then @msg does not change.
 */
int arbo_verror(struct bazo_sbuf *msg, const char *file, size_t lineno,
		const char *fmt, va_list ap) BAZO_PRINTF(4, 0);

#endif
