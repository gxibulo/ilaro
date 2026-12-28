#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/alloc/alloc.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"

/* A part of the memory of a tree. The parts are freed with the tree. */
struct arbo_mem {
	struct arbo_mem *next;
	size_t used;
	size_t size;
};

/* Every address in the memory is a multiple of this. */
#define ALIGN 16u
#define MEM_HEAD ((sizeof(struct arbo_mem) + ALIGN - 1) / ALIGN * ALIGN)
#define MEM_SIZE ((size_t)65536 - MEM_HEAD - 64)

/* Get memory for a part of a tree, with zeros. */
static void *take(struct arbo_tree *t, size_t size)
{
	struct arbo_mem *m = t->mem;
	size_t n;
	void *p;

	if (size > SIZE_MAX - MEM_HEAD - ALIGN)
		return NULL;
	size = (size + ALIGN - 1) / ALIGN * ALIGN;
	if (!m || m->size - m->used < size) {
		n = size > MEM_SIZE ? size : MEM_SIZE;
		m = bazo_malloc(MEM_HEAD + n);
		if (!m)
			return NULL;
		m->next = t->mem;
		m->used = 0;
		m->size = n;
		t->mem = m;
	}
	p = (char *)m + MEM_HEAD + m->used;
	m->used += size;
	return memset(p, 0, size);
}

static void init_node(struct arbo_node *node, const char *name)
{
	node->name = name;
	bazo_list_init(&node->children);
	bazo_list_init(&node->values);
	bazo_list_init(&node->blocks);
	bazo_smap_init(&node->index);
}

struct arbo_tree *arbo_tree_new(void)
{
	struct arbo_tree *t = bazo_calloc(1, sizeof(*t));

	if (t)
		init_node(&t->root, "");
	return t;
}

/* Free the maps of a node and of the nodes under it. */
static void release_maps(struct arbo_node *top)
{
	struct arbo_node *node = top;
	struct arbo_node *x;

	while (node) {
		bazo_smap_release(&node->index);
		x = BAZO_LIST_FIRST_ENTRY(&node->children, struct arbo_node,
					  link);
		while (!x && node != top) {
			x = BAZO_LIST_NEXT_ENTRY(node, &node->parent->children,
						 struct arbo_node, link);
			if (!x)
				node = node->parent;
		}
		node = x;
	}
}

void arbo_free_nodes(struct arbo_node *root)
{
	struct arbo_tree *t = (struct arbo_tree *)root;
	struct arbo_mem *m;

	if (!root)
		return;
	/* The maps have memory of their own. */
	release_maps(root);
	while ((m = t->mem)) {
		t->mem = m->next;
		free(m);
	}
	free(t->files);
	free(t);
}

const char *arbo_tree_str(struct arbo_tree *t, const char *s)
{
	size_t size = strlen(s) + 1;
	char *copy = take(t, size);

	return copy ? memcpy(copy, s, size) : NULL;
}

struct arbo_file *arbo_tree_file(struct arbo_tree *t, const char *name,
				 const struct arbo_file *from, size_t lineno)
{
	struct arbo_file *file = take(t, sizeof(*file));

	if (!file || BAZO_ALLOC_GROW(t->files, t->nr_files + 1, t->alloc))
		return NULL;
	file->name = name;
	file->from = from;
	file->lineno = lineno;
	file->nr = t->nr_files;
	t->files[t->nr_files++] = file;
	return file;
}

/* The child of a node whose name is the len bytes at `name`. */
static struct arbo_node *child_of(const struct arbo_node *node,
				  const char *name, size_t len)
{
	struct arbo_node *child;
	char buf[128];

	/* The last level has the 0 byte that the map needs. */
	if (!name[len])
		return bazo_smap_get(&node->index, name);
	if (len < sizeof(buf)) {
		memcpy(buf, name, len);
		buf[len] = '\0';
		return bazo_smap_get(&node->index, buf);
	}
	ARBO_FOR_EACH_CHILD(child, node)
		if (!strncmp(child->name, name, len) && !child->name[len])
			return child;
	return NULL;
}

/* Make a node. Its name is the len bytes at `name`. */
static struct arbo_node *new_node(struct arbo_tree *t,
				  struct arbo_node *parent, const char *name,
				  size_t len)
{
	struct arbo_node *node = take(t, sizeof(*node) + len + 1);

	if (!node)
		return NULL;
	memcpy(node + 1, name, len);
	init_node(node, (const char *)(node + 1));
	node->parent = parent;
	node->nr = ++t->nr_nodes;
	if (bazo_smap_put(&parent->index, node->name, node, NULL))
		return NULL;
	bazo_list_add_tail(&node->link, &parent->children);
	parent->nr_children++;
	return node;
}

struct arbo_node *arbo_tree_node(struct arbo_tree *t, struct arbo_node *node,
				 const char *path)
{
	struct arbo_node *child;
	size_t len;

	do {
		len = strcspn(path, ".");
		child = child_of(node, path, len);
		if (!child)
			child = new_node(t, node, path, len);
		if (!child)
			return NULL;
		node = child;
		path += len;
	} while (*path++);
	return node;
}

void arbo_tree_drop(struct arbo_node *node)
{
	bazo_smap_remove(&node->parent->index, node->name);
	bazo_smap_release(&node->index);
	bazo_list_del(&node->link);
	node->parent->nr_children--;
}

struct arbo_line *arbo_tree_line(struct arbo_tree *t, struct bazo_list *list,
				 size_t *nr, const struct arbo_file *file,
				 size_t lineno)
{
	struct arbo_line *line = take(t, sizeof(*line));

	if (!line)
		return NULL;
	line->file = file;
	line->lineno = lineno;
	bazo_list_add_tail(&line->link, list);
	(*nr)++;
	return line;
}

int arbo_tree_words(struct arbo_tree *t, struct arbo_line *line,
		    const struct arbo_piece *pieces, size_t nr)
{
	struct arbo_text text;
	void *mem;

	arbo_text_size(&text, pieces, nr);
	mem = text.size ? take(t, text.size) : NULL;
	if (!mem)
		return ARBO_ENOMEM;
	arbo_text_copy(&text, mem, pieces, nr);
	line->pieces = text.pieces;
	line->nr_pieces = nr;
	line->words = text.words;
	line->nr_words = text.nr_words;
	return 0;
}

int arbo_put_place(struct bazo_sbuf *sb, const char *file, size_t lineno)
{
	if (!lineno)
		return bazo_sbuf_addstr(sb, file);
	return bazo_sbuf_addf(sb, "%s:%" PRIuMAX, file, (uintmax_t)lineno);
}

int arbo_put_from(struct bazo_sbuf *sb, const struct arbo_file *file)
{
	int err = 0;

	for (; !err && file->from; file = file->from) {
		err = bazo_sbuf_addstr(sb, "\n  included from ");
		if (!err)
			err = arbo_put_place(sb, file->from->name,
					     file->lineno);
	}
	return err;
}

int arbo_verror(struct bazo_sbuf *msg, const struct arbo_file *file,
		size_t lineno, const char *fmt, va_list ap)
{
	size_t len;
	int err = 0;

	if (!msg)
		return ARBO_EDATA;
	len = msg->len;
	if (file && !(err = arbo_put_place(msg, file->name, lineno)))
		err = bazo_sbuf_addstr(msg, ": ");
	if (!err)
		err = bazo_sbuf_vaddf(msg, fmt, ap);
	if (!err && file)
		err = arbo_put_from(msg, file);
	if (err) {
		bazo_sbuf_setlen(msg, len);
		return err;
	}
	return ARBO_EDATA;
}

/* A file on the disk, while the nodes are made. It is read only once. */
struct source {
	const char *name;
	const struct arbo_item *items;
	struct arbo_item *own;		/* NULL for the file of the program */
};

/* A file around a line: the file of the line, or one that includes it. */
struct open_file {
	const struct arbo_file *file;
	const struct arbo_item *line;	/* the `include`, or NULL */
	const struct arbo_node *node;	/* the block that gets the lines */
};

/* What the functions of one arbo_expand_items() share. */
struct build {
	struct arbo_tree *t;
	const char *const *dirs;
	struct bazo_sbuf *msg;
	struct bazo_smap sources;	/* struct source, by file id */
	struct open_file *files;	/* the last one is the file of a line */
	size_t nr_files;
	size_t alloc;
};

static int error(const struct build *b, const struct arbo_file *file,
		 size_t lineno, const char *fmt, ...) BAZO_PRINTF(4, 5);

static int error(const struct build *b, const struct arbo_file *file,
		 size_t lineno, const char *fmt, ...)
{
	va_list ap;
	int err;

	va_start(ap, fmt);
	err = arbo_verror(b->msg, file, lineno, fmt, ap);
	va_end(ap);
	return err;
}

/* Remember a file under its id. The items are freed after an error too. */
static struct source *add_source(struct build *b, const char *id,
				 const char *name, struct arbo_item *own)
{
	struct source *src = bazo_malloc(sizeof(*src));

	if (src) {
		src->name = arbo_tree_str(b->t, name);
		src->items = own;
		src->own = own;
	}
	if (!src || !src->name || bazo_smap_put(&b->sources, id, src, NULL)) {
		arbo_free_items(own);
		free(src);
		return NULL;
	}
	return src;
}

static void free_sources(struct build *b)
{
	struct source *src;
	size_t cursor = 0;
	const char *id;
	void *val;

	while (bazo_smap_iter(&b->sources, &cursor, &id, &val)) {
		src = val;
		arbo_free_items(src->own);
		free(src);
	}
	bazo_smap_release(&b->sources);
}

/* Read the file that an `include` line of `file` names, and parse it. */
static int read_source(struct build *b, const struct arbo_item *it,
		       const struct arbo_file *file, const char *name,
		       const char *id, struct source **src)
{
	struct arbo_file new = { name, file, it->lineno, 0 };
	size_t len = b->msg ? b->msg->len : 0;
	struct arbo_item *items;
	int err;

	err = arbo_parse_file(name, NULL, &items, b->msg);
	if (!err) {
		*src = add_source(b, id, name, items);
		return *src ? 0 : ARBO_ENOMEM;
	}
	/* A message for a line of the new file needs the `include` lines. */
	if (err == ARBO_EDATA && b->msg && arbo_put_from(b->msg, &new)) {
		bazo_sbuf_setlen(b->msg, len);
		err = ARBO_ENOMEM;
	}
	return err;
}

/* Get the file that an `include` line of `file` names. */
static int get_source(struct build *b, const struct arbo_item *it,
		      const struct arbo_file *file, struct source **src)
{
	const char *path = it->pieces->s;
	struct bazo_sbuf name = BAZO_SBUF_INIT;
	struct bazo_sbuf id = BAZO_SBUF_INIT;
	int err;

	err = arbo_include_find(file->name, path, b->dirs, &name, &id);
	if (!err) {
		*src = bazo_smap_get(&b->sources, id.buf);
		if (!*src && !(err = arbo_include_shorten(&name, id.buf)))
			err = read_source(b, it, file, name.buf, id.buf, src);
	}
	if (err && err != ARBO_EDATA && err != ARBO_ENOMEM)
		err = error(b, file, it->lineno, "cannot read '%s': %s", path,
			    arbo_strerror(err));
	bazo_sbuf_release(&name);
	bazo_sbuf_release(&id);
	return err;
}

/* Go into a file: into the first one, or into the one of an `include`. */
static int open_file(struct build *b, const char *name,
		     const struct arbo_item *line,
		     const struct arbo_node *node)
{
	struct open_file *o;
	size_t nr = b->nr_files;

	if (BAZO_ALLOC_GROW(b->files, nr + 1, b->alloc))
		return ARBO_ENOMEM;
	o = &b->files[nr];
	o->file = arbo_tree_file(b->t, name, nr ? o[-1].file : NULL,
				 line ? line->lineno : 0);
	o->line = line;
	o->node = node;
	b->nr_files++;
	return o->file ? 0 : ARBO_ENOMEM;
}

/*
 * An `include` line in a block. *items is the file that it names. It stays
 * NULL when the line adds nothing: the lines of this file are added to the
 * block now, or the block has them from another line in the same `if`.
 */
static int include(struct build *b, const struct arbo_item *it,
		   const struct arbo_file *file, struct arbo_node *node,
		   const struct arbo_branch *branch,
		   const struct arbo_item **items)
{
	struct arbo_included *in;
	struct source *src = NULL;
	size_t i;
	int err;

	err = get_source(b, it, file, &src);
	if (err)
		return err;
	for (i = b->nr_files; i && b->files[i - 1].node == node; i--)
		if (b->files[i - 1].file->name == src->name)
			return 0;
	for (in = node->included; in; in = in->next)
		if (in->name == src->name && in->branch == branch)
			return 0;

	in = take(b->t, sizeof(*in));
	if (!in)
		return ARBO_ENOMEM;
	in->name = src->name;
	in->branch = branch;
	in->next = node->included;
	node->included = in;
	*items = src->items;
	return open_file(b, src->name, it, node);
}

/* Copy an expression. Its depth has a limit, so the calls have one too. */
static struct arbo_expr *copy_expr(struct arbo_tree *t,
				   const struct arbo_expr *x)
{
	struct arbo_expr *copy = take(t, sizeof(*copy));
	const struct arbo_expr **link;
	const struct arbo_expr *arg;
	struct arbo_expr *new;
	struct arbo_text text;
	void *mem;

	if (!copy)
		return NULL;
	copy->op = x->op;
	copy->lone = x->lone;
	if (x->op == ARBO_OP_OPERAND) {
		arbo_text_size(&text, x->pieces, x->nr_pieces);
		mem = text.size ? take(t, text.size) : NULL;
		if (!mem)
			return NULL;
		arbo_text_copy(&text, mem, x->pieces, x->nr_pieces);
		copy->pieces = text.pieces;
		copy->nr_pieces = x->nr_pieces;
	}
	link = &copy->first;
	for (arg = x->first; arg; arg = arg->next) {
		new = copy_expr(t, arg);
		if (!new)
			return NULL;
		*link = new;
		link = &new->next;
	}
	return copy;
}

/* An `if` statement. *branch changes to its first branch. */
static int add_if(struct build *b, const struct arbo_item *stmt,
		  const struct arbo_file *file, const struct arbo_node *node,
		  const struct arbo_branch **branch)
{
	const struct arbo_branch *up = *branch;
	struct arbo_branch *v = take(b->t, stmt->nr_items * sizeof(*v));
	const struct arbo_item *it;
	size_t i = 0;

	if (!v)
		return ARBO_ENOMEM;
	if (up && up->depth == ARBO_MAX_DEPTH)
		return error(b, file, stmt->lineno, "more than %d 'if' "
			     "statements inside each other", ARBO_MAX_DEPTH);
	ARBO_FOR_EACH_ITEM(it, stmt) {
		v[i].up = up;
		v[i].nr = i;
		v[i].total = stmt->nr_items;
		v[i].depth = up ? up->depth + 1 : 1;
		v[i].node = node;
		v[i].file = file;
		v[i].lineno = it->lineno;
		if (it->cond && !(v[i].expr = copy_expr(b->t, it->cond)))
			return ARBO_ENOMEM;
		i++;
	}
	*branch = v;
	return 0;
}

/* A value line. It goes to its node under `block`. */
static int add_value(struct build *b, const struct arbo_item *it,
		     const struct arbo_file *file, struct arbo_node *block,
		     const struct arbo_branch *branch)
{
	struct arbo_node *node = arbo_tree_node(b->t, block, it->name);
	struct arbo_line *line;

	if (!node || !(line = arbo_tree_line(b->t, &node->values,
					     &node->nr_values, file,
					     it->lineno)))
		return ARBO_ENOMEM;
	line->branch = branch;
	line->is_text = it->is_text;
	return arbo_tree_words(b->t, line, it->pieces, it->nr_pieces);
}

/* The first line of a block. *node changes to the node of the block. */
static int add_block(struct build *b, const struct arbo_item *it,
		     const struct arbo_file *file,
		     const struct arbo_branch *branch, struct arbo_node **node)
{
	struct arbo_line *line;

	*node = arbo_tree_node(b->t, *node, it->name);
	if (!*node || !(line = arbo_tree_line(b->t, &(*node)->blocks,
					      &(*node)->nr_blocks, file,
					      it->lineno)))
		return ARBO_ENOMEM;
	line->branch = branch;
	return 0;
}

/* The node some levels above a node. */
static struct arbo_node *higher(struct arbo_node *node, size_t nr)
{
	while (nr--)
		node = node->parent;
	return node;
}

/* Is one of the `include` lines around a line in this block? */
static int is_open(const struct build *b, const struct arbo_item *block)
{
	const struct arbo_item *it;
	size_t i;

	for (i = 1; i < b->nr_files; i++)
		for (it = b->files[i].line->parent; it; it = it->parent)
			if (it == block)
				return 1;
	return 0;
}

/* The item, or the first one after it that is not a block in itself. */
static const struct arbo_item *skip_open(const struct build *b,
					 const struct arbo_item *it)
{
	while (it && it->kind == ARBO_BLOCK && is_open(b, it))
		it = arbo_next(it);
	return it;
}

/* Add the lines of a file, with the lines of the files that it includes. */
static int add_lines(struct build *b, const struct arbo_item *it)
{
	const struct arbo_branch *branch = NULL;	/* around `it` */
	struct arbo_node *node = &b->t->root;		/* the block of `it` */
	const struct arbo_file *file;
	const struct arbo_item *x;
	int err = 0;

	for (;;) {
		file = b->files[b->nr_files - 1].file;
		x = NULL;
		if (it->kind == ARBO_VALUE)
			err = add_value(b, it, file, node, branch);
		else if (it->kind == ARBO_BLOCK)
			err = add_block(b, it, file, branch, &node);
		else if (it->kind == ARBO_IF)
			err = add_if(b, it, file, node, &branch);
		else if (it->kind == ARBO_INCLUDE)
			err = include(b, it, file, node, branch, &x);
		if (err)
			return err;
		if (!x)
			x = skip_open(b, arbo_first(it));
		while (!x) {
			/* The item ends, and maybe the one that holds it. */
			if (it->kind == ARBO_BLOCK)
				node = higher(node, it->nr_levels);
			if (it->kind == ARBO_BRANCH)
				branch = arbo_next(it) ? branch + 1 :
							 branch->up;
			if (it->kind == ARBO_FILE) {
				/* Go on after the `include` line. */
				it = b->files[--b->nr_files].line;
				if (!it)
					return 0;
			}
			x = skip_open(b, arbo_next(it));
			if (!x)
				it = it->parent;
		}
		it = x;
	}
}

/* Start with the file of the program. */
static int add_first(struct build *b, const struct arbo_item *items)
{
	struct bazo_sbuf id = BAZO_SBUF_INIT;
	const char *name = items->name;
	struct source *src;
	int err;

	/* The name of a text from memory can be one that no file has. */
	err = bazo_file_id(name, &id);
	if (!err) {
		src = add_source(b, id.buf, name, NULL);
		name = src ? src->name : NULL;
		if (src)
			src->items = items;
	} else if (err != ARBO_ENOMEM) {
		name = arbo_tree_str(b->t, name);
	}
	bazo_sbuf_release(&id);
	if (err == ARBO_ENOMEM || !name)
		return ARBO_ENOMEM;
	err = open_file(b, name, NULL, &b->t->root);
	return err ? err : add_lines(b, items);
}

int arbo_expand_items(const struct arbo_item *file, const char *const *dirs,
		      struct arbo_node **out, struct bazo_sbuf *msg)
{
	struct build b = { NULL, dirs, msg, BAZO_SMAP_INIT, NULL, 0, 0 };
	int err;

	if (file->kind != ARBO_FILE)
		return ARBO_EINVAL;
	b.t = arbo_tree_new();
	if (!b.t)
		return ARBO_ENOMEM;
	err = add_first(&b, file);
	free_sources(&b);
	free(b.files);
	if (err)
		arbo_free_nodes(&b.t->root);
	else
		*out = &b.t->root;
	return err;
}

struct arbo_node *arbo_child(const struct arbo_node *node, const char *name)
{
	return node ? bazo_smap_get(&node->index, name) : NULL;
}

struct arbo_node *arbo_find(const struct arbo_node *from, const char *path)
{
	struct arbo_node *node = (struct arbo_node *)from;
	size_t len;

	if (!node)
		return NULL;
	do {
		len = strcspn(path, ".");
		node = child_of(node, path, len);
		path += len;
	} while (node && *path++);
	return node;
}

int arbo_path(const struct arbo_node *node, struct bazo_sbuf *sb)
{
	const struct arbo_node *n;
	size_t len = 0;
	size_t part;
	char *end;
	int err;

	for (n = node; n->parent; n = n->parent)
		len += strlen(n->name) + (n == node ? 0 : 1);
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
		part = strlen(n->name);
		end -= part;
		memcpy(end, n->name, part);
	}
	bazo_sbuf_setlen(sb, sb->len + len);
	return 0;
}

/* The tree of a node. The root is its first member. */
static struct arbo_tree *tree_of(struct arbo_node *node)
{
	while (node->parent)
		node = node->parent;
	return (struct arbo_tree *)node;
}

/* Is `node` the node `top`, or a node under it? */
static int is_in(const struct arbo_node *node, const struct arbo_node *top)
{
	while (node && node != top)
		node = node->parent;
	return node != NULL;
}

/* The branches of an `if` in a copied node, and their copies. */
struct copied_if {
	const struct arbo_branch *from;
	const struct arbo_branch *to;
};

/* What the functions of one arbo_copy_node() share. */
struct copy {
	struct arbo_tree *t;
	const struct arbo_node *from;
	struct arbo_node *to;
	const struct arbo_branch *in;	/* the `if` around the copy, or NULL */
	struct copied_if *ifs;
	size_t nr_ifs;
	size_t alloc;
};

/* The copy of a node, which is `from` or a node under it. */
static struct arbo_node *copy_of(const struct copy *c,
				 const struct arbo_node *node)
{
	if (node == c->from)
		return c->to;
	return arbo_child(copy_of(c, node->parent), node->name);
}

/*
 * The branch for a copied line. The names in a condition are searched from
 * the block around the `if`. So an `if` in the copied node is copied too,
 * and an `if` around the node stays as it is. When the copy is in an `if`,
 * all `if`s of the line are copied into it.
 */
static int copy_branch(struct copy *c, const struct arbo_branch *branch,
		       const struct arbo_branch **out)
{
	const struct arbo_branch *stack[ARBO_MAX_DEPTH];
	const struct arbo_branch *first;
	struct arbo_branch *v;
	size_t depth = 0;
	size_t i;

	for (; branch && (c->in || is_in(branch->node, c->from));
	     branch = branch->up)
		stack[depth++] = branch;
	*out = branch ? branch : c->in;
	if (depth + (*out ? (*out)->depth : 0) > ARBO_MAX_DEPTH)
		return ARBO_EINVAL;
	while (depth--) {
		branch = stack[depth];
		first = branch - branch->nr;
		for (i = c->nr_ifs; i && c->ifs[i - 1].from != first; i--)
			;
		if (!i) {
			v = take(c->t, first->total * sizeof(*v));
			if (!v || BAZO_ALLOC_GROW(c->ifs, c->nr_ifs + 1,
						  c->alloc))
				return ARBO_ENOMEM;
			for (i = 0; i < first->total; i++) {
				v[i] = first[i];
				v[i].up = *out;
				v[i].depth = *out ? (*out)->depth + 1 : 1;
				if (is_in(first[i].node, c->from))
					v[i].node = copy_of(c, first[i].node);
			}
			c->ifs[c->nr_ifs].from = first;
			c->ifs[c->nr_ifs].to = v;
			i = ++c->nr_ifs;
		}
		*out = c->ifs[i - 1].to + branch->nr;
	}
	return 0;
}

/* Copy a line. The words stay in the memory of the tree, so both use them. */
static int copy_line(struct copy *c, const struct arbo_line *line,
		     struct bazo_list *list, size_t *nr)
{
	struct arbo_line *new = arbo_tree_line(c->t, list, nr, line->file,
					       line->lineno);

	if (!new)
		return ARBO_ENOMEM;
	new->words = line->words;
	new->nr_words = line->nr_words;
	new->is_text = line->is_text;
	new->pieces = line->pieces;
	new->nr_pieces = line->nr_pieces;
	return copy_branch(c, line->branch, &new->branch);
}

/* Copy the lines of one node. */
static int copy_lines(struct copy *c, const struct arbo_node *from,
		      struct arbo_node *to)
{
	const struct arbo_line *line;
	int err = 0;

	ARBO_FOR_EACH_VALUE(line, from)
		if (!err)
			err = copy_line(c, line, &to->values, &to->nr_values);
	ARBO_FOR_EACH_BLOCK(line, from)
		if (!err)
			err = copy_line(c, line, &to->blocks, &to->nr_blocks);
	return err;
}

int arbo_in_same_if(const struct arbo_line *line,
		    const struct arbo_line *other)
{
	const struct arbo_branch *b = other->branch;

	while (b && b != line->branch)
		b = b->up;
	return b == line->branch;
}

int arbo_copy_node(const struct arbo_node *node, struct arbo_node *parent,
		   const char *name, const struct arbo_line *line,
		   struct arbo_node **out)
{
	struct copy c = { NULL, NULL, NULL, NULL, NULL, 0, 0 };
	const struct arbo_node *from = node;
	const struct arbo_node *x;
	struct arbo_name levels;
	struct arbo_node *to;
	int err;

	err = arbo_scan_name(name, &levels);
	if (err)
		return err;
	if (levels.nr != 1)
		err = ARBO_EINVAL;
	arbo_name_release(&levels);
	if (err || arbo_child(parent, name) || is_in(parent, node) ||
	    tree_of(parent) != tree_of((struct arbo_node *)node))
		return ARBO_EINVAL;

	c.t = tree_of(parent);
	c.from = node;
	c.in = line ? line->branch : NULL;
	c.to = to = arbo_tree_node(c.t, parent, name);
	err = to ? copy_lines(&c, from, to) : ARBO_ENOMEM;
	while (!err) {
		x = BAZO_LIST_FIRST_ENTRY(&from->children, struct arbo_node,
					  link);
		while (!x && from != node) {
			x = BAZO_LIST_NEXT_ENTRY(from, &from->parent->children,
						 struct arbo_node, link);
			from = from->parent;
			to = to->parent;
		}
		if (!x)
			break;
		from = x;
		to = arbo_tree_node(c.t, to, x->name);
		err = to ? copy_lines(&c, from, to) : ARBO_ENOMEM;
	}
	free(c.ifs);
	if (err && c.to)
		arbo_remove_node(c.to);
	if (!err && out)
		*out = c.to;
	return err;
}

void arbo_remove_node(struct arbo_node *node)
{
	release_maps(node);
	arbo_tree_drop(node);
}

int arbo_set_value(struct arbo_node *parent, const char *name,
		   const char *text, const char *file, size_t lineno)
{
	struct arbo_tree *t = tree_of(parent);
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_item *items = NULL;
	const struct arbo_item *it = NULL;
	const struct arbo_file *f;
	struct bazo_list list;
	struct arbo_line *line;
	struct arbo_node *node;
	size_t nr = 0;
	int err;

	err = bazo_sbuf_addf(&sb, "%s %s\n", name, text);
	if (!err)
		err = arbo_parse_text("", sb.buf, sb.len, NULL, &items, NULL);
	if (!err)
		it = arbo_first(items);
	if (err == ARBO_EDATA ||
	    (!err && (!it || it->kind != ARBO_VALUE || arbo_next(it) ||
		      strcmp(it->name, name))))
		err = ARBO_EINVAL;
	if (!err) {
		bazo_list_init(&list);
		file = arbo_tree_str(t, file);
		f = file ? arbo_tree_file(t, file, NULL, 0) : NULL;
		line = f ? arbo_tree_line(t, &list, &nr, f, lineno) : NULL;
		if (!line ||
		    arbo_tree_words(t, line, it->pieces, it->nr_pieces) ||
		    !(node = arbo_tree_node(t, parent, it->name))) {
			err = ARBO_ENOMEM;
		} else {
			line->is_text = it->is_text;
			bazo_list_init(&node->values);
			bazo_list_splice_tail(&list, &node->values);
			node->nr_values = 1;
		}
	}
	arbo_free_items(items);
	bazo_sbuf_release(&sb);
	return err;
}
