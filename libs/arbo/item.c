#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/alloc/alloc.h"
#include "bazo/list/list.h"

static void free_item(struct arbo_item *it)
{
	free((char *)it->comment);
	free(it->mem);
	free(it);
}

/* Free an item and the items in it. The item is in no list. */
static void free_items(struct arbo_item *top)
{
	struct arbo_item *it = top;
	struct arbo_item *x;

	for (;;) {
		x = arbo_first(it);
		if (x) {
			bazo_list_del(&x->link);
			it = x;
			continue;
		}
		x = it;
		it = it == top ? NULL : it->parent;
		free_item(x);
		if (!it)
			return;
	}
}

/*
 * Make an item. It has room for a name of len bytes in the same memory,
 * after the item: *name is this room.
 */
static struct arbo_item *new_item(enum arbo_kind kind, size_t len, char **name)
{
	struct arbo_item *it;

	if (len > SIZE_MAX - sizeof(*it) - 1)
		return NULL;
	it = bazo_calloc(1, sizeof(*it) + len + 1);
	if (!it)
		return NULL;
	it->kind = kind;
	bazo_list_init(&it->items);
	*name = (char *)(it + 1);
	return it;
}

int arbo_new_items(const char *name, struct arbo_item **out)
{
	size_t len = strlen(name);
	struct arbo_item *file;
	char *copy;

	file = new_item(ARBO_FILE, len, &copy);
	if (!file)
		return ARBO_ENOMEM;
	memcpy(copy, name, len);
	file->name = copy;
	file->file = file;
	*out = file;
	return 0;
}

void arbo_free_items(struct arbo_item *file)
{
	if (file)
		free_items(file);
}

/* Put an item into a list, before `before` or at the end. */
static void insert_item(struct arbo_item *parent, struct arbo_item *before,
			struct arbo_item *it)
{
	it->parent = parent;
	bazo_list_add_tail(&it->link, before ? &before->link : &parent->items);
	parent->nr_items++;
}

/* Take an item out of the list of its parent. */
static void remove_item(struct arbo_item *it)
{
	bazo_list_del(&it->link);
	it->parent->nr_items--;
}

int arbo_place_ok(const struct arbo_item *parent,
		  const struct arbo_item *before)
{
	if (!parent || (parent->kind != ARBO_FILE &&
			parent->kind != ARBO_BLOCK &&
			parent->kind != ARBO_BRANCH))
		return 0;
	return !before || before->parent == parent;
}

int arbo_item_add(struct arbo_item *parent, struct arbo_item *before,
		  enum arbo_kind kind, const struct arbo_piece *levels,
		  size_t nr, struct arbo_item **out)
{
	struct arbo_item *it;
	size_t len = 0;
	char *name;
	size_t i;

	/* The name, as it is written in a file. */
	for (i = 0; i < nr; i++)
		len += levels[i].len + (i ? 1 : 0);
	it = new_item(kind, len, &name);
	if (!it)
		return ARBO_ENOMEM;
	for (i = 0; i < nr; i++) {
		if (i)
			*name++ = '.';
		else
			it->name = name;
		memcpy(name, levels[i].s, levels[i].len);
		name += levels[i].len;
	}
	it->nr_levels = nr;
	it->file = parent->file;
	insert_item(parent, before, it);
	*out = it;
	return 0;
}

void arbo_item_remove(struct arbo_item *it)
{
	remove_item(it);
	free_items(it);
}

/* Move the items of `from` to the end of `to`. */
static void take_items(struct arbo_item *to, struct arbo_item *from)
{
	struct arbo_item *it;

	ARBO_FOR_EACH_ITEM(it, from)
		it->parent = to;
	bazo_list_splice_tail(&from->items, &to->items);
	to->nr_items += from->nr_items;
	from->nr_items = 0;
}

/* Put the items in `from` in the place of `it`. It is `it`, or in it. */
static void replace_item(struct arbo_item *it, struct arbo_item *from)
{
	struct arbo_item *x;

	ARBO_FOR_EACH_ITEM(x, from)
		x->parent = it->parent;
	it->parent->nr_items += from->nr_items;
	bazo_list_splice_tail(&from->items, &it->link);
	from->nr_items = 0;
	arbo_item_remove(it);
}

/* Does an `if` statement give its place to its lines? */
static int is_picked(const struct arbo_item *it, arbo_pick_fn *pick)
{
	return it->kind == ARBO_IF && it->nr_items == 1 && pick(it);
}

void arbo_items_expand(struct arbo_item *parent, arbo_pick_fn *pick)
{
	struct arbo_item *it;
	struct arbo_item *next;
	struct arbo_item *branch;

	for (it = arbo_first(parent); it; it = next) {
		next = arbo_next(it);
		if (!is_picked(it, pick))
			continue;
		/* The lines of the branch take the place of the statement. */
		branch = arbo_first(it);
		/* The statements among them are checked too. */
		if (branch->nr_items)
			next = arbo_first(branch);
		replace_item(it, branch);
	}
}

/*
 * The part of a name after the path of a node: "dir" for `site.blog.dir`
 * and `site.blog`. It is "" when the two are the same, and NULL when the
 * name is not in the node. `site.` is not a name.
 */
static const char *name_in(const char *name, const char *node)
{
	size_t len = strlen(node);

	if (strncmp(name, node, len))
		return NULL;
	if (!name[len])
		return name + len;
	return name[len] == '.' && name[len + 1] ? name + len + 1 : NULL;
}

/* Number of levels in a name. */
static size_t count_levels(const char *name)
{
	size_t nr = 1;

	for (; *name; name++)
		if (*name == '.')
			nr++;
	return nr;
}

/* Keep only the lines of a node in a value or a block. */
static void pick_named(struct arbo_item *it, const char *node)
{
	const char *name = name_in(it->name, node);
	const char *path = name_in(node, it->name);

	if (name && *name) {
		/* It is in the node. Its name starts there now. */
		it->name = name;
		it->nr_levels -= count_levels(node);
	} else if (path && it->kind == ARBO_BLOCK) {
		/* A block of the node, or a block around it. */
		if (*path)
			arbo_items_pick(it, path);
		replace_item(it, it);
	} else {
		arbo_item_remove(it);
	}
}

/*
 * An `if` in an `if` has a limit, and each block takes a level of the path.
 * So the calls have a limit too.
 */
void arbo_items_pick(struct arbo_item *parent, const char *node)
{
	struct arbo_item *branch;
	struct arbo_item *next;
	struct arbo_item *it;
	size_t nr;

	for (it = arbo_first(parent); it; it = next) {
		next = arbo_next(it);
		if (it->kind == ARBO_VALUE || it->kind == ARBO_BLOCK) {
			pick_named(it, node);
			continue;
		}
		nr = 0;
		if (it->kind == ARBO_IF) {
			ARBO_FOR_EACH_ITEM(branch, it) {
				arbo_items_pick(branch, node);
				nr += branch->nr_items;
			}
		}
		if (!nr)
			arbo_item_remove(it);
	}
}

/* Can the lines of an item go to the end of the item before it? */
static int fits(const struct arbo_item *prev, const struct arbo_item *it)
{
	if (prev->kind != it->kind)
		return 0;
	if (it->kind == ARBO_BLOCK)
		return !strcmp(prev->name, it->name);
	return it->kind == ARBO_IF && prev->nr_items == it->nr_items;
}

/* Move the lines of an item to the end of the item before it, which fits. */
static void join(struct arbo_item *prev, struct arbo_item *it)
{
	struct arbo_item *a;
	struct arbo_item *b;

	if (prev->kind == ARBO_BLOCK) {
		take_items(prev, it);
		return;
	}
	for (a = arbo_first(prev), b = arbo_first(it); a;
	     a = arbo_next(a), b = arbo_next(b))
		take_items(a, b);
}

void arbo_items_merge(struct arbo_item *parent, arbo_same_fn *same)
{
	struct arbo_item *prev;
	struct arbo_item *it;

	ARBO_FOR_EACH_ITEM(prev, parent) {
		while ((it = arbo_next(prev)) && fits(prev, it) &&
		       same(prev, it)) {
			join(prev, it);
			arbo_item_remove(it);
		}
	}
}

/* Give an item and the items in it the file of their new place. */
static void set_file(struct arbo_item *top, struct arbo_item *file)
{
	struct arbo_item *it = top;
	struct arbo_item *x;

	for (;;) {
		it->file = file;
		/* The number of a line in the old file tells nothing here. */
		it->lineno = 0;
		x = arbo_first(it);
		if (x) {
			it = x;
			continue;
		}
		while (it != top && !(x = arbo_next(it)))
			it = it->parent;
		if (it == top)
			return;
		it = x;
	}
}

void arbo_item_move(struct arbo_item *it, struct arbo_item *to,
		    struct arbo_item *before)
{
	if (before == it)
		return;
	remove_item(it);
	insert_item(to, before, it);
	if (it->file != to->file)
		set_file(it, to->file);
}

void arbo_text_size(struct arbo_text *text, const struct arbo_piece *pieces,
		    size_t nr)
{
	size_t size = 0;
	size_t i;

	text->size = 0;
	text->nr_words = 0;
	text->plain = 1;	/* each word is one piece, and no lookup */
	for (i = 0; i < nr; i++) {
		if (pieces[i].flags & ARBO_PIECE_WORD)
			text->nr_words++;
		if ((pieces[i].flags & ARBO_PIECE_LOOKUP) ||
		    !(pieces[i].flags & ARBO_PIECE_WORD))
			text->plain = 0;
		if (pieces[i].len >= SIZE_MAX - size)
			return;
		size += pieces[i].len + 1;
	}
	if (nr + 1 > (SIZE_MAX - size) / (sizeof(*pieces) + sizeof(char *)))
		return;
	size += nr * sizeof(*pieces);
	if (text->plain)
		size += (text->nr_words + 1) * sizeof(char *);
	else
		text->nr_words = 0;
	text->size = size ? size : 1;
}

/* The block has the pieces, then the words, and then their text. */
void arbo_text_copy(struct arbo_text *text, void *mem,
		    const struct arbo_piece *pieces, size_t nr)
{
	struct arbo_piece *pc = mem;
	const char **words = (const char **)(pc + nr);
	char *s = (char *)(text->plain ? words + nr + 1 : words);
	size_t i;

	for (i = 0; i < nr; i++) {
		memcpy(s, pieces[i].s, pieces[i].len);
		s[pieces[i].len] = '\0';
		pc[i] = pieces[i];
		pc[i].s = s;
		if (text->plain)
			words[i] = s;
		s += pieces[i].len + 1;
	}
	if (text->plain)
		words[nr] = NULL;
	text->pieces = pc;
	text->words = text->plain ? words : NULL;
}

int arbo_item_set_pieces(struct arbo_item *it,
			 const struct arbo_piece *pieces, size_t nr)
{
	struct arbo_text text;
	void *mem;

	arbo_text_size(&text, pieces, nr);
	mem = text.size ? bazo_malloc(text.size) : NULL;
	if (!mem)
		return ARBO_ENOMEM;
	arbo_text_copy(&text, mem, pieces, nr);
	free(it->mem);
	it->mem = mem;
	it->pieces = text.pieces;
	it->nr_pieces = nr;
	it->words = text.words;
	it->nr_words = text.nr_words;
	return 0;
}

int arbo_item_set_comment(struct arbo_item *it, const char *text, size_t len,
			  int tight)
{
	char *copy;

	/* A file cannot keep spaces at the end of a line. */
	while (len && (text[len - 1] == ' ' || text[len - 1] == '\t' ||
		       text[len - 1] == '\r'))
		len--;
	copy = bazo_malloc(len + 1);
	if (!copy)
		return ARBO_ENOMEM;
	memcpy(copy, text, len);
	copy[len] = '\0';
	free((char *)it->comment);
	it->comment = copy;
	if (tight)
		it->flags |= ARBO_ITEM_TIGHT;
	else
		it->flags &= ~ARBO_ITEM_TIGHT;
	return 0;
}

void arbo_item_set_cond(struct arbo_item *it, const struct arbo_cond *cond)
{
	free(it->mem);
	it->mem = cond->mem;
	it->cond = cond->root;
	it->expr = cond->text;
}
