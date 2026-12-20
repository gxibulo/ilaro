#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"
#include "bazo/svec/svec.h"

struct arbo_node arbo_empty = { .name = "" };

void arbo_init(struct arbo *t)
{
	memset(t, 0, sizeof(*t));
	t->root = &arbo_empty;
	bazo_svec_init(&t->files);
}

static void free_node(struct arbo_node *node)
{
	bazo_smap_release(&node->index);
	free(node->children);
	free(node->values);
	free(node->blocks);
	free(node);
}

static void free_if(struct arbo_if *stmt)
{
	size_t i;

	for (i = 0; i < stmt->nr; i++)
		free(stmt->branches[i].mem);
	free(stmt->branches);
	free(stmt);
}

void arbo_undo(struct arbo *t, const struct arbo_mark *mark)
{
	struct arbo_line *line;
	struct arbo_node *node;

	/* The newest line of the tree is also the newest line of its node. */
	while (t->nr_lines > mark->nr_lines) {
		line = t->lines[--t->nr_lines];
		if (line->is_block)
			line->node->nr_blocks--;
		else
			line->node->nr_values--;
		free(line);
	}
	while (t->nr_ifs > mark->nr_ifs)
		free_if(t->ifs[--t->nr_ifs]);
	/* The newest node of the tree is the last child of its parent. */
	while (t->nr_nodes > mark->nr_nodes) {
		node = t->nodes[--t->nr_nodes];
		if (node->parent) {
			bazo_smap_remove(&node->parent->index, node->name);
			node->parent->nr_children--;
		} else {
			t->root = &arbo_empty;
		}
		free_node(node);
	}
	while (t->files.nr > mark->nr_files)
		bazo_svec_pop(&t->files);
}

void arbo_release(struct arbo *t)
{
	struct arbo_mark none = { 0, 0, 0, 0 };

	arbo_undo(t, &none);
	free(t->lines);
	free(t->nodes);
	free(t->ifs);
	bazo_svec_release(&t->files);
	arbo_init(t);
}

/* Make a node. Its name is in the same memory, after the node. */
static struct arbo_node *new_node(const char *name)
{
	size_t len = strlen(name);
	struct arbo_node *node;

	if (len > SIZE_MAX - sizeof(*node) - 1)
		return NULL;
	node = bazo_calloc(1, sizeof(*node) + len + 1);
	if (!node)
		return NULL;
	memcpy(node + 1, name, len + 1);
	node->name = (const char *)(node + 1);
	return node;
}

int arbo_start(struct arbo *t, struct arbo_mark *mark)
{
	struct arbo_node *root;
	int err;

	if (t->root == &arbo_empty) {
		err = BAZO_ALLOC_GROW(t->nodes, 1, t->alloc_nodes);
		if (err)
			return err;
		root = new_node("");
		if (!root)
			return ARBO_ENOMEM;
		t->nodes[0] = root;
		t->nr_nodes = 1;
		t->root = root;
	}
	mark->nr_nodes = t->nr_nodes;
	mark->nr_lines = t->nr_lines;
	mark->nr_ifs = t->nr_ifs;
	mark->nr_files = t->files.nr;
	return 0;
}

int arbo_add_file(struct arbo *t, const char *name, const char **out)
{
	int err = bazo_svec_push(&t->files, name);

	if (err)
		return err;
	*out = t->files.v[t->files.nr - 1];
	return 0;
}

int arbo_get_child(struct arbo *t, struct arbo_node *parent,
		   const char *name, struct arbo_node **out)
{
	struct arbo_node *node = bazo_smap_get(&parent->index, name);
	int err;

	if (node) {
		*out = node;
		return 0;
	}
	err = BAZO_ALLOC_GROW(t->nodes, t->nr_nodes + 1, t->alloc_nodes);
	if (!err)
		err = BAZO_ALLOC_GROW(parent->children, parent->nr_children + 1,
				      parent->alloc_children);
	if (err)
		return err;
	node = new_node(name);
	if (!node)
		return ARBO_ENOMEM;
	err = bazo_smap_put(&parent->index, name, node, NULL);
	if (err) {
		free_node(node);
		return err;
	}
	node->parent = parent;
	node->id = t->nr_nodes;
	parent->children[parent->nr_children++] = node;
	t->nodes[t->nr_nodes++] = node;
	*out = node;
	return 0;
}

int arbo_add_line(struct arbo *t, const struct arbo_line *tmpl,
		  const struct arbo_piece *pieces, size_t nr)
{
	struct arbo_node *node = tmpl->node;
	struct arbo_line *line;
	struct arbo_piece *pc;
	const char **words;
	size_t size = sizeof(*line);
	size_t nr_words = 0;
	int plain = 1;	/* no piece is a lookup, and each word is one piece */
	char *text;
	size_t i;
	int err;

	err = BAZO_ALLOC_GROW(t->lines, t->nr_lines + 1, t->alloc_lines);
	if (!err && tmpl->is_block)
		err = BAZO_ALLOC_GROW(node->blocks, node->nr_blocks + 1,
				      node->alloc_blocks);
	else if (!err)
		err = BAZO_ALLOC_GROW(node->values, node->nr_values + 1,
				      node->alloc_values);
	if (err)
		return err;

	/* One memory block: the line, the pieces, the words and the text. */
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
	line = bazo_malloc(size);
	if (!line)
		return ARBO_ENOMEM;

	*line = *tmpl;
	pc = (struct arbo_piece *)(line + 1);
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
	line->pieces = pc;
	line->nr_pieces = nr;
	line->words = plain ? words : NULL;
	line->nr_words = plain ? nr_words : 0;

	if (line->is_block)
		node->blocks[node->nr_blocks++] = line;
	else
		node->values[node->nr_values++] = line;
	t->lines[t->nr_lines++] = line;
	return 0;
}

int arbo_add_if(struct arbo *t, struct arbo_if **out)
{
	struct arbo_if *stmt;
	int err;

	err = BAZO_ALLOC_GROW(t->ifs, t->nr_ifs + 1, t->alloc_ifs);
	if (err)
		return err;
	stmt = bazo_calloc(1, sizeof(*stmt));
	if (!stmt)
		return ARBO_ENOMEM;
	t->ifs[t->nr_ifs++] = stmt;
	*out = stmt;
	return 0;
}

int arbo_verror(struct bazo_sbuf *msg, const char *file, size_t lineno,
		const char *fmt, va_list ap)
{
	size_t len;
	int err;

	if (!msg)
		return ARBO_EDATA;
	len = msg->len;
	if (file) {
		err = bazo_sbuf_addf(msg, "%s:%" PRIuMAX ": ", file,
				     (uintmax_t)lineno);
		if (err)
			return err;
	}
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

/* Find the child whose name is the first len bytes of `name`. */
static struct arbo_node *find_child(const struct arbo_node *node,
				    const char *name, size_t len)
{
	const char *s;
	size_t i;

	for (i = 0; i < node->nr_children; i++) {
		s = node->children[i]->name;
		if (!strncmp(s, name, len) && !s[len])
			return node->children[i];
	}
	return NULL;
}

struct arbo_node *arbo_find(const struct arbo_node *from, const char *path)
{
	struct arbo_node *node = (struct arbo_node *)from;
	const char *dot;
	char name[128];
	size_t len;

	while (node) {
		dot = strchr(path, '.');
		len = dot ? (size_t)(dot - path) : strlen(path);
		if (len < sizeof(name)) {
			/* The map needs a string with a 0 byte at the end. */
			memcpy(name, path, len);
			name[len] = '\0';
			node = bazo_smap_get(&node->index, name);
		} else {
			/* A long level: compare it with each child. */
			node = find_child(node, path, len);
		}
		if (!dot)
			break;
		path = dot + 1;
	}
	return node;
}

/* Has the level only letters, digits, `_` and `-`? Then it needs no quotes. */
static int is_plain(const char *name)
{
	const char *s;

	for (s = name; *s; s++)
		if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') ||
		      (*s >= '0' && *s <= '9') || *s == '_' || *s == '-'))
			return 0;
	return s > name;
}

/* The length of a level, as it is written in a file. */
static size_t level_len(const char *name)
{
	size_t len = 2;
	const char *s;

	if (is_plain(name))
		return strlen(name);
	for (s = name; *s; s++)
		len += *s == '"' || *s == '\\' || *s == '$' ? 2 : 1;
	return len;
}

/* Write a level as it is written in a file. dst has level_len() bytes. */
static void level_put(char *dst, const char *name)
{
	const char *s;

	if (is_plain(name)) {
		memcpy(dst, name, strlen(name));
		return;
	}
	*dst++ = '"';
	for (s = name; *s; s++) {
		if (*s == '"' || *s == '\\' || *s == '$')
			*dst++ = '\\';
		*dst++ = *s;
	}
	*dst = '"';
}

int arbo_path(const struct arbo_node *node, struct bazo_sbuf *sb)
{
	const struct arbo_node *n;
	size_t len = 0;
	size_t part;
	char *end;
	int err;

	for (n = node; n->parent; n = n->parent) {
		part = level_len(n->name) + (n == node ? 0 : 1);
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
		end -= level_len(n->name);
		level_put(end, n->name);
	}
	bazo_sbuf_setlen(sb, sb->len + len);
	return 0;
}
