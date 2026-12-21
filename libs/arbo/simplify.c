#include <stddef.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"

/*
 * Has the item no comment at the end of one of its lines? Only such an
 * item can go away: its comments have no other place.
 */
static int no_comment(const struct arbo_item *it)
{
	const struct arbo_item *branch;

	if (it->comment || it->end_comment)
		return 0;
	if (it->kind != ARBO_IF)
		return 1;
	ARBO_FOR_EACH_ITEM(branch, it)
		if (branch->comment)
			return 0;
	return 1;
}

/*
 * Have the branches of two `if` statements the same expressions? The two
 * have the same number of branches.
 */
static int same_branches(const struct arbo_item *a, const struct arbo_item *b)
{
	const char *x;
	const char *y;

	for (a = arbo_first(a), b = arbo_first(b); a;
	     a = arbo_next(a), b = arbo_next(b)) {
		x = a->expr;
		y = b->expr;
		if (!x != !y || (x && strcmp(x, y)))
			return 0;
	}
	return 1;
}

/*
 * Is the `if` statement, which has one branch, in a branch with its own
 * expression? Then its lines count whenever they are reached. Only the
 * branches in the same block are checked: a lookup can depend on its
 * block.
 */
static int is_repeated(const struct arbo_item *stmt)
{
	const struct arbo_item *up;
	const char *expr = arbo_first(stmt)->expr;

	for (up = stmt->parent; up->kind == ARBO_BRANCH;
	     up = up->parent->parent)
		if (up->expr && !strcmp(up->expr, expr))
			return 1;
	return 0;
}

/*
 * Does the item become a part of the item before it? The two are blocks
 * of one node, or `if` statements with the same number of branches.
 */
static int is_joined(const struct arbo_item *prev, const struct arbo_item *it)
{
	if (!no_comment(it))
		return 0;
	return it->kind == ARBO_BLOCK || same_branches(prev, it);
}

/* Does the `if` statement go away, and do its lines stay? */
static int is_dropped(const struct arbo_item *stmt)
{
	return no_comment(stmt) && is_repeated(stmt);
}

void arbo_simplify(struct arbo_item *item)
{
	struct arbo_item *it = item;
	struct arbo_item *x;

	/*
	 * An item is simplified before the items in it. They do not change
	 * the items around them, so one pass is enough.
	 */
	for (;;) {
		if (it->kind == ARBO_FILE || it->kind == ARBO_BLOCK ||
		    it->kind == ARBO_BRANCH) {
			/* The lines that leave an `if` can make a row. */
			arbo_items_expand(it, is_dropped);
			arbo_items_merge(it, is_joined);
		}
		x = arbo_first(it);
		if (x) {
			it = x;
			continue;
		}
		while (it != item && !(x = arbo_next(it)))
			it = it->parent;
		if (it == item)
			return;
		it = x;
	}
}
