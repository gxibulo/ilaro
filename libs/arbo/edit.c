#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/alloc/alloc.h"
#include "bazo/sbuf/sbuf.h"

int arbo_add_file(struct arbo *t, const char *name, struct arbo_item **out)
{
	struct arbo_item *file;
	int err;

	err = arbo_file_add(t, name, &file);
	if (err)
		return err;
	if (out)
		*out = file;
	return 0;
}

/* Add a value or a block with a name, as it is written in a file. */
static int add_named(struct arbo_item *parent, struct arbo_item *before,
		     enum arbo_kind kind, const char *name,
		     struct arbo_item **out)
{
	struct arbo_name levels;
	int err;

	if (!arbo_place_ok(parent, before))
		return ARBO_EINVAL;
	err = arbo_scan_name(name, &levels);
	if (err)
		return err;
	err = arbo_item_add(parent, before, kind, levels.levels, levels.nr,
			    out);
	arbo_name_release(&levels);
	return err;
}

/* Give a value its words: each string is one word, as it is. */
static int set_words(struct arbo_item *it, const char *const *words,
		     size_t nr)
{
	struct arbo_piece *pieces = NULL;
	size_t i;
	int err;

	if (nr) {
		if (nr > SIZE_MAX / sizeof(*pieces))
			return ARBO_ENOMEM;
		pieces = bazo_malloc(nr * sizeof(*pieces));
		if (!pieces)
			return ARBO_ENOMEM;
	}
	for (i = 0; i < nr; i++) {
		pieces[i].s = words[i];
		pieces[i].len = strlen(words[i]);
		pieces[i].flags = ARBO_PIECE_WORD;
	}
	err = arbo_item_set_pieces(it, pieces, nr);
	free(pieces);
	return err;
}

int arbo_add_value(struct arbo_item *parent, struct arbo_item *before,
		   const char *name, const char *const *words, size_t nr,
		   struct arbo_item **out)
{
	struct arbo_item *it;
	int err;

	err = add_named(parent, before, ARBO_VALUE, name, &it);
	if (err)
		return err;
	err = set_words(it, words, nr);
	if (err) {
		arbo_item_remove(it);
		return err;
	}
	if (out)
		*out = it;
	return 0;
}

int arbo_add_text(struct arbo_item *parent, struct arbo_item *before,
		  const char *name, const char *text, struct arbo_item **out)
{
	struct arbo_item *it;
	int err;

	err = arbo_add_value(parent, before, name, &text, 1, &it);
	if (err)
		return err;
	it->is_text = 1;
	if (out)
		*out = it;
	return 0;
}

int arbo_add_block(struct arbo_item *parent, struct arbo_item *before,
		   const char *name, struct arbo_item **out)
{
	struct arbo_item *it;
	int err;

	err = add_named(parent, before, ARBO_BLOCK, name, &it);
	if (err)
		return err;
	if (out)
		*out = it;
	return 0;
}

/* Add a branch to an `if` statement. Without `expr`, it is `else`. */
static int add_branch(struct arbo_item *stmt, struct arbo_item *before,
		      const char *expr, struct arbo_item **out)
{
	struct arbo_cond cond = { NULL, NULL, NULL };
	struct arbo_item *it;
	int err;

	if (expr && (err = arbo_scan_expr(expr, &cond)))
		return err;
	err = arbo_item_add(stmt, before, ARBO_BRANCH, NULL, 0, &it);
	if (err) {
		free(cond.mem);
		return err;
	}
	arbo_item_set_cond(it, &cond);
	*out = it;
	return 0;
}

int arbo_add_if(struct arbo_item *parent, struct arbo_item *before,
		const char *expr, struct arbo_item **out)
{
	const struct arbo_item *up;
	struct arbo_item *branch;
	struct arbo_item *stmt;
	size_t depth = 0;
	int err;

	if (!arbo_place_ok(parent, before) || !expr)
		return ARBO_EINVAL;
	for (up = parent; up; up = up->parent)
		if (up->kind == ARBO_BRANCH)
			depth++;
	if (depth >= ARBO_MAX_DEPTH)
		return ARBO_EINVAL;
	err = arbo_item_add(parent, before, ARBO_IF, NULL, 0, &stmt);
	if (err)
		return err;
	err = add_branch(stmt, NULL, expr, &branch);
	if (err) {
		arbo_item_remove(stmt);
		return err;
	}
	if (out)
		*out = branch;
	return 0;
}

/* The `if` statement of an argument: the statement, or one of its branches. */
static struct arbo_item *statement(struct arbo_item *cond)
{
	if (cond && cond->kind == ARBO_BRANCH)
		return cond->parent;
	if (cond && cond->kind == ARBO_IF)
		return cond;
	return NULL;
}

int arbo_add_elif(struct arbo_item *cond, const char *expr,
		  struct arbo_item **out)
{
	struct arbo_item *stmt = statement(cond);
	struct arbo_item *branch;
	struct arbo_item *last;
	int err;

	if (!stmt || !expr)
		return ARBO_EINVAL;
	/* The new branch goes before `else`. */
	last = arbo_last(stmt);
	err = add_branch(stmt, last->expr ? NULL : last, expr, &branch);
	if (err)
		return err;
	if (out)
		*out = branch;
	return 0;
}

int arbo_add_else(struct arbo_item *cond, struct arbo_item **out)
{
	struct arbo_item *stmt = statement(cond);
	struct arbo_item *branch;
	int err;

	if (!stmt || !arbo_last(stmt)->expr)
		return ARBO_EINVAL;
	err = add_branch(stmt, NULL, NULL, &branch);
	if (err)
		return err;
	if (out)
		*out = branch;
	return 0;
}

int arbo_add_include(struct arbo_item *parent, struct arbo_item *before,
		     const char *path, struct arbo_item **out)
{
	struct bazo_sbuf name = BAZO_SBUF_INIT;
	struct arbo_piece piece;
	struct arbo_item *it;
	int err;

	if (!arbo_place_ok(parent, before) || !*path)
		return ARBO_EINVAL;
	piece.s = path;
	piece.len = strlen(path);
	piece.flags = ARBO_PIECE_WORD;
	err = arbo_include_name(parent->file, path, &name);
	if (!err)
		err = arbo_include_add(parent, before, &piece, name.buf, &it);
	bazo_sbuf_release(&name);
	if (err)
		return err;
	if (out)
		*out = arbo_first(it);
	return 0;
}

int arbo_add_comment(struct arbo_item *parent, struct arbo_item *before,
		     const char *text, struct arbo_item **out)
{
	struct arbo_item *it;
	int err;

	if (!arbo_place_ok(parent, before) || strchr(text, '\n'))
		return ARBO_EINVAL;
	err = arbo_item_add(parent, before, ARBO_COMMENT, NULL, 0, &it);
	if (err)
		return err;
	err = arbo_item_set_comment(it, text, strlen(text), 0);
	if (err) {
		arbo_item_remove(it);
		return err;
	}
	if (out)
		*out = it;
	return 0;
}

int arbo_add_blank(struct arbo_item *parent, struct arbo_item *before,
		   struct arbo_item **out)
{
	struct arbo_item *it;
	int err;

	if (!arbo_place_ok(parent, before))
		return ARBO_EINVAL;
	err = arbo_item_add(parent, before, ARBO_BLANK, NULL, 0, &it);
	if (err)
		return err;
	if (out)
		*out = it;
	return 0;
}

int arbo_set_words(struct arbo_item *item, const char *const *words,
		   size_t nr)
{
	int err;

	if (!item || item->kind != ARBO_VALUE)
		return ARBO_EINVAL;
	err = set_words(item, words, nr);
	if (err)
		return err;
	/* Text lines hold one word. */
	if (nr != 1)
		item->is_text = 0;
	return 0;
}

int arbo_set_expr(struct arbo_item *branch, const char *expr)
{
	struct arbo_cond cond = { NULL, NULL, NULL };
	int err;

	/* `else` has no expression. */
	if (!branch || branch->kind != ARBO_BRANCH || !branch->expr || !expr)
		return ARBO_EINVAL;
	err = arbo_scan_expr(expr, &cond);
	if (err)
		return err;
	arbo_item_set_cond(branch, &cond);
	return 0;
}

int arbo_set_comment(struct arbo_item *item, const char *text)
{
	if (!item || item->kind != ARBO_COMMENT || !text || strchr(text, '\n'))
		return ARBO_EINVAL;
	return arbo_item_set_comment(item, text, strlen(text), 0);
}

/* The largest number of `if` statements inside each other in an item. */
static size_t if_depth(const struct arbo_item *top)
{
	const struct arbo_item *it = top;
	const struct arbo_item *x;
	size_t depth = 0;	/* number of branches from top to `it` */
	size_t max = 0;

	for (;;) {
		if (it->kind == ARBO_BRANCH && ++depth > max)
			max = depth;
		x = arbo_first(it);
		if (x) {
			it = x;
			continue;
		}
		/* The item ends, and so does each item that it is last in. */
		for (;;) {
			if (it->kind == ARBO_BRANCH)
				depth--;
			if (it == top)
				return max;
			x = arbo_next(it);
			if (x)
				break;
			it = it->parent;
		}
		it = x;
	}
}

int arbo_move(struct arbo_item *item, struct arbo_item *parent,
	      struct arbo_item *before)
{
	const struct arbo_item *up;
	const struct arbo_node *base;
	size_t depth = 0;

	if (!item || item->kind == ARBO_FILE || item->kind == ARBO_BRANCH ||
	    !arbo_place_ok(parent, before))
		return ARBO_EINVAL;
	/* The lines keep their nodes: the names start from the same node. */
	base = parent->kind == ARBO_BLOCK ? parent->node : parent->block;
	if (base != item->block)
		return ARBO_EINVAL;
	for (up = parent; up; up = up->parent) {
		if (up == item)
			return ARBO_EINVAL;
		if (up->kind == ARBO_BRANCH)
			depth++;
	}
	if (if_depth(item) > ARBO_MAX_DEPTH - depth)
		return ARBO_EINVAL;
	arbo_item_move(item, parent, before);
	return 0;
}

int arbo_remove(struct arbo *t, struct arbo_item *item)
{
	const struct arbo_node *node;

	if (!item)
		return ARBO_EINVAL;
	/* The nodes around an item lead to the root of its tree. */
	for (node = item->block; node->parent; node = node->parent)
		;
	if (node != t->root)
		return ARBO_EINVAL;
	/* The file of an include goes only with its include. */
	if (item->kind == ARBO_FILE && item->parent)
		return ARBO_EINVAL;
	/* An `if` statement always has its `if` line. */
	if (item->kind == ARBO_BRANCH && !arbo_prev(item))
		return ARBO_EINVAL;
	if (item->kind == ARBO_FILE)
		arbo_file_remove(t, item);
	else
		arbo_item_remove(item);
	return 0;
}
