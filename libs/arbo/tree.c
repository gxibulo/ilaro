#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/list/list.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"

struct arbo_node arbo_empty = {
	.name = "",
	.children = BAZO_LIST_INIT(arbo_empty.children),
	.values = BAZO_LIST_INIT(arbo_empty.values),
	.blocks = BAZO_LIST_INIT(arbo_empty.blocks),
};

void arbo_init(struct arbo *t)
{
	t->root = &arbo_empty;
	bazo_list_init(&t->files);
	t->nr_files = 0;
}

static struct arbo_node *first_child(const struct arbo_node *node)
{
	return BAZO_LIST_FIRST_ENTRY(&node->children, struct arbo_node, link);
}

static struct arbo_node *last_child(const struct arbo_node *node)
{
	return BAZO_LIST_LAST_ENTRY(&node->children, struct arbo_node, link);
}

/* The child after a node that is among the children of its parent. */
static struct arbo_node *next_child(const struct arbo_node *node)
{
	return BAZO_LIST_NEXT_ENTRY(node, &node->parent->children,
				    struct arbo_node, link);
}

/* The child before a node that is among the children of its parent. */
static struct arbo_node *prev_child(const struct arbo_node *node)
{
	return BAZO_LIST_PREV_ENTRY(node, &node->parent->children,
				    struct arbo_node, link);
}

/* The lines of a node that a value or a block belongs to. */
static struct bazo_list *lines_of(const struct arbo_item *it)
{
	return it->kind == ARBO_BLOCK ? &it->node->blocks : &it->node->values;
}

/* The first one of the value lines or of the blocks of a node. */
static struct arbo_item *first_line(const struct bazo_list *lines)
{
	return BAZO_LIST_FIRST_ENTRY(lines, struct arbo_item, node_link);
}

static struct arbo_item *last_line(const struct bazo_list *lines)
{
	return BAZO_LIST_LAST_ENTRY(lines, struct arbo_item, node_link);
}

static struct arbo_item *prev_line(const struct arbo_item *it,
				   const struct bazo_list *lines)
{
	return BAZO_LIST_PREV_ENTRY(it, lines, struct arbo_item, node_link);
}

static void free_node(struct arbo_node *node)
{
	bazo_smap_release(&node->index);
	free(node);
}

/* Free a node and the nodes under it. */
static void free_nodes(struct arbo_node *top)
{
	struct arbo_node *node = top;
	struct arbo_node *child;

	for (;;) {
		child = first_child(node);
		if (child) {
			bazo_list_del(&child->link);
			node = child;
			continue;
		}
		child = node;
		node = node == top ? NULL : node->parent;
		free_node(child);
		if (!node)
			return;
	}
}

static void free_item(struct arbo_item *it)
{
	free((char *)it->comment);
	free((char *)it->end_comment);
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

void arbo_release(struct arbo *t)
{
	struct arbo_item *file;
	struct arbo_item *tmp;

	BAZO_LIST_FOR_EACH_ENTRY_SAFE(file, tmp, &t->files, struct arbo_item,
				      link) {
		bazo_list_del(&file->link);
		free_items(file);
	}
	if (t->root != &arbo_empty)
		free_nodes(t->root);
	arbo_init(t);
}

/* Make a node. Its name is in the same memory, after the node. */
static struct arbo_node *new_node(const char *name, size_t len)
{
	struct arbo_node *node;

	if (len > SIZE_MAX - sizeof(*node) - 1)
		return NULL;
	node = bazo_calloc(1, sizeof(*node) + len + 1);
	if (!node)
		return NULL;
	memcpy(node + 1, name, len);
	node->name = (const char *)(node + 1);
	bazo_list_init(&node->children);
	bazo_list_init(&node->values);
	bazo_list_init(&node->blocks);
	return node;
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

static size_t depth_of(const struct arbo_item *it)
{
	size_t depth = 0;

	for (; it->parent; it = it->parent)
		depth++;
	return depth;
}

/* is_before() for two items that are not in the same list. */
static int is_before_deep(const struct arbo_item *a,
			  const struct arbo_item *b)
{
	size_t da = depth_of(a);
	size_t db = depth_of(b);
	int above = da < db;

	for (; da > db; da--)
		a = a->parent;
	for (; db > da; db--)
		b = b->parent;
	/* One of the two holds the other one, and it is the first. */
	if (a == b)
		return above;
	while (a->parent != b->parent) {
		a = a->parent;
		b = b->parent;
	}
	return a->key < b->key;
}

/*
 * Is the item a before the item b in the document? The document is all
 * files of the tree, one after the other. An item is before the items in
 * it.
 *
 * Most often the two are in the same list. This test is inline: a call
 * in the loops of find_line() made them take 1.6 times as long.
 */
static inline int is_before(const struct arbo_item *a,
			    const struct arbo_item *b)
{
	if (a->parent == b->parent)
		return a->key < b->key;
	return is_before_deep(a, b);
}

/* The space between the keys of two items that are added at an end. */
#ifndef KEY_STEP
#define KEY_STEP ((uint64_t)1 << 32)
#endif

/* Give all items of a list new keys, with KEY_STEP between them. */
static void renumber(struct arbo_item *parent)
{
	struct arbo_item *it;
	uint64_t key;

	if (parent->nr_items >= ((uint64_t)1 << 31))
		BAZO_BUG("too many items in one list");
	key = ((uint64_t)1 << 63) - (parent->nr_items / 2) * KEY_STEP;
	ARBO_FOR_EACH_ITEM(it, parent) {
		it->key = key;
		key += KEY_STEP;
	}
}

/* The key of the item that has the link `link`. */
static uint64_t *key_of(struct bazo_list *link)
{
	return &BAZO_LIST_ENTRY(link, struct arbo_item, link)->key;
}

/*
 * The item has no room for a key between its neighbors. Give new keys to
 * the items around it. The range of keys grows until it is not dense: a
 * range of 2^i keys holds at most 2^(i/2) items. Then the items of the
 * range are spread over it.
 *
 * The loops follow the links of the list. With arbo_prev() and
 * arbo_next(), which read the parent of each item, they took two times
 * as long.
 */
static void relabel(struct arbo_item *it)
{
	const struct bazo_list *head = &it->parent->items;
	struct bazo_list *lo = &it->link;
	struct bazo_list *hi = &it->link;
	uint64_t count = 1;
	uint64_t mask = 0;
	uint64_t base = 0;
	uint64_t step;
	unsigned i;

	it->key = *key_of(lo->prev != head ? lo->prev : hi->next);
	for (i = 2; i < 64; i++) {
		mask = ((uint64_t)1 << i) - 1;
		base = it->key & ~mask;
		while (lo->prev != head && *key_of(lo->prev) >= base) {
			lo = lo->prev;
			count++;
		}
		while (hi->next != head &&
		       *key_of(hi->next) <= (base | mask)) {
			hi = hi->next;
			count++;
		}
		if (count < ((uint64_t)1 << 32) && count * count <= mask)
			break;
	}
	if (i == 64)
		BAZO_BUG("too many items in one list");
	step = (mask + 1) / count;
	for (;; lo = lo->next) {
		*key_of(lo) = base;
		base += step;
		if (lo == hi)
			break;
	}
}

/* Give a key to an item that is in the list of its parent. */
static void set_key(struct arbo_item *it)
{
	const struct arbo_item *prev = arbo_prev(it);
	const struct arbo_item *next = arbo_next(it);
	uint64_t lo = prev ? prev->key : 0;
	uint64_t hi = next ? next->key : UINT64_MAX;

	if (!prev && !next)
		it->key = (uint64_t)1 << 63;
	else if (!next && hi - lo > KEY_STEP)
		it->key = lo + KEY_STEP;
	else if (!prev && hi - lo > KEY_STEP)
		it->key = hi - KEY_STEP;
	else if (hi - lo >= 2)
		it->key = lo + (hi - lo) / 2;
	else
		relabel(it);
}

/* Put an item into a list, before `before` or at the end. */
static void insert_item(struct arbo_item *parent, struct arbo_item *before,
			struct arbo_item *it)
{
	it->parent = parent;
	bazo_list_add_tail(&it->link, before ? &before->link : &parent->items);
	parent->nr_items++;
	set_key(it);
}

/* Take an item out of the list of its parent. */
static void remove_item(struct arbo_item *it)
{
	bazo_list_del(&it->link);
	it->parent->nr_items--;
}

/* The first item that names a node or a node under it, or NULL. */
static struct arbo_item *first_item(const struct arbo_node *node)
{
	const struct arbo_node *child = first_child(node);
	struct arbo_item *first = first_line(&node->values);
	struct arbo_item *it = first_line(&node->blocks);

	if (it && (!first || is_before(it, first)))
		first = it;
	it = child ? child->first : NULL;
	if (it && (!first || is_before(it, first)))
		first = it;
	return first;
}

/* The item before `it` in the document, or NULL at the start of a file. */
static const struct arbo_item *doc_prev(const struct arbo_item *it)
{
	const struct arbo_item *x;
	const struct arbo_item *last;

	if (!it->parent)
		return NULL;
	x = arbo_prev(it);
	if (!x)
		return it->parent;
	while ((last = arbo_last(x)))
		x = last;
	return x;
}

/* The first item after `it` and the items in it, or NULL. */
static const struct arbo_item *doc_after(const struct arbo_item *it)
{
	const struct arbo_item *next;

	for (; it->parent; it = it->parent) {
		next = arbo_next(it);
		if (next)
			return next;
	}
	return NULL;
}

/* The item after `it` in the document, or NULL at the end of a file. */
static const struct arbo_item *doc_next(const struct arbo_item *it)
{
	const struct arbo_item *first = arbo_first(it);

	return first ? first : doc_after(it);
}

/* The child of `parent` whose first item is `x`, or NULL. */
static struct arbo_node *first_of(const struct arbo_item *x,
				  const struct arbo_node *parent)
{
	struct arbo_node *n;

	for (n = x->node; n && n->parent != parent; n = n->parent)
		;
	return n && n->first == x ? n : NULL;
}

/*
 * The child that `node` goes after. Its first item is after the first
 * item of the first child and before the one of the last child. Three
 * searches take turns, and the first one that finds the place ends them:
 * back from the last child, and back and forth from the first item of
 * `node` in its file, to the next first item of a child.
 */
static struct arbo_node *find_child(const struct arbo_node *node)
{
	const struct arbo_node *parent = node->parent;
	struct arbo_node *walk = last_child(parent);
	const struct arbo_item *back = doc_prev(node->first);
	const struct arbo_item *forth = doc_after(node->first);
	struct arbo_node *c;

	for (;;) {
		walk = prev_child(walk);
		if (is_before(walk->first, node->first))
			return walk;
		if (back) {
			c = first_of(back, parent);
			if (c)
				return c;
			back = doc_prev(back);
		}
		if (forth) {
			c = first_of(forth, parent);
			if (c)
				return prev_child(c);
			forth = doc_next(forth);
		}
	}
}

/* Take a node out of the children of its parent. */
static void drop_child(struct arbo_node *node)
{
	bazo_list_del(&node->link);
	node->parent->nr_children--;
}

/* Put a node among the children of its parent, in the order of the lines. */
static void add_child(struct arbo_node *node)
{
	struct arbo_node *parent = node->parent;
	struct arbo_node *after = last_child(parent);

	/* A new node is most often after all the other nodes. */
	if (after && !is_before(after->first, node->first)) {
		if (is_before(node->first, first_child(parent)->first))
			after = NULL;
		else
			after = find_child(node);
	}
	bazo_list_add(&node->link, after ? &after->link : &parent->children);
	parent->nr_children++;
}

/* Is a node with the first item `first` at its place among the children? */
static int in_place(const struct arbo_node *node,
		    const struct arbo_item *first)
{
	const struct arbo_node *prev = prev_child(node);
	const struct arbo_node *next = next_child(node);

	return (!prev || is_before(prev->first, first)) &&
	       (!next || is_before(first, next->first));
}

/*
 * Put a node and the nodes above it in order, after a line of the node
 * was added or removed. A node is among the children of its parent only
 * while it has a first item: a new node comes in, and a node that no
 * line names anymore goes out. Such a node is freed, or with `keep` it
 * waits for its lines to come back. The children are in the order of
 * their first items. Nothing here needs memory.
 */
static void settle(struct arbo_node *node, int keep)
{
	struct arbo_node *parent;
	struct arbo_item *first;

	for (; node->parent; node = parent) {
		parent = node->parent;
		first = first_item(node);
		/* The same first item: nothing changes above either. */
		if (first && first == node->first)
			return;
		if (node->first && first && in_place(node, first)) {
			node->first = first;
			continue;
		}
		if (node->first)
			drop_child(node);
		node->first = first;
		if (!first) {
			if (!keep) {
				bazo_smap_remove(&parent->index, node->name);
				free_node(node);
			}
			continue;
		}
		add_child(node);
	}
}

/*
 * Find or make the node of a name under `base`. A new node is not among
 * the children of its parent yet: settle() puts it there.
 */
static int get_node(struct arbo_node *base, const struct arbo_piece *levels,
		    size_t nr, struct arbo_node **out)
{
	struct arbo_node *node = base;
	struct arbo_node *child;
	size_t i;
	int err = 0;

	for (i = 0; !err && i < nr; i++) {
		child = bazo_smap_get(&node->index, levels[i].s);
		if (child) {
			node = child;
			continue;
		}
		child = new_node(levels[i].s, levels[i].len);
		if (!child) {
			err = ARBO_ENOMEM;
			break;
		}
		err = bazo_smap_put(&node->index, child->name, child, NULL);
		if (err) {
			free_node(child);
			break;
		}
		child->parent = node;
		node = child;
	}
	if (err) {
		/* Free the new nodes. */
		settle(node, 0);
		return err;
	}
	*out = node;
	return 0;
}

int arbo_file_add(struct arbo *t, const char *name, struct arbo_item **out)
{
	struct arbo_node *root = NULL;
	size_t len = strlen(name);
	struct arbo_item *file;
	struct arbo_item *last;
	char *copy;

	if (t->root == &arbo_empty) {
		root = new_node("", 0);
		if (!root)
			return ARBO_ENOMEM;
	}
	/* The last allocation: after an error, the tree holds no new memory. */
	file = new_item(ARBO_FILE, len, &copy);
	if (!file) {
		free(root);
		return ARBO_ENOMEM;
	}
	if (root)
		t->root = root;
	memcpy(copy, name, len);
	file->name = copy;
	file->file = file;
	file->block = t->root;
	/* The files are in the order of their keys. */
	last = arbo_last_file(t);
	file->key = last ? last->key + 1 : 1;
	bazo_list_add_tail(&file->link, &t->files);
	t->nr_files++;
	*out = file;
	return 0;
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

/* Is the byte a character of a name level without quotes? */
static int is_plain(char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
	       (c >= '0' && c <= '9') || c == '_' || c == '-';
}

char arbo_escape(char c)
{
	switch (c) {
	case '"':
	case '\\':
	case '$':
		return c;
	case '\n':
		return 'n';
	case '\r':
		return 'r';
	case '\t':
		return 't';
	default:
		return 0;
	}
}

/*
 * Does the level need quotes in a file? `alone` tells that it is the only
 * level of a name: then a keyword needs quotes too.
 */
static int level_quoted(const char *name, int alone)
{
	static const char *const keywords[] = {
		"if", "elif", "else", "endif", "elseif", "elsif"
	};
	const char *s;
	size_t i;

	for (s = name; *s; s++)
		if (!is_plain(*s))
			return 1;
	if (s == name)
		return 1;
	for (i = 0; alone && i < sizeof(keywords) / sizeof(keywords[0]); i++)
		if (!strcmp(name, keywords[i]))
			return 1;
	return 0;
}

/* The length of a level, as it is written in a file. */
static size_t level_len(const char *name, int quoted)
{
	size_t len = 2;
	const char *s;

	if (!quoted)
		return strlen(name);
	for (s = name; *s; s++)
		len += arbo_escape(*s) ? 2 : 1;
	return len;
}

/* Write a level as it is written in a file. dst has level_len() bytes. */
static void level_put(char *dst, const char *name, int quoted)
{
	const char *s;
	char c;

	if (!quoted) {
		memcpy(dst, name, strlen(name));
		return;
	}
	*dst++ = '"';
	for (s = name; *s; s++) {
		c = arbo_escape(*s);
		if (c)
			*dst++ = '\\';
		*dst++ = c ? c : *s;
	}
	*dst = '"';
}

/* The node that the names in a file, a block or a branch start from. */
static struct arbo_node *base_node(const struct arbo_item *parent)
{
	return parent->kind == ARBO_BLOCK ? parent->node : parent->block;
}

/* Is a value or a block among the lines of its node? */
static int is_linked(const struct arbo_item *it)
{
	return it->node_link.next != NULL;
}

/* Is x a line of the node of `it`, of the same kind, among its lines? */
static int same_line(const struct arbo_item *x, const struct arbo_item *it)
{
	return x->node == it->node && x->kind == it->kind && is_linked(x);
}

/*
 * The line of its node that the line `it` goes after. `it` is after the
 * first line of the node and before the last one. Three searches take
 * turns, and the first one that finds the place ends them: back from the
 * last line of the node, and back and forth from `it` in its file, to the
 * next line of the node.
 */
static struct arbo_item *find_line(const struct arbo_item *it,
				   const struct bazo_list *lines)
{
	struct arbo_item *walk = last_line(lines);
	const struct arbo_item *back = doc_prev(it);
	const struct arbo_item *forth = doc_after(it);

	for (;;) {
		walk = prev_line(walk, lines);
		if (is_before(walk, it))
			return walk;
		if (back) {
			if (same_line(back, it))
				return (struct arbo_item *)back;
			back = doc_prev(back);
		}
		if (forth) {
			if (same_line(forth, it))
				return prev_line(forth, lines);
			forth = doc_next(forth);
		}
	}
}

/*
 * Put a value or a block into the lines of its node, at its place in the
 * document.
 */
static void link_item(struct arbo_item *it)
{
	struct arbo_node *node = it->node;
	struct bazo_list *lines;
	struct arbo_item *after;

	if (!node)
		return;
	lines = lines_of(it);
	/* A new line is most often after all the other lines. */
	after = last_line(lines);
	if (after && !is_before(after, it)) {
		if (is_before(it, first_line(lines)))
			after = NULL;
		else
			after = find_line(it, lines);
	}
	bazo_list_add(&it->node_link, after ? &after->node_link : lines);
	if (it->kind == ARBO_BLOCK)
		node->nr_blocks++;
	else
		node->nr_values++;
	settle(node, 0);
}

int arbo_item_add(struct arbo_item *parent, struct arbo_item *before,
		  enum arbo_kind kind, const struct arbo_piece *levels,
		  size_t nr, struct arbo_item **out)
{
	struct arbo_node *node = NULL;
	struct arbo_item *it;
	size_t len = 0;
	size_t part;
	char *name;
	size_t i;
	int quoted;
	int err = 0;

	/* The name, as it is written in a file. */
	for (i = 0; i < nr; i++) {
		quoted = level_quoted(levels[i].s, nr == 1);
		part = level_len(levels[i].s, quoted);
		if (part >= SIZE_MAX - len)
			return ARBO_ENOMEM;
		len += part + (i ? 1 : 0);
	}
	it = new_item(kind, len, &name);
	if (!it)
		return ARBO_ENOMEM;
	for (i = 0; i < nr; i++) {
		if (i)
			*name++ = '.';
		if (!i)
			it->name = name;
		quoted = level_quoted(levels[i].s, nr == 1);
		level_put(name, levels[i].s, quoted);
		name += level_len(levels[i].s, quoted);
	}
	it->file = parent->file;
	it->block = base_node(parent);

	/* Everything that needs memory comes first. */
	if (nr)
		err = get_node(it->block, levels, nr, &node);
	if (err) {
		free_item(it);
		return err;
	}
	insert_item(parent, before, it);
	it->node = node;
	link_item(it);
	*out = it;
	return 0;
}

/*
 * Take a value or a block out of the lines of its node. With `keep`, the
 * node stays when it has no line anymore: link_item() puts the item back.
 * Without `keep`, such a node is freed, and the caller frees the item.
 */
static void unlink_item(struct arbo_item *it, int keep)
{
	struct arbo_node *node = it->node;

	if (!node)
		return;
	bazo_list_del(&it->node_link);
	if (it->kind == ARBO_BLOCK)
		node->nr_blocks--;
	else
		node->nr_values--;
	settle(node, keep);
}

/*
 * Take an item and the items in it out of the lines of their nodes, from
 * the last item to the first one.
 */
static void unlink_items(struct arbo_item *top, int keep)
{
	struct arbo_item *it = top;
	struct arbo_item *x;

	for (;;) {
		while ((x = arbo_last(it)))
			it = x;
		for (;;) {
			unlink_item(it, keep);
			if (it == top)
				return;
			x = arbo_prev(it);
			if (x)
				break;
			it = it->parent;
		}
		it = x;
	}
}

/*
 * Put an item and the items in it back into the lines of their nodes,
 * from the first item to the last one.
 */
static void link_items(struct arbo_item *top)
{
	struct arbo_item *it = top;
	struct arbo_item *x;

	for (;;) {
		link_item(it);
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

void arbo_item_remove(struct arbo_item *it)
{
	unlink_items(it, 0);
	remove_item(it);
	free_items(it);
}

void arbo_file_remove(struct arbo *t, struct arbo_item *file)
{
	unlink_items(file, 0);
	bazo_list_del(&file->link);
	t->nr_files--;
	free_items(file);
	if (!t->nr_files) {
		/* A tree without files holds no memory. */
		free_node(t->root);
		arbo_init(t);
	}
}

/*
 * Move the items of `from` to the end of `to`. The lines of the nodes are
 * not put in order: the caller does that, or no line is between the lines
 * of `to` and the lines of `from`.
 */
static void take_items(struct arbo_item *to, struct arbo_item *from)
{
	struct arbo_item *it;

	while ((it = arbo_first(from))) {
		remove_item(it);
		insert_item(to, NULL, it);
	}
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
	struct arbo_item *x;
	int any = 0;

	for (it = arbo_first(parent); it; it = next) {
		next = arbo_next(it);
		if (!is_picked(it, pick))
			continue;
		any = 1;
		/* The lines of the branch take the place of the statement. */
		branch = arbo_first(it);
		ARBO_FOR_EACH_ITEM(x, branch)
			x->parent = parent;
		/* The statements among them are checked too. */
		if (branch->nr_items)
			next = arbo_first(branch);
		parent->nr_items += branch->nr_items;
		bazo_list_splice_tail(&branch->items, &it->link);
		remove_item(it);
		free_items(it);
	}
	/* The lines keep their order, so the nodes do not change. */
	if (any)
		renumber(parent);
}

/* Can the lines of an item go to the end of the item before it? */
static int fits(const struct arbo_item *prev, const struct arbo_item *it)
{
	if (prev->kind != it->kind)
		return 0;
	if (it->kind == ARBO_BLOCK)
		return prev->node == it->node;
	return it->kind == ARBO_IF && prev->nr_items == it->nr_items;
}

/*
 * Move the lines of the items from `row` up to `end` into `prev`, the
 * item before them. Each of them fits `prev`.
 */
static void join(struct arbo_item *prev, struct arbo_item *row,
		 struct arbo_item *end)
{
	int lists = prev->kind == ARBO_IF && prev->nr_items > 1;
	struct arbo_item *first = arbo_first(prev);
	struct arbo_item *mark = NULL;
	struct arbo_item *it;
	struct arbo_item *a;
	struct arbo_item *b;

	/*
	 * With one list, the lines keep their order. With more lists, the
	 * lines of a list go before the lines of the next lists of the
	 * items before it. So all lines after the first list of `prev`
	 * leave their nodes, the last line first. Then they come back at
	 * their new places, the first line first.
	 */
	if (lists) {
		for (it = end ? arbo_prev(end) : arbo_last(prev->parent);
		     it != prev; it = arbo_prev(it))
			unlink_items(it, 1);
		for (b = arbo_last(prev); b != first; b = arbo_prev(b))
			unlink_items(b, 1);
		mark = arbo_last(first);
	}
	for (it = row; it != end; it = arbo_next(it)) {
		if (prev->kind == ARBO_BLOCK) {
			take_items(prev, it);
			continue;
		}
		for (a = first, b = arbo_first(it); a;
		     a = arbo_next(a), b = arbo_next(b))
			take_items(a, b);
	}
	if (lists) {
		for (it = mark ? arbo_next(mark) : arbo_first(first); it;
		     it = arbo_next(it))
			link_items(it);
		for (b = arbo_next(first); b; b = arbo_next(b))
			link_items(b);
	}
}

void arbo_items_merge(struct arbo_item *parent, arbo_same_fn *same)
{
	struct arbo_item *prev;
	struct arbo_item *end;
	struct arbo_item *it;
	struct arbo_item *next;

	ARBO_FOR_EACH_ITEM(prev, parent) {
		/* The row: the items after `prev` that go into it. */
		end = arbo_next(prev);
		while (end && fits(prev, end) && same(prev, end))
			end = arbo_next(end);
		if (end == arbo_next(prev))
			continue;
		join(prev, arbo_next(prev), end);
		/* The items of the row have no lines now. */
		for (it = arbo_next(prev); it != end; it = next) {
			next = arbo_next(it);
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
	/* As in join(): the lines leave their nodes and come back. */
	unlink_items(it, 1);
	remove_item(it);
	insert_item(to, before, it);
	if (it->file != to->file)
		set_file(it, to->file);
	link_items(it);
}

int arbo_item_set_pieces(struct arbo_item *it,
			 const struct arbo_piece *pieces, size_t nr)
{
	struct arbo_piece *pc;
	const char **words;
	size_t size = 0;
	size_t nr_words = 0;
	int plain = 1;	/* no piece is a lookup, and each word is one piece */
	char *text;
	size_t i;

	/* One memory block: the pieces, the words and the text. */
	for (i = 0; i < nr; i++) {
		if (pieces[i].flags & ARBO_PIECE_WORD)
			nr_words++;
		if ((pieces[i].flags & ARBO_PIECE_LOOKUP) ||
		    !(pieces[i].flags & ARBO_PIECE_WORD))
			plain = 0;
		if (pieces[i].len >= SIZE_MAX - size)
			return ARBO_ENOMEM;
		size += pieces[i].len + 1;
	}
	if (nr + 1 > (SIZE_MAX - size) / (sizeof(*pc) + sizeof(*words)))
		return ARBO_ENOMEM;
	size += nr * sizeof(*pc);
	if (plain)
		size += (nr_words + 1) * sizeof(*words);
	pc = bazo_malloc(size);
	if (!pc)
		return ARBO_ENOMEM;

	words = (const char **)(pc + nr);
	text = (char *)(plain ? words + nr_words + 1 : words);
	for (i = 0; i < nr; i++) {
		memcpy(text, pieces[i].s, pieces[i].len);
		text[pieces[i].len] = '\0';
		pc[i] = pieces[i];
		pc[i].s = text;
		if (plain)
			words[i] = text;
		text += pieces[i].len + 1;
	}
	if (plain)
		words[nr_words] = NULL;
	free(it->mem);
	it->mem = pc;
	it->pieces = pc;
	it->nr_pieces = nr;
	it->words = plain ? words : NULL;
	it->nr_words = plain ? nr_words : 0;
	return 0;
}

int arbo_item_set_comment(struct arbo_item *it, int end, const char *text,
			  size_t len, int tight)
{
	const char **field = end ? &it->end_comment : &it->comment;
	unsigned flag = end ? ARBO_ITEM_END_TIGHT : ARBO_ITEM_TIGHT;
	char *copy = NULL;

	if (text) {
		/* A file cannot keep spaces at the end of a line. */
		while (len && (text[len - 1] == ' ' || text[len - 1] == '\t' ||
			       text[len - 1] == '\r'))
			len--;
		copy = bazo_malloc(len + 1);
		if (!copy)
			return ARBO_ENOMEM;
		memcpy(copy, text, len);
		copy[len] = '\0';
	}
	free((char *)*field);
	*field = copy;
	if (copy && len && tight)
		it->flags |= flag;
	else
		it->flags &= ~flag;
	return 0;
}

void arbo_item_set_cond(struct arbo_item *it, const struct arbo_cond *cond)
{
	free(it->mem);
	it->mem = cond->mem;
	it->cond = cond->root;
	it->expr = cond->text;
}

int arbo_verror(struct bazo_sbuf *msg, const char *file, size_t lineno,
		const char *fmt, va_list ap)
{
	size_t len;
	int err = 0;

	if (!msg)
		return ARBO_EDATA;
	len = msg->len;
	if (file && lineno)
		err = bazo_sbuf_addf(msg, "%s:%" PRIuMAX ": ", file,
				     (uintmax_t)lineno);
	else if (file)
		err = bazo_sbuf_addf(msg, "%s: ", file);
	if (!err)
		err = bazo_sbuf_vaddf(msg, fmt, ap);
	if (err) {
		bazo_sbuf_setlen(msg, len);
		return err;
	}
	return ARBO_EDATA;
}

struct arbo_node *arbo_child(const struct arbo_node *node, const char *name)
{
	return node ? bazo_smap_get(&node->index, name) : NULL;
}

/*
 * Read one byte of a name level at *sp, as it is written in a file. In
 * quotes, `\` and the character after it give one byte. Return 1 and set
 * *c, 0 at the end of the level, or -1 when the level is not valid.
 */
static int level_byte(const char **sp, int quoted, char *c)
{
	const char *s = *sp;

	if (!quoted) {
		if (!is_plain(*s))
			return 0;
		*c = *s;
		*sp = s + 1;
		return 1;
	}
	if (*s == '"') {
		*sp = s + 1;
		return 0;
	}
	if (!*s || *s == '$')
		return -1;
	if (*s != '\\') {
		*c = *s;
		*sp = s + 1;
		return 1;
	}
	s++;
	if (*s == 'n')
		*c = '\n';
	else if (*s == 'r')
		*c = '\r';
	else if (*s == 't')
		*c = '\t';
	else if (!*s || (is_plain(*s) && *s != '_' && *s != '-'))
		return -1;
	else
		*c = *s;
	*sp = s + 1;
	return 1;
}

/*
 * Find the child whose name is the level at `level`, which has len bytes
 * after its escapes. This is for a level that is too long for the buffer
 * of arbo_find().
 */
static struct arbo_node *find_long(const struct arbo_node *node,
				   const char *level, size_t len)
{
	int quoted = *level == '"';
	const char *name;
	const char *s;
	struct arbo_node *child;
	size_t j;
	char c;

	ARBO_FOR_EACH_CHILD(child, node) {
		name = child->name;
		s = level + quoted;
		for (j = 0; j < len && name[j]; j++)
			if (level_byte(&s, quoted, &c) <= 0 || name[j] != c)
				break;
		if (j == len && !name[j])
			return child;
	}
	return NULL;
}

struct arbo_node *arbo_find(const struct arbo_node *from, const char *path)
{
	struct arbo_node *node = (struct arbo_node *)from;
	const char *level;
	char name[128];
	size_t len;
	int quoted;
	int more;
	char c;

	while (node) {
		level = path;
		quoted = *path == '"';
		path += quoted;
		len = 0;
		while ((more = level_byte(&path, quoted, &c)) > 0) {
			if (len < sizeof(name) - 1)
				name[len] = c;
			len++;
		}
		if (more < 0 || !len || (*path && *path != '.'))
			return NULL;
		if (len < sizeof(name)) {
			/* The map needs a string with a 0 byte at the end. */
			name[len] = '\0';
			node = bazo_smap_get(&node->index, name);
		} else {
			node = find_long(node, level, len);
		}
		if (!*path)
			break;
		path++;
	}
	return node;
}

int arbo_path(const struct arbo_node *node, struct bazo_sbuf *sb)
{
	/* A path of one level: a keyword needs quotes. */
	int alone = node->parent && !node->parent->parent;
	const struct arbo_node *n;
	size_t len = 0;
	size_t part;
	char *end;
	int err;

	for (n = node; n->parent; n = n->parent) {
		part = level_len(n->name, level_quoted(n->name, alone)) +
		       (n == node ? 0 : 1);
		if (part > SIZE_MAX - len)
			return ARBO_ENOMEM;
		len += part;
	}
	if (!len)
		return 0;
	err = bazo_sbuf_grow(sb, len);
	if (err)
		return err;
	/* The levels are written from the last one to the first one. */
	end = sb->buf + sb->len + len;
	for (n = node; n->parent; n = n->parent) {
		if (n != node)
			*--end = '.';
		end -= level_len(n->name, level_quoted(n->name, alone));
		level_put(end, n->name, level_quoted(n->name, alone));
	}
	bazo_sbuf_setlen(sb, sb->len + len);
	return 0;
}
