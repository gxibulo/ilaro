#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/path/path.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "test.h"

/*
 * Is the list whole? Each link points back to the link before it, and the
 * list has nr entries.
 */
static int list_ok(const struct bazo_list *head, size_t nr)
{
	const struct bazo_list *link = head;
	size_t n;

	for (n = 0; n <= nr; n++) {
		if (!link->next || link->next->prev != link)
			return 0;
		link = link->next;
		if (link == head)
			return n == nr;
	}
	return 0;
}

/* The file with the number i of a tree, counted from 0, or NULL. */
static struct arbo_item *file_at(const struct arbo *t, size_t i)
{
	struct arbo_item *file;

	ARBO_FOR_EACH_FILE(file, t)
		if (!i--)
			return file;
	return NULL;
}

/* The item with the number i in an item, counted from 0, or NULL. */
static struct arbo_item *it_at(const struct arbo_item *p, size_t i)
{
	struct arbo_item *it;

	ARBO_FOR_EACH_ITEM(it, p)
		if (!i--)
			return it;
	return NULL;
}

/* The value line with the number i of a node, counted from 0, or NULL. */
static struct arbo_item *value_at(const struct arbo_node *n, size_t i)
{
	struct arbo_item *it;

	ARBO_FOR_EACH_VALUE(it, n)
		if (!i--)
			return it;
	return NULL;
}

/* The block with the number i of a node, counted from 0, or NULL. */
static struct arbo_item *block_at(const struct arbo_node *n, size_t i)
{
	struct arbo_item *it;

	ARBO_FOR_EACH_BLOCK(it, n)
		if (!i--)
			return it;
	return NULL;
}

/* The number of an item among the items of its parent, counted from 0. */
static size_t pos_of(const struct arbo_item *it)
{
	size_t n = 0;

	while ((it = arbo_prev(it)))
		n++;
	return n;
}

/* The child with the number i of a node, counted from 0, or NULL. */
static struct arbo_node *child_at(const struct arbo_node *n, size_t i)
{
	struct arbo_node *child;

	ARBO_FOR_EACH_CHILD(child, n)
		if (!i--)
			return child;
	return NULL;
}

/* A name and the words of its value, for lookup(). */
struct var {
	const char *name;
	const char *words[4];
};

static const struct var vars[] = {
	{ "A", { "1" } },
	{ "B", { "0" } },
	{ "C", { "x", "y" } },		/* two words */
	{ "D", { "" } },		/* one empty word */
	{ "E", { NULL } },		/* no words */
	{ "X", { "16" } },
	{ "T", { "linux" } },
	{ "Q", { "\"q\"", "${A}", "\\" } },
	{ "a.b", { "7" } },
	{ NULL, { NULL } }
};

static int nlookups;	/* calls of lookup() */

/* The end of the message for a `\` that starts no escape. */
#define NO_ESCAPE \
	" is not an escape; '\\' stands before 'n', 'r' or 't', or before a " \
	"character that is not a letter or a digit"

/* The end of the message for a character that is not in a name. */
#define NOT_IN_NAME \
	" in '${}'; the name has only letters, digits, '_' and '.'"

/* The end of the message for a comment that is not a line of its own. */
#define OWN_LINE "; write it on a line of its own"

/* Give the value of a name from the array of struct var in data. */
static int lookup(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	const struct var *v;
	size_t i;
	int err;

	(void)ctx;
	nlookups++;
	for (v = data; v && v->name; v++) {
		if (strcmp(v->name, name))
			continue;
		for (i = 0; i < 4 && v->words[i]; i++) {
			err = bazo_svec_push(value, v->words[i]);
			if (err)
				return err;
		}
		return 0;
	}
	return ARBO_ENOENT;
}

/* Parse text as the file `name`. */
static int parse_as(struct arbo *t, const char *name, const char *text,
		    struct bazo_sbuf *msg)
{
	return arbo_parse(t, name, text, strlen(text), NULL, msg);
}

/* Parse text as the file "f". */
static int parse(struct arbo *t, const char *text, struct bazo_sbuf *msg)
{
	return parse_as(t, "f", text, msg);
}

/* Add the lines of text at a place of a tree. */
static int add_lines(struct arbo_item *parent, struct arbo_item *before,
		     const char *text, struct bazo_sbuf *msg)
{
	return arbo_parse_items(parent, before, text, strlen(text), NULL, msg);
}

/*
 * Add the text form of a node and the nodes under it: "path=[word][word]"
 * for a value line, "path=?" for a value line with a lookup, and "path"
 * for a node without value lines and without children.
 */
static void dump(const struct arbo_node *n, struct bazo_sbuf *sb)
{
	const struct arbo_item *line;
	const struct arbo_node *child;
	size_t j;

	ARBO_FOR_EACH_VALUE(line, n) {
		check(!arbo_path(n, sb) && !bazo_sbuf_addch(sb, '='));
		if (!line->words)
			check(!bazo_sbuf_addch(sb, '?'));
		for (j = 0; j < line->nr_words; j++)
			check(!bazo_sbuf_addf(sb, "[%s]", line->words[j]));
		check(!bazo_sbuf_addch(sb, '\n'));
	}
	if (n->parent && !n->nr_values && !n->nr_children)
		check(!arbo_path(n, sb) && !bazo_sbuf_addch(sb, '\n'));
	ARBO_FOR_EACH_CHILD(child, n)
		dump(child, sb);
}

/* Is `want` the text form of the tree? */
static int same(const struct arbo *t, const char *want)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok;

	dump(t->root, &sb);
	ok = !strcmp(sb.buf, want);
	if (!ok)
		printf("# the tree is:\n%s# end of the tree\n", sb.buf);
	bazo_sbuf_release(&sb);
	return ok;
}

/* Is `want` the text in msg? */
static int said(const struct bazo_sbuf *msg, const char *want)
{
	int ok = !strcmp(msg->buf, want);

	if (!ok)
		printf("# the message is: %s\n", msg->buf);
	return ok;
}

/* Is `want` the text that arbo_write() gives for the item? */
static int writes(const struct arbo_item *item, const char *want)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok;

	ok = item && !arbo_write(item, &sb) && !strcmp(sb.buf, want);
	if (!ok)
		printf("# the text is:\n%s# end of the text\n", sb.buf);
	bazo_sbuf_release(&sb);
	return ok;
}

/*
 * Add all that a tree holds to sb: the text of each file, and each node
 * with its value lines and blocks, in their order.
 */
/*
 * Add the place of an item: its file, and its number in each parent.
 * Empty lines do not count: arbo_write() leaves some of them out.
 */
static void show_place(const struct arbo_item *it, struct bazo_sbuf *sb)
{
	const struct arbo_item *x;
	unsigned long n = 0;

	if (!it->parent) {
		check(!bazo_sbuf_addstr(sb, it->name));
		return;
	}
	show_place(it->parent, sb);
	for (x = arbo_prev(it); x; x = arbo_prev(x))
		n += x->kind != ARBO_BLANK;
	check(!bazo_sbuf_addf(sb, "/%lu", n));
}

/*
 * The first item in `top`, at any depth, that names the node or a node
 * under it, or NULL. An item is before the items in it.
 */
static const struct arbo_item *first_in(const struct arbo_item *top,
					const struct arbo_node *n)
{
	const struct arbo_item *it;
	const struct arbo_item *x;
	const struct arbo_node *m;

	ARBO_FOR_EACH_ITEM(it, top) {
		for (m = it->node; m && m != n; m = m->parent)
			;
		x = m ? it : first_in(it, n);
		if (x)
			return x;
	}
	return NULL;
}

static void show_node(const struct arbo *t, const struct arbo_node *n,
		      struct bazo_sbuf *sb)
{
	const struct arbo_item *line;
	const struct arbo_item *first = NULL;
	const struct arbo_node *child;

	check(!arbo_path(n, sb) && !bazo_sbuf_addch(sb, '\n'));
	/* The node knows the first item that names it or a node under it. */
	if (n->parent) {
		ARBO_FOR_EACH_FILE(line, t) {
			first = first_in(line, n);
			if (first)
				break;
		}
		check(first && n->first == first);
	}
	/* Each list is whole, and it has as many entries as its number says. */
	check(list_ok(&n->values, n->nr_values) &&
	      list_ok(&n->blocks, n->nr_blocks) &&
	      list_ok(&n->children, n->nr_children));
	ARBO_FOR_EACH_VALUE(line, n) {
		check(line->node == n && line->kind == ARBO_VALUE);
		check(!bazo_sbuf_addstr(sb, " v "));
		show_place(line, sb);
		check(!bazo_sbuf_addstr(sb, ": ") && !arbo_write(line, sb));
	}
	ARBO_FOR_EACH_BLOCK(line, n) {
		check(line->node == n && line->kind == ARBO_BLOCK);
		check(!bazo_sbuf_addstr(sb, " b "));
		show_place(line, sb);
		check(!bazo_sbuf_addf(sb, ": %s\n", line->name));
	}
	/* A node lives only while a line names it or a node under it. */
	check(!n->parent || n->nr_values || n->nr_blocks || n->nr_children);
	check(n->index.nr == n->nr_children);
	ARBO_FOR_EACH_CHILD(child, n) {
		check(child->parent == n && child->first);
		check(arbo_child(n, child->name) == child);
		show_node(t, child, sb);
	}
}

static void show(const struct arbo *t, struct bazo_sbuf *sb)
{
	const struct arbo_item *file;

	ARBO_FOR_EACH_FILE(file, t) {
		check(!bazo_sbuf_addf(sb, "== %s\n", file->name));
		check(!arbo_write(file, sb));
	}
	check(!bazo_sbuf_addstr(sb, "== nodes\n"));
	show_node(t, t->root, sb);
}

/* Is the file in the files of the tree, after the files with smaller keys? */
static int file_ok(const struct arbo *t, const struct arbo_item *file)
{
	const struct arbo_item *prev = NULL;
	const struct arbo_item *f;

	ARBO_FOR_EACH_FILE(f, t) {
		if (f == file)
			return !prev || prev->key < f->key;
		prev = f;
	}
	return 0;
}

/* Are the pointers of an item right, and of the items in it? */
static int linked(const struct arbo *t, const struct arbo_item *it)
{
	const struct arbo_item *p = it->parent;
	const struct arbo_item *prev;
	const struct arbo_item *x;
	const struct arbo_node *n;
	int ok;

	/* The list of the items in it is whole, and the keys grow. */
	if (!list_ok(&it->items, it->nr_items))
		return 0;
	ARBO_FOR_EACH_ITEM(x, it) {
		prev = arbo_prev(x);
		if (x->parent != it || (prev && prev->key >= x->key))
			return 0;
	}
	if (!p)
		ok = it->kind == ARBO_FILE && it->file == it &&
		     it->block == t->root && file_ok(t, it);
	else
		ok = it->file == (it->kind == ARBO_FILE ? it : p->file) &&
		     it->block ==
			     (p->kind == ARBO_BLOCK ? p->node : p->block) &&
		     (it->kind == ARBO_BRANCH) == (p->kind == ARBO_IF) &&
		     (it->kind == ARBO_FILE) == (p->kind == ARBO_INCLUDE);
	if (it->kind == ARBO_VALUE || it->kind == ARBO_BLOCK) {
		/* The node is under the block of the line. */
		for (n = it->node; n && n != it->block; n = n->parent)
			;
		ok = ok && it->node && it->name && n && it->node != it->block;
	} else {
		ok = ok && !it->node;
	}
	if (it->kind == ARBO_VALUE || it->kind == ARBO_BLOCK)
		/* The line is among the lines of its node. */
		ok = ok && it->node_link.next && it->node_link.prev;
	else
		ok = ok && !it->node_link.next && !it->node_link.prev;
	if (it->kind == ARBO_IF) {
		/* Only the last branch can be `else`. */
		ok = ok && it->nr_items;
		ARBO_FOR_EACH_ITEM(x, it)
			ok = ok && (x->expr || !arbo_next(x));
	}
	if (it->kind == ARBO_INCLUDE)
		/* No file when the line is in this file itself. */
		ok = ok && it->nr_items <= 1;
	if (it->kind == ARBO_VALUE || it->kind == ARBO_COMMENT ||
	    it->kind == ARBO_BLANK)
		ok = ok && !it->nr_items;
	ARBO_FOR_EACH_ITEM(x, it) {
		ok = ok && linked(t, x);
		if (!ok)
			break;
	}
	return ok;
}

/*
 * Is the tree sound? It is when the parse of its written text gives the
 * same tree: the same text, and the same nodes with the same lines in
 * the same order. The parse reads the included files, so they must be on
 * the disk as they are in the tree. dirs is for the parse.
 */
static int sound_in(const struct arbo *t, const char *const *dirs)
{
	struct arbo t2 = ARBO_INIT(t2);
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	const struct arbo_item *file;
	/* A tree without files holds no memory. */
	int ok = (t->nr_files == 0) == (t->root == &arbo_empty) &&
		 list_ok(&t->files, t->nr_files);

	if (ok) {
		ARBO_FOR_EACH_FILE(file, t) {
			bazo_sbuf_setlen(&a, 0);
			ok = linked(t, file) && !arbo_write(file, &a) &&
			     !arbo_parse(&t2, file->name, a.buf, a.len, dirs,
					 NULL);
			if (!ok)
				break;
		}
	}
	bazo_sbuf_setlen(&a, 0);
	show(t, &a);
	show(&t2, &b);
	ok = ok && !strcmp(a.buf, b.buf);
	if (!ok)
		printf("# the tree is:\n%s# its parse is:\n%s# end\n", a.buf,
		       b.buf);
	arbo_release(&t2);
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
	return ok;
}

static int sound(const struct arbo *t)
{
	return sound_in(t, NULL);
}

/* Is the tree the same as when `was` was filled by show()? */
static int unchanged(const struct arbo *t, const struct bazo_sbuf *was)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok;

	show(t, &sb);
	ok = !strcmp(sb.buf, was->buf);
	if (!ok)
		printf("# the tree was:\n%s# and is:\n%s# end\n", was->buf,
		       sb.buf);
	bazo_sbuf_release(&sb);
	return ok;
}

/* Does the text parse, and is `want` the text form of its tree? */
static int parses(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, &msg) && said(&msg, "") && same(&t, want) &&
	     sound(&t);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/*
 * Is the text of the file `name` an error with the message `want`, and no
 * tree?
 */
static int bad_as(const char *name, const char *text, const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = parse_as(&t, name, text, &msg) == ARBO_EDATA &&
	     said(&msg, want) && !t.nr_files && t.root == &arbo_empty &&
	     bazo_list_empty(&t.files);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/* The same for the file "f". */
static int bad(const char *text, const char *want)
{
	return bad_as("f", text, want);
}

/*
 * Does the text parse, and is `want` its written text? The written text
 * is the same when it is parsed and written again.
 */
static int formats(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo t2 = ARBO_INIT(t2);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, &msg) && said(&msg, "") &&
	     writes(file_at(&t, 0), want) && sound(&t) &&
	     !parse(&t2, want, &msg) && writes(file_at(&t2, 0), want);
	arbo_release(&t);
	arbo_release(&t2);
	bazo_sbuf_release(&msg);
	return ok;
}

/*
 * Parse the text and evaluate the whole tree with a lookup function. Is
 * `want` the text form of the result?
 */
static int evals_with(arbo_lookup_fn *fn, void *data, const char *text,
		      const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(fn, data, &msg);
	int ok;

	ok = !parse(&t, text, &msg) && !arbo_eval_tree(&t, &ctx, &out) &&
	     said(&msg, "") && same(&out, want) && sound(&out);
	if (!ok && msg.len)
		printf("# the message is: %s\n", msg.buf);
	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
	return ok;
}

/* The same with the values of vars. */
static int evals(const char *text, const char *want)
{
	return evals_with(lookup, (void *)vars, text, want);
}

/* The same without a lookup function: arbo searches the tree. */
static int finds(const char *text, const char *want)
{
	return evals_with(NULL, NULL, text, want);
}

/*
 * Does the text parse, and fail in the evaluation with a lookup function
 * with the message `want`?
 */
static int fails_with(arbo_lookup_fn *fn, void *data, const char *text,
		      const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(fn, data, &msg);
	int ok;

	ok = !parse(&t, text, &msg) &&
	     arbo_eval_tree(&t, &ctx, &out) == ARBO_EDATA &&
	     said(&msg, want) && !out.nr_files && out.root == &arbo_empty &&
	     bazo_list_empty(&out.files);
	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
	return ok;
}

/* The same with the values of vars. */
static int fails(const char *text, const char *want)
{
	return fails_with(lookup, (void *)vars, text, want);
}

/* The same without a lookup function: arbo searches the tree. */
static int misses(const char *text, const char *want)
{
	return fails_with(NULL, NULL, text, want);
}

/*
 * Is the expression true (1) or false (0) with the values of vars? -1 is
 * an error.
 */
static int cond(const char *expr)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	const struct arbo_node *r;
	int res = -1;

	check(!bazo_sbuf_addf(&sb, "if %s\nr 1\nelse\nr 0\nendif\n", expr));
	if (!parse(&t, sb.buf, NULL) && !arbo_eval_tree(&t, &ctx, &out)) {
		r = arbo_find(out.root, "r");
		if (r && r->nr_values == 1 && value_at(r, 0)->nr_words == 1)
			res = !strcmp(value_at(r, 0)->words[0], "1");
	}
	/* The written expression means the same. */
	if (res >= 0)
		check(sound(&t));
	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&sb);
	return res;
}

/* Does the expression fail in the evaluation with the message `want`? */
static int cond_fails(const char *expr, const char *want)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok;

	check(!bazo_sbuf_addf(&sb, "if %s\nr 1\nendif\n", expr));
	ok = fails(sb.buf, want);
	bazo_sbuf_release(&sb);
	return ok;
}

static void errors(void)
{
	static const int codes[][2] = {
		{ ARBO_ENOMEM, BAZO_ENOMEM },
		{ ARBO_EINVAL, BAZO_EINVAL },
		{ ARBO_ENOENT, BAZO_ENOENT },
		{ ARBO_EEXIST, BAZO_EEXIST },
		{ ARBO_EACCES, BAZO_EACCES },
		{ ARBO_ENOTDIR, BAZO_ENOTDIR },
		{ ARBO_EISDIR, BAZO_EISDIR },
		{ ARBO_ENOTEMPTY, BAZO_ENOTEMPTY },
		{ ARBO_ENAMETOOLONG, BAZO_ENAMETOOLONG },
		{ ARBO_ELOOP, BAZO_ELOOP },
		{ ARBO_EMFILE, BAZO_EMFILE },
		{ ARBO_ENOSPC, BAZO_ENOSPC },
		{ ARBO_EROFS, BAZO_EROFS },
		{ ARBO_EXDEV, BAZO_EXDEV },
		{ ARBO_E2BIG, BAZO_E2BIG },
		{ ARBO_ENOEXEC, BAZO_ENOEXEC },
		{ ARBO_EAGAIN, BAZO_EAGAIN },
		{ ARBO_EIO, BAZO_EIO }
	};
	size_t nr = sizeof(codes) / sizeof(codes[0]);
	size_t i;

	/* A code that bazo also has keeps the value and the text of bazo. */
	for (i = 0; i < nr; i++) {
		int err = codes[i][0];

		check(err == codes[i][1]);
		check(!strcmp(arbo_strerror(err), bazo_strerror(err)));
		check(strcmp(arbo_strerror(err), "Unknown error"));
	}
	/*
	 * The codes of bazo are -1 to BAZO_EIO, and arbo has all of them.
	 * When bazo gets a code, add it to enum arbo_error and to `codes`.
	 */
	check(nr == (size_t)-BAZO_EIO);
	check(!strcmp(bazo_strerror(BAZO_EIO - 1), "Unknown error"));

	/* ARBO_EDATA is not a code of bazo, and it has a text of its own. */
	check(!strcmp(bazo_strerror(ARBO_EDATA), "Unknown error"));
	check(!strcmp(arbo_strerror(ARBO_EDATA), "Invalid data"));

	check(!strcmp(arbo_strerror(0), "Success"));
	check(!strcmp(arbo_strerror(ARBO_EDATA - 1), "Unknown error"));
	check(!strcmp(arbo_strerror(1), "Unknown error"));
}

static void empty(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct arbo t2;

	/* A tree without files needs no memory, and it has a root. */
	check(t.root == &arbo_empty && !t.root->name[0] &&
	      !t.root->parent && !t.root->nr_children && !t.nr_files &&
	      bazo_list_empty(&t.files));
	check(!arbo_find(t.root, "a") && !arbo_child(t.root, "a"));
	check(!arbo_eval(t.root, &ctx, &vals) && !vals.nr);
	check(!arbo_eval_tree(&t, &ctx, &out) && same(&out, "") &&
	      !out.nr_files && out.root == &arbo_empty);
	check(sound(&t));
	arbo_release(&t);
	check(t.root == &arbo_empty);
	arbo_init(&t2);
	check(t2.root == &arbo_empty && !t2.nr_files);

	/* A file without lines gives a root without children. */
	check(!arbo_parse(&t, "f", NULL, 0, NULL, NULL));
	check(t.root != &arbo_empty && !t.root->nr_children &&
	      !t.root->parent && same(&t, ""));
	check(t.nr_files == 1 && !file_at(&t, 0)->nr_items &&
	      writes(file_at(&t, 0), ""));
	/* The result of an evaluation has the file too. */
	check(!arbo_eval_tree(&t, &ctx, &out) && out.nr_files == 1 &&
	      !strcmp(file_at(&out, 0)->name, "f") &&
	      !file_at(&out, 0)->nr_items);
	check(parses("\n\n# only a comment\n \t\n", ""));
	arbo_release(&t);
	arbo_release(&out);
	arbo_values_release(&vals);
}

static void values(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const struct arbo_item *line;
	const struct arbo_node *n;

	check(!parse(&t, "src a.c\tb.c  \n  name\nsrc c.c\n", NULL));
	check(same(&t, "src=[a.c][b.c]\nsrc=[c.c]\nname=\n"));
	n = arbo_find(t.root, "src");
	check(n && !strcmp(n->name, "src") && n->parent == t.root);
	check(n && n->nr_values == 2 && !n->nr_blocks && !n->nr_children);
	line = n ? value_at(n, 1) : NULL;
	check(line && !strcmp(line->file->name, "f") && line->lineno == 3);
	check(line && line->node == n && line->block == t.root);
	check(line && line->kind == ARBO_VALUE && !strcmp(line->name, "src"));
	check(line && line->nr_words == 1 && !line->words[1]);
	check(line && !line->comment && !line->is_text);
	/* The lines of the file, in their order. */
	check(t.nr_files == 1 && file_at(&t, 0)->nr_items == 3 &&
	      it_at(file_at(&t, 0), 0)->lineno == 1 &&
	      it_at(file_at(&t, 0), 1)->lineno == 2 &&
	      it_at(file_at(&t, 0), 2) == line &&
	      line->parent == file_at(&t, 0));
	/* A name alone is a value without words. */
	line = it_at(file_at(&t, 0), 1);
	check(line->words && !line->nr_words && !line->words[0]);
	arbo_release(&t);

	/* Quotes keep spaces, and they can be in the middle of a word. */
	check(parses("x linux \"linux\" \"\" \"a b\" -DNAME=\"a b\" a\"\"b\n",
		     "x=[linux][linux][][a b][-DNAME=a b][ab]\n"));
	/* In quotes, `\` takes the character after it. */
	check(parses("run sh -c \"echo \\\"\\$HOME\\\"\"\n",
		     "run=[sh][-c][echo \"$HOME\"]\n"));
	check(parses("x \"\\\\\" \"\\'\" \"'\" \"\\{\" \"a\\ b\" \"\\\"\"\n",
		     "x=[\\]['][']" "[{][a b][\"]\n"));
	/*
	 * Outside quotes, every other character is text. `#` starts no
	 * comment, `'` is no quote and `\` is no escape.
	 */
	check(parses("x 1 # c\ny #fff  #\nz #\n",
		     "x=[1][#][c]\ny=[#fff][#]\nz=[#]\n"));
	check(parses("x \"a#b '{}\" a#b \\# #c\n",
		     "x=[a#b '{}][a#b][\\#][#c]\n"));
	check(parses("x it's 'a b' *.{c,h} } a{b {}\n",
		     "x=[it's]['a][b'][*.{c,h}][}][a{b][{}]\n"));
	check(parses("x C:\\Users\\me \\ a\\ b \\\\ \\n \\\n",
		     "x=[C:\\Users\\me][\\][a\\][b][\\\\][\\n][\\]\n"));
	/* `$` is text when no `{` follows it. */
	check(parses("x 5$ $HOME $ $$ $(b) a$ \"$\" \"a$b\" $}\n",
		     "x=[5$][$HOME][$][$$][$(b)][a$][$][a$b][$}]\n"));
	/* The text ends where its length says, also between `$` and `{`. */
	check(!arbo_parse(&t, "f", "a b${x}", 4, NULL, NULL) &&
	      same(&t, "a=[b$]\n"));
	check(arbo_parse(&t, "g", "c \"${x}\"", 4, NULL, &msg) == ARBO_EDATA &&
	      said(&msg, "g:1: '\"' without the closing '\"'"));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	/* `{` is a word, but `name {` alone is the start of a block. */
	check(parses("x { y\ny {a}\nz a {\nw \"{\"\nb {\n}\nc{\n}\nd { \t\n}\n",
		     "x=[{][y]\ny=[{a}]\nz=[a][{]\nw=[{]\nb\nc\nd\n"));
	/* A word is text: no types, and no value of a name. */
	check(parses("v 1.10 no 010 FLAGS |x a|b\n",
		     "v=[1.10][no][010][FLAGS][|x][a|b]\n"));
	check(parses("x \xc5\xa1 \"\xc5\xa1\" \"\\\xc5\xa1\" \\\xc5\xa1\n",
		     "x=[\xc5\xa1][\xc5\xa1][\xc5\xa1][\\\xc5\xa1]\n"));
	/* A line with a lookup has no words before an evaluation. */
	check(parses("x a ${A}\ny b\n", "x=?\ny=[b]\n"));
}

static void names(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_node *n;
	char longname[301];
	size_t len;

	/* A level has letters, digits and `_`. A digit can be the first. */
	check(!parse(&t,
		     "program.edit.sources a.c\n"
		     "uart.0.baud 115200\n"
		     "_n1_ 2\n"
		     "A.b_C.9 3\n",
		     NULL));
	check(same(&t,
		   "program.edit.sources=[a.c]\n"
		   "uart.0.baud=[115200]\n"
		   "_n1_=[2]\n"
		   "A.b_C.9=[3]\n"));
	n = arbo_find(t.root, "program.edit.sources");
	check(n && !strcmp(n->name, "sources") &&
	      !strcmp(n->parent->name, "edit") &&
	      n->parent->parent->parent == t.root);
	check(arbo_find(arbo_find(t.root, "program"), "edit.sources") == n);
	check(arbo_child(n ? n->parent : NULL, "sources") == n);
	/* The name of a line is the name as it is written. */
	check(!strcmp(it_at(file_at(&t, 0), 1)->name, "uart.0.baud") &&
	      !strcmp(it_at(file_at(&t, 0), 2)->name, "_n1_"));
	/* The path of a node is the path that finds it. */
	n = arbo_child(arbo_child(arbo_child(t.root, "uart"), "0"), "baud");
	check(n && !arbo_path(n, &sb) && !strcmp(sb.buf, "uart.0.baud") &&
	      arbo_find(t.root, sb.buf) == n);
	bazo_sbuf_setlen(&sb, 0);
	n = arbo_child(t.root, "_n1_");
	check(n && !arbo_path(n, &sb) && !strcmp(sb.buf, "_n1_") &&
	      arbo_find(t.root, sb.buf) == n);
	bazo_sbuf_setlen(&sb, 0);
	check(!arbo_find(t.root, "program.edit.nope"));
	check(!arbo_find(t.root, "program.nope.sources"));
	check(!arbo_find(t.root, "program..sources"));
	check(!arbo_find(t.root, "") && !arbo_find(t.root, "."));
	check(!arbo_find(t.root, "program.") && !arbo_find(t.root, ".program"));
	/* A path that is not a name finds nothing. */
	check(!arbo_find(t.root, "\"program\"") &&
	      !arbo_find(t.root, "pro gram"));
	check(!arbo_find(t.root, "program ") &&
	      !arbo_find(t.root, "program.edit "));
	check(!arbo_find(NULL, "a") && !arbo_child(NULL, "a"));
	/* arbo_child() takes one level. */
	check(!arbo_child(t.root, "program.edit") && !arbo_child(t.root, ""));
	/* The path of the root is empty, and it needs no memory. */
	check(!bazo_sbuf_addstr(&sb, "x:") && !arbo_path(t.root, &sb));
	check(!strcmp(sb.buf, "x:"));
	bazo_sbuf_release(&sb);
	test_fail_alloc(1);
	check(!arbo_path(t.root, &sb) && !sb.len);
	test_fail_alloc(0);
	arbo_release(&t);

	/* Levels around the size of the buffer of arbo_find(). */
	for (len = 126; len <= 129; len++) {
		memset(longname, 'm', len);
		longname[len] = '\0';
		bazo_sbuf_setlen(&sb, 0);
		check(!bazo_sbuf_addf(&sb, "%s.b 1\n%s 2\n", longname,
				      longname + 1));
		check(!parse(&t, sb.buf, NULL));
		bazo_sbuf_setlen(&sb, 0);
		check(!bazo_sbuf_addf(&sb, "%s.b", longname));
		n = arbo_find(t.root, sb.buf);
		check(n && !strcmp(n->name, "b") &&
		      strlen(n->parent->name) == len);
		/* One byte less is another node. */
		check(!arbo_find(t.root, sb.buf + 1));
		n = arbo_find(t.root, longname + 1);
		check(n && n->nr_values == 1 && !n->nr_children);
		arbo_release(&t);
	}

	/* A level of 300 bytes does not fit the buffer of arbo_find(). */
	memset(longname, 'n', 300);
	longname[300] = '\0';
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%s.b 1\na.%sx.b 2\n%s 3\na.b 4\n",
			      longname, longname, longname));
	check(!parse(&t, sb.buf, NULL));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%s.b", longname));
	n = arbo_find(t.root, sb.buf);
	check(n && n->nr_values == 1 && !strcmp(value_at(n, 0)->words[0], "1"));
	check(!bazo_sbuf_addch(&sb, 'x') && !arbo_find(t.root, sb.buf));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%sx.b", longname));
	n = arbo_find(t.root, sb.buf);
	check(n && n->nr_values == 1 && !strcmp(value_at(n, 0)->words[0], "2"));
	/* A long level that is longer or shorter than each child. */
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%sxy.b", longname));
	check(!arbo_find(t.root, sb.buf));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%s.b", longname + 1));
	check(!arbo_find(t.root, sb.buf));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%sy.b", longname));
	check(!arbo_find(t.root, sb.buf));
	/* The last level of a path can have any length. */
	n = arbo_find(t.root, longname);
	check(n && n->nr_values == 1 && !strcmp(value_at(n, 0)->words[0], "3"));
	bazo_sbuf_setlen(&sb, 0);
	check(n && !arbo_path(n, &sb) && !strcmp(sb.buf, longname));
	arbo_release(&t);

	/* A keyword is a name when it is not the whole first word. */
	check(parses("ifx 1\nif.x 2\nx.if 4\nIF 5\nelse.b 7\nif_1\n"
		     "endif.else 8\n",
		     "ifx=[1]\nif.x=[2]\nx.if=[4]\nIF=[5]\nelse.b=[7]\nif_1=\n"
		     "endif.else=[8]\n"));
	check(!parse(&t, "if.x 3\nendif.else 4\n", NULL));
	n = arbo_child(t.root, "if");
	check(n && arbo_find(t.root, "if") == n &&
	      arbo_find(t.root, "if.x") == arbo_child(n, "x"));
	check(arbo_find(t.root, "endif.else") ==
	      arbo_child(arbo_child(t.root, "endif"), "else"));
	check(!strcmp(it_at(file_at(&t, 0), 0)->name, "if.x") &&
	      !strcmp(it_at(file_at(&t, 0), 1)->name, "endif.else"));
	bazo_sbuf_setlen(&sb, 0);
	check(n && !arbo_path(n, &sb) && !strcmp(sb.buf, "if"));
	arbo_release(&t);
	bazo_sbuf_release(&sb);
}

static void blocks(void)
{
	struct arbo t = ARBO_INIT(t);
	const struct arbo_node *a;
	const struct arbo_node *b;
	const struct arbo_item *it;

	/* A block and a path give the same tree. */
	check(parses("program.edit {\n\tsources a.c\n}\n",
		     "program.edit.sources=[a.c]\n"));
	check(parses("program.edit.sources a.c\n",
		     "program.edit.sources=[a.c]\n"));
	/* Lines with the same path are the same node. */
	check(parses("a.b 1\na {\n c 2\n}\na{\n}\n", "a.b=[1]\na.c=[2]\n"));
	/* The children are in the order of their first line. */
	check(parses("b.x 1\na 1\nb.y 2\nb {\n z 3\n x 4\n}\n",
		     "b.x=[1]\nb.x=[4]\nb.y=[2]\nb.z=[3]\na=[1]\n"));
	/* A block makes its node, also when the block is empty. */
	check(parses("a {\n}\nb.c {  \n\t}  \n", "a\nb.c\n"));

	check(!parse(&t,
		     "a {\n"
		     "  x 1\n"
		     "  b.c {\n"
		     "    y 2\n"
		     "  }\n"
		     "  z 3\n"
		     "}\n"
		     "w 4\n",
		     NULL));
	check(same(&t, "a.x=[1]\na.b.c.y=[2]\na.z=[3]\nw=[4]\n"));
	a = arbo_find(t.root, "a");
	b = arbo_find(t.root, "a.b.c");
	check(a && a->nr_blocks == 1 && block_at(a, 0)->kind == ARBO_BLOCK &&
	      block_at(a, 0)->lineno == 1 && block_at(a, 0)->node == a &&
	      block_at(a, 0)->block == t.root && !block_at(a, 0)->nr_words &&
	      !block_at(a, 0)->words);
	check(b && b->nr_blocks == 1 && block_at(b, 0)->block == a &&
	      !strcmp(block_at(b, 0)->name, "b.c"));
	check(b && value_at(child_at(b, 0), 0)->block == b);
	check(a && value_at(child_at(a, 2), 0)->block == a);
	check(value_at(child_at(t.root, 1), 0)->block == t.root);
	/* The block holds its lines, and the file holds the block. */
	it = it_at(file_at(&t, 0), 0);
	check(file_at(&t, 0)->nr_items == 2 &&
	      it == (a ? block_at(a, 0) : NULL) && it->nr_items == 3 &&
	      it_at(it, 1) == (b ? block_at(b, 0) : NULL) &&
	      it_at(it, 1)->parent == it && it_at(it, 1)->nr_items == 1 &&
	      it_at(it_at(it, 1), 0)->lineno == 4);
	arbo_release(&t);
}

static void text_lines(void)
{
	struct arbo t = ARBO_INIT(t);

	check(parses("help\n| Edits text files (see\n| the docs).\nx 1\n",
		     "help=[Edits text files (see\nthe docs).]\nx=[1]\n"));
	/* The text is kept as written. Only one space after `|` is removed. */
	check(parses("t\n\t|  two \\n \"q\" ${A} # no\n|\n|x\n",
		     "t=[ two \\n \"q\" ${A} # no\n\nx]\n"));
	/* One empty text line is one empty word. No text line is no word. */
	check(parses("t\n|\nu\n", "t=[]\nu=\n"));
	check(parses("a {\n  t\n  | x\n}\n", "a.t=[x]\n"));
	/* The last line of a file can be a text line without a line end. */
	check(parses("t\n| a\n| b", "t=[a\nb]\n"));

	/* The line knows that its word is written as text lines. */
	check(!parse(&t, "t\n| a\nu a\nv\n", NULL));
	check(it_at(file_at(&t, 0), 0)->is_text &&
	      !it_at(file_at(&t, 0), 1)->is_text &&
	      !it_at(file_at(&t, 0), 2)->is_text);
	check(it_at(file_at(&t, 0), 0)->nr_words == 1 &&
	      it_at(file_at(&t, 0), 1)->lineno == 3);
	arbo_release(&t);
}

static void line_ends(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;

	check(parses("a 1\r\nb {\r\n\tc 2\r\n}\r\nt\r\n| x\r\n",
		     "a=[1]\nb.c=[2]\nt=[x]\n"));
	check(parses("\xEF\xBB\xBF" "a 1\n", "a=[1]\n"));
	check(parses("a 1", "a=[1]\n"));
	/* Only a CR before a LF is removed. */
	check(parses("a 1\r", "a=[1\r]\n"));
	check(parses("a 1\rb\n", "a=[1\rb]\n"));
	/* A NUL byte is an error, also in a comment and in a text line. */
	check(arbo_parse(&t, "f", "a 1\nb \0 2\n", 10, NULL, &msg) ==
	      ARBO_EDATA);
	check(said(&msg, "f:2: NUL byte") && !t.nr_files &&
	      t.root == &arbo_empty);
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_parse(&t, "f", "a\n| \0\n", 6, NULL, &msg) == ARBO_EDATA);
	check(said(&msg, "f:2: NUL byte"));
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_parse(&t, "f", "# \0\n", 4, NULL, &msg) == ARBO_EDATA);
	check(said(&msg, "f:1: NUL byte"));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

static void syntax(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int i;

	/* Names: a level has only letters, digits and `_`. */
	check(bad("=x\n", "f:1: unexpected '=' at the start of the line"));
	check(bad("a 1\n  {\n",
		  "f:2: unexpected '{' at the start of the line"));
	check(bad("'a' 1\n", "f:1: unexpected \"'\" at the start of the line"));
	check(bad("\xc5\xa1 1\n",
		  "f:1: unexpected byte 0xc5 at the start of the line"));
	check(bad("a. 1\n", "f:1: '.' without a name level after it"));
	check(bad("a..b 1\n", "f:1: '.' without a name level after it"));
	check(bad("a.", "f:1: '.' without a name level after it"));
	check(bad("a=1\n", "f:1: unexpected '=' after the name; a space, a "
		  "tab or '{' follows a name"));
	check(bad("a#b 1\n", "f:1: unexpected '#' after the name; a space, a "
		  "tab or '{' follows a name"));
	/* A name has no quotes and no `-`. */
	check(bad("\"a\" 1\n",
		  "f:1: unexpected '\"' at the start of the line"));
	check(bad("a.\"b\" 1\n", "f:1: '.' without a name level after it"));
	check(bad("a\"b\" 1\n", "f:1: unexpected '\"' after the name; a space, "
		  "a tab or '{' follows a name"));
	check(bad("-a 1\n", "f:1: unexpected '-' at the start of the line"));
	check(bad("a-b 1\n", "f:1: unexpected '-' after the name; a space, a "
		  "tab or '{' follows a name"));
	check(bad("a.-b 1\n", "f:1: '.' without a name level after it"));
	check(bad("elseif 1\n",
		  "f:1: 'elseif' is not a keyword; write 'elif'"));
	check(bad("if 1\nelsif 1\nendif\n",
		  "f:2: 'elsif' is not a keyword; write 'elif'"));
	/* A name ends before `-`, so `if-x` is the keyword `if`. */
	check(bad("if-x 1\n", "f:1: unexpected '-'; a value is '${name}', a "
		  "string in quotes, a number or '('"));

	/* Words: only quotes and a lookup can be wrong. */
	check(bad("a \"b\n", "f:1: '\"' without the closing '\"'"));
	check(bad("a b\\\"\n", "f:1: '\"' without the closing '\"'"));
	check(bad("a \"b\\a\"\n", "f:1: '\\a'" NO_ESCAPE));
	check(bad("a \"C:\\Users\"\n", "f:1: '\\U'" NO_ESCAPE));
	check(bad("a \"\\0\"\n", "f:1: '\\0'" NO_ESCAPE));
	check(bad("a \"b\\\n", "f:1: '\\' at the end of the line"));
	check(bad("a ${b\n", "f:1: '${' without '}'"));
	check(bad("a b${", "f:1: '${' without '}'"));
	check(bad("a \"${b\"\n", "f:1: unexpected '\"' in '${}'; the name has "
		  "only letters, digits, '_' and '.'"));
	check(bad("a ${}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a..b}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a.}\n", "f:1: empty name level in '${}'"));
	/* A `.`, or one or more `^`, can stand only before the name. */
	check(bad("a ${.}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${^}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${^^}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${..a}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${^.a}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${.a.}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${.^a}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${a^}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${a.^b}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${^a^}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${^ a}\n", "f:1: unexpected space" NOT_IN_NAME));
	check(bad("a ${^\n", "f:1: '${' without '}'"));
	check(bad("a ${.", "f:1: '${' without '}'"));
	check(bad("if ${^}\nendif\n", "f:1: empty name level in '${}'"));
	check(bad("if ${.^a}\nendif\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("if \"${a^}\" eq \"\"\nendif\n",
		  "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${a b}\n", "f:1: unexpected space in '${}'; the name "
		  "has only letters, digits, '_' and '.'"));
	check(bad("a ${\"b\"}\n", "f:1: unexpected '\"' in '${}'; the name has "
		  "only letters, digits, '_' and '.'"));

	/* Blocks. Right after a name, `{` is not a word. */
	check(bad("a{x\n", "f:1: nothing can follow '{'"));
	check(bad("a{ }\n", "f:1: nothing can follow '{'"));
	check(bad("a {\n} x\n", "f:2: nothing can follow '}'"));
	check(bad("a {\n}}\n", "f:2: nothing can follow '}'"));
	/* After a space, `{` with more text is words: no block starts. */
	check(bad("a {x\n}\n", "f:2: '}' without a block"));
	check(bad("a { # c\n}\n", "f:2: '}' without a block"));
	/* A comment is a line of its own. */
	check(bad("a{# c\n}\n", "f:1: a comment cannot follow '{'" OWN_LINE));
	check(bad("a {\n}# c\n", "f:2: a comment cannot follow '}'" OWN_LINE));
	check(bad("a {\n}\t#\n", "f:2: a comment cannot follow '}'" OWN_LINE));
	check(bad("a 1\n}\n", "f:2: '}' without a block"));
	check(bad("if 1\n}\nendif\n", "f:2: '}' without a block"));
	check(bad("a {\nif 1\n}\nendif\n",
		  "f:3: '}' before the 'endif' of the 'if' of line 2"));
	check(bad("a {\nif 1\nelse\n}\nendif\n",
		  "f:4: '}' before the 'endif' of the 'if' of line 2"));
	check(bad("a {\nb {\n}\n", "f:1: '{' without '}'"));
	check(bad("a {\nb {\n", "f:2: '{' without '}'"));

	/* Text lines. */
	check(bad("| x\n", "f:1: a text line follows only a value line "
		  "without words, or another text line"));
	check(bad("a 1\n| x\n", "f:2: a text line follows only a value line "
		  "without words, or another text line"));
	check(bad("a\n\n| x\n", "f:3: a text line follows only a value line "
		  "without words, or another text line"));
	check(bad("a\n# c\n| x\n", "f:3: a text line follows only a value "
		  "line without words, or another text line"));
	/* `#` after the name is a word. */
	check(bad("a #\n| x\n", "f:2: a text line follows only a value "
		  "line without words, or another text line"));
	check(bad("a {\n| x\n}\n", "f:2: a text line follows only a value "
		  "line without words, or another text line"));

	/* Conditions. */
	check(bad("if 1\nx 1\n", "f:1: 'if' without 'endif'"));
	check(bad("a {\nif 1\n", "f:2: 'if' without 'endif'"));
	check(bad("if 1\nelse\nx 1\n", "f:1: 'if' without 'endif'"));
	check(bad("else\n", "f:1: 'else' without 'if'"));
	check(bad("a {\nelif 1\n}\n", "f:2: 'elif' without 'if'"));
	check(bad("endif\n", "f:1: 'endif' without 'if'"));
	check(bad("if 1\nelse\nelif 1\nendif\n", "f:3: 'elif' after 'else'"));
	check(bad("if 1\nelse\nelse\nendif\n", "f:3: 'else' after 'else'"));
	check(bad("if 1\na {\nendif\n}\n",
		  "f:3: 'endif' before the '}' of the block of line 2"));
	check(bad("if 1\na {\nelse\n}\nendif\n",
		  "f:3: 'else' before the '}' of the block of line 2"));
	check(bad("if 1\nelse if 1\nendif\n",
		  "f:2: 'else if' is not a keyword; write 'elif'"));
	check(bad("if 1\nelse x\nendif\n", "f:2: nothing can follow 'else'"));
	check(bad("if 1\nendif x\n", "f:2: nothing can follow 'endif'"));
	check(bad("if 1\nelse# c\nendif\n",
		  "f:2: a comment cannot follow 'else'" OWN_LINE));
	check(bad("if 1\nelse # c\nendif\n",
		  "f:2: a comment cannot follow 'else'" OWN_LINE));
	check(bad("if 1\nendif # c\n",
		  "f:2: a comment cannot follow 'endif'" OWN_LINE));

	/* Expressions. */
	check(bad("if\n", "f:1: the condition ends before a value"));
	check(bad("if 1 &&\n", "f:1: the condition ends before a value"));
	check(bad("if os eq \"linux\"\nendif\n",
		  "f:1: 'os' is a word without quotes; write "
		  "'${name}' for a value, or quotes around text"));
	check(bad("if ${T} eq linux\nendif\n",
		  "f:1: 'linux' is a word without quotes; write '${name}' "
		  "for a value, or quotes around text"));
	check(bad("if ${A} = 1\nendif\n", "f:1: '=' is not an operator; "
		  "write '==' for numbers, or 'eq' for text"));
	check(bad("if (${A}\nendif\n", "f:1: '(' without ')'"));
	check(bad("if (${A} # c\nendif\n", "f:1: '(' without ')'"));
	check(bad("if ${A})\nendif\n", "f:1: ')' without '('"));
	check(bad("if !${A} == 1\nendif\n",
		  "f:1: '!' before a comparison needs parentheses: write "
		  "'!(a == b)' or '(!a) == b'"));
	check(bad("if 1 < ${X} < 10\nendif\n",
		  "f:1: a comparison cannot be compared again without "
		  "parentheses"));
	check(bad("if ${A}# c\nendif\n",
		  "f:1: a comment cannot follow a condition" OWN_LINE));
	check(bad("if ${A} == 1 # c\nendif\n",
		  "f:1: a comment cannot follow a condition" OWN_LINE));
	check(bad("if 1\nelif (${A}) #\nendif\n",
		  "f:2: a comment cannot follow a condition" OWN_LINE));
	check(bad("if ${A} & ${B}\nendif\n",
		  "f:1: unexpected '&' in the condition"));
	check(bad("if ${A} ${B}\nendif\n",
		  "f:1: unexpected '$' in the condition"));
	check(bad("if 1.5 == 1\nendif\n",
		  "f:1: unexpected '.' in the condition"));
	check(bad("if 0x == 0\nendif\n",
		  "f:1: unexpected 'x' in the condition"));
	check(bad("if 0x1eq 1\nendif\n",
		  "f:1: unexpected 'q' in the condition"));
	check(bad("if @\nendif\n", "f:1: unexpected '@'; a value is "
		  "'${name}', a string in quotes, a number or '('"));
	check(bad("if 'a' eq \"a\"\nendif\n", "f:1: unexpected \"'\"; a value "
		  "is '${name}', a string in quotes, a number or '('"));
	check(bad("if 1 && # c\nendif\n", "f:1: unexpected '#'; a value is "
		  "'${name}', a string in quotes, a number or '('"));
	/* In a condition, `$` without `{` is not a value. */
	check(bad("if $os eq \"x\"\nendif\n", "f:1: unexpected '$'; a value "
		  "is '${name}', a string in quotes, a number or '('"));
	check(bad("if 1 == $\nendif\n", "f:1: unexpected '$'; a value is "
		  "'${name}', a string in quotes, a number or '('"));
	check(bad("if \"a\\q\" eq \"a\"\nendif\n", "f:1: '\\q'" NO_ESCAPE));
	check(bad("if ${a b}\nendif\n", "f:1: unexpected space in '${}'; "
		  "the name has only letters, digits, '_' and '.'"));
	check(bad("if - 1\nendif\n", "f:1: unexpected '-'; a value is "
		  "'${name}', a string in quotes, a number or '('"));
	check(bad("if ${a-b}\nendif\n", "f:1: unexpected '-' in '${}'; "
		  "the name has only letters, digits, '_' and '.'"));

	/* An error in a branch that is false later is still an error. */
	check(bad("if 0\n  x \"a\nendif\n",
		  "f:2: '\"' without the closing '\"'"));

	/* The limits: 64 `if` statements, and 64 `(` or `!`. */
	for (i = 0; i < 65; i++)
		check(!bazo_sbuf_addstr(&sb, "if 1\n"));
	check(bad(sb.buf, "f:65: more than 64 'if' statements inside each "
		  "other"));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addstr(&sb, "if "));
	for (i = 0; i < 65; i++)
		check(!bazo_sbuf_addstr(&sb, i % 2 ? "!" : "("));
	check(bad(sb.buf, "f:1: more than 64 '(' and '!' inside each other"));
	bazo_sbuf_release(&sb);
}

/*
 * `\` is an escape only in quotes. `\n`, `\r` and `\t` are the escapes with
 * a letter.
 */
static void escapes(void)
{
	check(parses("x \"a\\nb\" \"c\\td\" \"\\r\" x\"\\n\"y\n",
		     "x=[a\nb][c\td][\r][x\ny]\n"));
	/* Outside quotes, `\` is a normal character. */
	check(parses("x a\\nb \\r \\t\\\n", "x=[a\\nb][\\r][\\t\\]\n"));
	/* In an expression. */
	check(cond("\"a\\tb\" eq \"a\tb\"") == 1);
	check(cond("\"a\\nb\" ne \"anb\"") == 1);
	/* Every other escape gives the character after `\`. */
	check(parses("x \"\\ \" \"\\|\" \"\\.\" \"\\\\n\" \"\\$\" \"\\${A}\"\n",
		     "x=[ ][|][.][\\n][$][${A}]\n"));
	/* A text line has no escapes. */
	check(parses("x\n| a\\nb\n", "x=[a\\nb]\n"));
}

/* A failed parse leaves the tree as it was. */
static void undo(void)
{
	static const char before[] = "a.b=[1]\na.c=?\nd\n";
	/* The error is in line 9, after new nodes, lines and conditions. */
	static const char text[] =
		"a.b 2\n"
		"a.new 3\n"
		"d {\n"
		"  e.f 4\n"
		"  if ${B}\n"
		"    g {\n"
		"    }\n"
		"  elif ${A} == 1\n"
		"    h \"x\n"
		"  endif\n"
		"}\n";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	const struct arbo_node *a;

	check(!parse(&t, "a.b 1\nif ${A}\na.c ${X}\nendif\nd {\n}\n", &msg));
	check(same(&t, before));
	a = arbo_find(t.root, "a");
	show(&t, &was);
	check(parse_as(&t, "g", text, &msg) ==
	      ARBO_EDATA);
	check(said(&msg, "g:9: '\"' without the closing '\"'"));
	check(same(&t, before) && unchanged(&t, &was) && t.nr_files == 1);
	check(arbo_find(t.root, "a") == a && a && a->nr_children == 2);
	check(!arbo_find(t.root, "a.new") && !arbo_find(t.root, "d.e"));
	/* The tree still takes a file. */
	check(!parse_as(&t, "g", "a.new 3\nd.e 4\n", &msg));
	check(same(&t, "a.b=[1]\na.c=?\na.new=[3]\nd.e=[4]\n"));
	check(t.nr_files == 2 && !strcmp(file_at(&t, 1)->name, "g") &&
	      !strcmp(file_at(&t, 0)->name, "f") && sound(&t));
	check(value_at(arbo_find(t.root, "a.new"), 0)->file == file_at(&t, 1));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&was);
}

static void conditions(void)
{
	static const char id[] =
		"if ${T} eq \"linux\"\n"
		"\tID 0x0000\n"
		"elif ${T} eq \"windows\"\n"
		"\tID 0x0002\n"
		"else\n"
		"\tID 0xFFFF\n"
		"endif\n";

	check(parses(id, "ID=[0x0000]\nID=[0x0002]\nID=[0xFFFF]\n"));
	check(evals(id, "ID=[0x0000]\n"));
	check(evals("if ${T} eq \"x\"\na 1\nelif ${T} eq \"linux\"\na 2\n"
		    "elif 1\na 3\nelse\na 4\nendif\n", "a=[2]\n"));
	check(evals("if ${B}\na 1\nelif ${B}\na 2\nelse\na 4\nendif\n",
		    "a=[4]\n"));
	check(evals("if ${B}\na 1\nendif\nb 2\n", "b=[2]\n"));
	check(evals("if(${A}) \na 1\nendif\t\n", "a=[1]\n"));
	/* A condition does not add a level. A block in a branch does. */
	check(evals("p {\n if ${A}\n  x 1\n  q {\n   y 2\n  }\n else\n  x 3\n"
		    " endif\n}\n", "p.x=[1]\np.q.y=[2]\n"));
	/* Conditions inside each other. */
	check(evals("if ${A}\n if ${B}\n  a 1\n else\n  if ${X} == 16\n"
		    "   a 2\n  endif\n  a 3\n endif\n a 4\nelse\n a 5\nendif\n"
		    "a 6\n", "a=[2]\na=[3]\na=[4]\na=[6]\n"));
	/* A node that only a false branch names is not in the result. */
	check(evals("if ${B}\n a.b 1\n c {\n }\nendif\nd 1\n", "d=[1]\n"));
	check(evals("if ${A}\n c {\n }\nendif\n", "c\n"));
	/* The lines in a dropped block are dropped too. */
	check(evals("if ${B}\n c {\n  d 1\n  e {\n  }\n }\nendif\nc.f 2\n",
		    "c.f=[2]\n"));
	/* The children are in the order of the first line that is kept. */
	check(evals("if ${B}\n x 1\nendif\ny 1\nx 2\n", "y=[1]\nx=[2]\n"));
	/* 64 `if` statements inside each other. */
	check(evals("if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\n"
		    "if 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif 1\nif ${A}\n"
		    "deep 1\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n"
		    "endif\nendif\nendif\nendif\nendif\nendif\nendif\nendif\n",
		    "deep=[1]\n"));
}

/* How many lookups does the evaluation of the whole text need? */
static int count(const char *text)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	int n = -1;

	nlookups = 0;
	if (!parse(&t, text, NULL) && !arbo_eval_tree(&t, &ctx, &out))
		n = nlookups;
	arbo_release(&t);
	arbo_release(&out);
	return n;
}

/* Only what a kept line needs is tested and looked up. */
static void lazy(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;

	/* An `if` is tested once, for all the lines in it. */
	check(count("if ${A}\na 1\nb 2\nelse\na 3\nb 4\nendif\na 5\n") == 1);
	check(count("if ${B}\na 1\nelif ${B}\na 2\nelif ${A}\na 3\n"
		    "elif ${NOPE}\na 4\nelse\na 5\nendif\n") == 3);
	/* The branches after the true one are not tested. */
	check(evals("if ${A}\na 1\nelif ${NOPE}\na 2\nendif\n", "a=[1]\n"));
	/* An `if` in a false branch is not tested. */
	check(evals("if ${B}\nif ${NOPE}\na 1\nendif\nendif\n", ""));
	/* The words of a dropped line are not looked up. */
	check(evals("if ${B}\na ${NOPE}\nendif\n", ""));
	/* `&&` and `||` end at the operand that decides. */
	check(cond("${B} && ${NOPE}") == 0 && cond("${A} || ${NOPE}") == 1);
	check(cond("${A} && ${B} && ${NOPE}") == 0);
	check(cond("${B} || ${A} || ${NOPE}") == 1);
	check(cond_fails("${A} && ${NOPE}", "f:1: unknown name 'NOPE'"));
	/* A condition without a line in it is not tested. */
	check(evals("if ${NOPE}\nendif\na 1\n", "a=[1]\n"));
	check(evals("if ${A}\na 1\nelif ${NOPE}\nendif\n", "a=[1]\n"));
	check(evals("if ${NOPE}\n# only a comment\n\nendif\na 1\n", "a=[1]\n"));

	/* One node: only the conditions around its lines are tested. */
	check(!parse(&t,
		     "if ${NOPE}\n"
		     "  other 1\n"
		     "endif\n"
		     "if ${A}\n"
		     "  x 1\n"
		     "  if ${B}\n"
		     "    x 2\n"
		     "  else\n"
		     "    x 3 ${X}\n"
		     "    x 4\n"
		     "  endif\n"
		     "else\n"
		     "  x ${NOPE}\n"
		     "endif\n", NULL));
	nlookups = 0;
	check(!arbo_eval(arbo_find(t.root, "x"), &ctx, &vals));
	check(nlookups == 3 && vals.nr == 3);
	check(vals.nr == 3 && vals.v[0].words.nr == 1 &&
	      !strcmp(vals.v[0].words.v[0], "1") &&
	      vals.v[0].item->lineno == 5);
	check(vals.nr == 3 && vals.v[1].words.nr == 2 &&
	      !strcmp(vals.v[1].words.v[1], "16") &&
	      vals.v[1].item->lineno == 9);
	check(vals.nr == 3 && vals.v[2].item->lineno == 10);
	arbo_values_release(&vals);
	check(!vals.v && !vals.nr && !vals.alloc);
	arbo_release(&t);
}

static void expressions(void)
{
	/* Numbers. */
	check(cond("\"16\" == 16") == 1 && cond("0x10 == 16") == 1);
	check(cond("010 == 10") == 1 && cond("0X1f == 31") == 1);
	check(cond("${X} == 0x10") == 1 && cond("${X} eq 0x10") == 0);
	check(cond("${X} != 16") == 0 && cond("${X} != 17") == 1);
	check(cond("${X} < 17") == 1 && cond("${X} < 16") == 0);
	check(cond("${X} > 15") == 1 && cond("${X} > 16") == 0);
	check(cond("${X} <= 16") == 1 && cond("${X} <= 15") == 0);
	check(cond("${X} >= 16") == 1 && cond("${X} >= 17") == 0);
	check(cond("-3 < 2") == 1 && cond("-0 == 0") == 1);
	check(cond("-0x10 == -16") == 1 && cond("-1 < 0") == 1);
	check(cond("-9223372036854775808 < 9223372036854775807") == 1);
	check(cond("0x7fffffffffffffff == 9223372036854775807") == 1);
	check(cond("-0x8000000000000000 == -9223372036854775808") == 1);
	check(cond("${a.b} == 7") == 1 && cond("\"${X}\" == 16") == 1);
	/* Text. */
	check(cond("${T} eq \"linux\"") == 1 && cond("${T} ne \"linux\"") == 0);
	check(cond("\"linux\" eq \"LINUX\"") == 0);
	check(cond("${T} eq \"linux64\"") == 0 && cond("${T} ne \"l\"") == 1);
	check(cond("\"${T}64\" eq \"linux64\"") == 1);
	check(cond("\"1.10\" eq \"1.1\"") == 0 && cond("16 eq 0x10") == 0);
	check(cond("${C} eq \"x y\"") == 1 && cond("\"${C}\" eq \"x y\"") == 1);
	check(cond("${D} eq \"\"") == 1 && cond("${E} eq \"\"") == 1);
	check(cond("${E} eq ${D}") == 1 && cond("\"a\\\"b\" ne \"a\"") == 1);
	/* A test: 0 is false, and every other number is true. */
	check(cond("${A}") == 1 && cond("${B}") == 0 && cond("${X}") == 1);
	check(cond("-1") == 1 && cond("0x0") == 0 && cond("\"0\"") == 0);
	check(cond("!${A}") == 0 && cond("!${B}") == 1 && cond("!5") == 0);
	check(cond("!!${X}") == 1 && cond("! ! !${A}") == 0);
	check(cond("!(${X} == 16)") == 0 && cond("(!${B}) == 1") == 1);
	/* `&&` is before `||`, and parentheses group. */
	check(cond("${A} || ${B} && ${B}") == 1);
	check(cond("(${A} || ${B}) && ${B}") == 0);
	check(cond("${B} && ${B} || ${A}") == 1);
	check(cond("${A} && ${X} && ${C} eq \"x y\"") == 1);
	check(cond("${B} || ${B} || ${B}") == 0);
	check(cond("${A} && !${B} && (${X} > 1 || ${NOPE})") == 1);
	/* An expression in parentheses gives 1 or 0. */
	check(cond("(${X} > 1) == 1") == 1 && cond("(${X} > 1) eq \"1\"") == 1);
	check(cond("(${A} && ${B}) eq \"0\"") == 1);
	check(cond("(((${A})))") == 1 && cond("( ${A} )") == 1);
	/* Spaces and tabs between the parts are optional. */
	check(cond("${X}==16") == 1 && cond("1<2") == 1 && cond("2>=2") == 1);
	check(cond("\"a\"eq\"a\"") == 1 && cond("1eq 1") == 1);
	check(cond("${A}&&${X}==16||${B}") == 1 && cond("\t${A}\t&&\t1") == 1);

	/* A value that is tested or compared as a number must be one. */
	check(cond_fails("${T}",
			 "f:1: ${T} is 'linux', which is not a number"));
	check(cond_fails("${T} == \"linux\"",
			 "f:1: ${T} is 'linux', which is not a number"));
	check(cond_fails("16 < \"abc\"", "f:1: 'abc' is not a number"));
	check(cond_fails("!\"x\"", "f:1: 'x' is not a number"));
	check(cond_fails("${A} && ${T}",
			 "f:1: ${T} is 'linux', which is not a number"));
	check(cond_fails("${B} || \"y\"", "f:1: 'y' is not a number"));
	check(cond_fails("${E}", "f:1: ${E} is '', which is not a number"));
	check(cond_fails("${D} == 0",
			 "f:1: ${D} is '', which is not a number"));
	check(cond_fails("\"\"", "f:1: '' is not a number"));
	check(cond_fails("${C}", "f:1: ${C} is 'x y', which is not a number"));
	check(cond_fails("\" 1\" == 1", "f:1: ' 1' is not a number"));
	check(cond_fails("\"1.5\" == 1", "f:1: '1.5' is not a number"));
	check(cond_fails("\"0x\" == 0", "f:1: '0x' is not a number"));
	check(cond_fails("\"+1\" == 1", "f:1: '+1' is not a number"));
	check(cond_fails("\"-\" == 1", "f:1: '-' is not a number"));
	check(cond_fails("\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\xc5\xa1"
			 "b\"",
			 "f:1: 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa...' "
			 "is not a number"));
	/* Numbers have 64 bits and a sign. */
	check(cond_fails("9223372036854775808 == 1", "f:1: the number "
			 "9223372036854775808 does not fit in 64 bits"));
	check(cond_fails("-9223372036854775809 < 1", "f:1: the number "
			 "-9223372036854775809 does not fit in 64 bits"));
	check(cond_fails("0x8000000000000000", "f:1: the number "
			 "0x8000000000000000 does not fit in 64 bits"));
	check(cond_fails("99999999999999999999999999999999999999999999 > 1",
			 "f:1: the number "
			 "9999999999999999999999999999999999999999... does not "
			 "fit in 64 bits"));
	check(cond_fails("${NOPE} eq \"\"", "f:1: unknown name 'NOPE'"));
	/* The message has the line of the `elif`. */
	check(fails("if ${B}\nx 1\nelif ${T}\nx 2\nendif\n",
		    "f:3: ${T} is 'linux', which is not a number"));
}

static void lookups(void)
{
	/* A lookup alone, in quotes and in a longer word. */
	check(evals("cmd ${C} \"${C}\" -I${T}/include\n",
		    "cmd=[x][y][x y][-Ilinux/include]\n"));
	/* A word that is only `${name}` gives all the words of the value. */
	check(evals("v ${E} ${D} ${C} end\n", "v=[][x][y][end]\n"));
	check(evals("v ${E}\n", "v=\n"));
	/* In quotes or in a longer word, the words are joined. */
	check(evals("v \"${E}\" a${E}b ${E}${E} \"${D}\" ${C}${C} \"\"${C}\n",
		    "v=[][ab][][][x yx y][x y]\n"));
	check(evals("v ${a.b} x${a.b}y \"${A} ${B}\"\n", "v=[7][x7y][1 0]\n"));
	/* The value is used as it is: it is not read again. */
	check(evals("v ${Q} \"${Q}\"\n",
		    "v=[\"q\"][${A}][\\][\"q\" ${A} \\]\n"));
	/* Only `${` starts a lookup. In quotes, `\${` is the two characters. */
	check(evals("v $ $A a$ $$ \"\\${A}\" \"${A}$\" $${A} ${A}{ \\${A}\n",
		    "v=[$][$A][a$][$$][${A}][1$][$1][1{][\\1]\n"));
	/* A text line has no lookups. */
	check(evals("t\n| ${A}\n", "t=[${A}]\n"));
	check(fails("a 1\nb x${NOPE}\n", "f:2: unknown name 'NOPE'"));
	check(fails("a {\n b ${nope.x}\n}\n", "f:2: unknown name 'nope.x'"));
}

/* What record() saw in its last call. */
static struct {
	char name[32];
	char from[64];
	char file[16];
	size_t lineno;
	size_t depth;
	enum arbo_use use;
	int up_ok;
} seen;

/* A lookup function that keeps its context in `seen`. */
static int record(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* The path of the node where the search starts, or "-" for none. */
	if (ctx->from)
		check(!arbo_path(ctx->from, &sb));
	else
		check(!bazo_sbuf_addstr(&sb, "-"));
	check(strlen(name) < sizeof(seen.name) && sb.len < sizeof(seen.from));
	strcpy(seen.name, ctx->name);
	strcpy(seen.from, sb.buf);
	strcpy(seen.file, ctx->file->name);
	seen.lineno = ctx->lineno;
	seen.depth = ctx->depth;
	seen.use = ctx->use;
	/* The context above is the one of the program. */
	seen.up_ok = ctx->up && !ctx->up->name && !ctx->up->up &&
		     !ctx->up->depth && !ctx->up->file && !ctx->up->from &&
		     ctx->lookup == record && ctx->data == data &&
		     ctx->name == name && data == (void *)vars;
	bazo_sbuf_release(&sb);
	return lookup(ctx, name, value, data);
}

/*
 * Evaluate the text. Did record() see this name, this use, this line, and
 * the node with the path `from` as the start of the search?
 */
static int sees(const char *text, const char *name, enum arbo_use use,
		const char *from, size_t lineno)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct arbo_ctx ctx;
	int ok;

	arbo_ctx_init(&ctx, record, (void *)vars, NULL);
	memset(&seen, 0, sizeof(seen));
	ok = !parse(&t, text, NULL) && !arbo_eval_tree(&t, &ctx, &out) &&
	     !strcmp(seen.name, name) && seen.use == use &&
	     !strcmp(seen.from, from) && seen.lineno == lineno &&
	     !strcmp(seen.file, "f") && seen.depth == 1 && seen.up_ok;
	arbo_release(&t);
	arbo_release(&out);
	return ok;
}

/* The context tells the lookup function where and how a name is used. */
static void context(void)
{
	/* A number: a test, and next to a comparison of numbers. */
	check(sees("if ${A}\nx 1\nendif\n", "A", ARBO_NUMBER, "", 1));
	check(sees("x 1\nif !${B}\nx 1\nendif\n", "B", ARBO_NUMBER, "", 2));
	check(sees("if 1 && ${A}\nx 1\nendif\n", "A", ARBO_NUMBER, "",
		   1));
	check(sees("if 0 || ${A}\nx 1\nendif\n", "A", ARBO_NUMBER, "",
		   1));
	check(sees("if ${X} == 16\nx 1\nendif\n", "X", ARBO_NUMBER, "", 1));
	check(sees("if 1 <= ${X}\nx 1\nendif\n", "X", ARBO_NUMBER, "",
		   1));
	check(sees("if (${A})\nx 1\nendif\n", "A", ARBO_NUMBER, "", 1));
	/* Text: a word, a string in quotes, and next to `eq` or `ne`. */
	check(sees("x ${A}\n", "A", ARBO_TEXT, "", 1));
	check(sees("x a${A}\n", "A", ARBO_TEXT, "", 1));
	check(sees("if ${T} eq \"linux\"\nx 1\nendif\n", "T", ARBO_TEXT,
		   "", 1));
	check(sees("if \"a\" ne ${T}\nx 1\nendif\n", "T", ARBO_TEXT, "", 1));
	check(sees("if \"${X}\" == 16\nx 1\nendif\n", "X", ARBO_TEXT, "", 1));
	check(sees("if \"${A}\"\nx 1\nendif\n", "A", ARBO_TEXT, "", 1));
	/* A value line: the node above the node of the line, and the line. */
	check(sees("p.q {\n\n  x ${A}\n}\n", "A", ARBO_TEXT, "p.q", 3));
	/* A line with a path gives the same node as the blocks. */
	check(sees("p.q.x ${A}\n", "A", ARBO_TEXT, "p.q", 1));
	check(sees("p {\n q.x ${A}\n}\n", "A", ARBO_TEXT, "p.q", 2));
	check(sees("x \"a ${A}\"\n", "A", ARBO_TEXT, "", 1));
	/* A condition names no node: the block around the `if` counts. */
	check(sees("p {\n q {\n }\n if 0\n elif ${A}\n  x 1\n endif\n}\n", "A",
		   ARBO_NUMBER, "p", 5));
	check(sees("p {\n q {\n  if ${A}\n   r.x 1\n  endif\n }\n}\n", "A",
		   ARBO_NUMBER, "p.q", 3));
	check(sees("p {\n}\nif ${A}\n p {\n  x 1\n }\nendif\n", "A",
		   ARBO_NUMBER, "", 3));
}

/* A config tool: the options of a tree, and the values from the user. */
struct tool {
	const struct arbo *t;
	const struct var *user;
};

/*
 * The value of an option: its `force` value, then the value from the user,
 * then its `default` value, then 0.
 */
static int option(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	const struct tool *tool = data;
	const struct arbo_node *opt = arbo_child(tool->t->root, name);
	const struct arbo_item *line;
	const struct var *v;
	int err;

	nlookups++;
	if (!opt)
		return arbo_error(ctx, "no option '%s'", name);
	err = arbo_eval_one(arbo_child(opt, "force"), ctx, value, &line);
	if (err || line)
		return err;
	for (v = tool->user; v && v->name; v++)
		if (!strcmp(v->name, name))
			return bazo_svec_push(value, v->words[0]);
	err = arbo_eval_one(arbo_child(opt, "default"), ctx, value, &line);
	if (err || line)
		return err;
	return bazo_svec_push(value, "0");
}

/*
 * Ask the config tool for an option of the text. Is `want` its value? An
 * error has no value: then `want` is NULL, and the message is in msg.
 */
static int ask(const char *text, const struct var *user, const char *name,
	       const char *want, struct bazo_sbuf *msg)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_svec value = BAZO_SVEC_INIT;
	struct tool tool;
	struct arbo_ctx ctx = ARBO_CTX_INIT(option, &tool, msg);
	int ok;
	int err;

	tool.t = &t;
	tool.user = user;
	bazo_sbuf_setlen(msg, 0);
	nlookups = 0;
	err = parse(&t, text, msg);
	if (!err)
		err = arbo_lookup(&ctx, NULL, name, ARBO_TEXT, &value);
	if (err)
		ok = !want && !value.nr;
	else
		ok = want && value.nr == 1 && !strcmp(value.v[0], want);
	if (!ok && value.nr)
		printf("# the value is: %s\n", value.v[0]);
	bazo_svec_release(&value);
	arbo_release(&t);
	return ok;
}

/* A config tool: default values, a loop and a forced value. */
static void config(void)
{
	static const char defaults[] =
		"log {\n"
		"\tdefault 1\n"
		"}\n"
		"color {\n"
		"\tif ${log}\n"
		"\t\tdefault 1\n"
		"\tendif\n"
		"}\n"
		"format {\n"
		"\tif ${color}\n"
		"\t\tdefault ansi\n"
		"\telse\n"
		"\t\tdefault plain\n"
		"\tendif\n"
		"}\n";
	static const char loop[] =
		"net {\n"
		"\tif ${tls}\n"
		"\t\tdefault 1\n"
		"\tendif\n"
		"}\n"
		"tls {\n"
		"\tif ${net}\n"
		"\t\tdefault 1\n"
		"\tendif\n"
		"}\n";
	static const char force[] =
		"debug {\n"
		"\ttype bool\n"
		"}\n"
		"if ${debug}\n"
		"\tlog.force 1\n"
		"endif\n";
	/* A forced value that depends on a default of another option. */
	static const char chain[] =
		"server {\n"
		"}\n"
		"if ${server}\n"
		"\tnet.force 1\n"
		"\tif ${tls}\n"
		"\t\tcerts.force 1\n"
		"\tendif\n"
		"endif\n"
		"if ${net}\n"
		"\ttls.default 1\n"
		"endif\n";
	static const struct var log0[] = {
		{ "log", { "0" } }, { NULL, { NULL } }
	};
	static const struct var net0[] = {
		{ "net", { "0" } }, { NULL, { NULL } }
	};
	static const struct var debug1[] = {
		{ "debug", { "1" } }, { NULL, { NULL } }
	};
	static const struct var debug1log0[] = {
		{ "debug", { "1" } }, { "log", { "0" } }, { NULL, { NULL } }
	};
	static const struct var log1[] = {
		{ "log", { "1" } }, { NULL, { NULL } }
	};
	static const struct var server1[] = {
		{ "server", { "1" } }, { NULL, { NULL } }
	};
	struct bazo_sbuf msg = BAZO_SBUF_INIT;

	/* format needs color, and color needs log: three lookups. */
	check(ask(defaults, NULL, "format", "ansi", &msg) && nlookups == 3);
	check(ask(defaults, log0, "format", "plain", &msg) && said(&msg, ""));
	check(ask(defaults, NULL, "log", "1", &msg) && nlookups == 1);

	/* net needs tls, and tls needs net. */
	check(ask(loop, NULL, "net", NULL, &msg));
	check(said(&msg, "f:2: loop: tls -> net -> tls"));
	check(ask(loop, NULL, "tls", NULL, &msg));
	check(said(&msg, "f:7: loop: net -> tls -> net"));
	check(ask(loop, net0, "tls", "0", &msg) && said(&msg, ""));

	/* A forced value wins over the value from the user. */
	check(ask(force, NULL, "log", "0", &msg));
	check(ask(force, debug1, "log", "1", &msg));
	check(ask(force, debug1log0, "log", "1", &msg));
	check(ask(force, log1, "log", "1", &msg));
	check(ask("if ${log}\nlog.force 1\nendif\n", NULL, "log", NULL, &msg));
	check(said(&msg, "f:1: loop: log -> log"));

	/* No loop: net needs only its own line under `if ${server}`. */
	check(ask(chain, server1, "net", "1", &msg) && said(&msg, ""));
	check(ask(chain, server1, "tls", "1", &msg) && said(&msg, ""));
	check(ask(chain, server1, "certs", "1", &msg) && said(&msg, ""));
	check(ask(chain, NULL, "certs", "0", &msg) && said(&msg, ""));

	/* The message of the lookup function, with the place of `${name}`. */
	check(ask("log {\n if ${NOPE}\n  default 1\n endif\n}\n", NULL, "log",
		  NULL, &msg));
	check(said(&msg, "f:2: no option 'NOPE'"));
	/* The program asked for the name, so there is no place. */
	check(ask("log 1\n", NULL, "NOPE", NULL, &msg));
	check(said(&msg, "no option 'NOPE'"));
	bazo_sbuf_release(&msg);
}

/*
 * A lookup function with its own search: it looks for a name under the
 * node where the search starts, and then under the root. The value is all
 * the values of the node.
 */
static int scoped(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	const struct arbo *t = data;
	struct arbo_values vals = ARBO_VALUES_INIT;
	const struct arbo_node *n;
	size_t i;
	size_t j;
	int err;

	n = arbo_find(ctx->from, name);
	if (!n)
		n = arbo_find(t->root, name);
	if (!n)
		return ARBO_ENOENT;
	err = arbo_eval(n, ctx, &vals);
	for (i = 0; !err && i < vals.nr; i++)
		for (j = 0; !err && j < vals.v[i].words.nr; j++)
			err = bazo_svec_push(value, vals.v[i].words.v[j]);
	arbo_values_release(&vals);
	return err;
}

/* The same name in two blocks is two names: no loop. */
static void scopes(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx own = ARBO_CTX_INIT(scoped, &t, &msg);
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;
	const struct arbo_ctx *ctx;
	int i;

	check(!parse(&t,
		     "target.lib {\n"
		     "\tflags -DLIB\n"
		     "\tpublic ${flags} -Ilib\n"
		     "}\n"
		     "target.app {\n"
		     "\tflags ${target.lib.public} -DAPP\n"
		     "\trecipe cc ${flags}\n"
		     "\trecipe ld ${output}\n"
		     "}\n"
		     "output a.out\n"
		     "bad {\n"
		     "\tx ${y}\n"
		     "\ty ${x}\n"
		     "}\n", &msg));
	/* The search of arbo gives the same as the one of scoped(). */
	for (i = 0; i < 2; i++) {
		ctx = i ? &none : &own;
		bazo_sbuf_setlen(&msg, 0);
		check(!arbo_eval(arbo_find(t.root, "target.app.recipe"),
				 ctx, &vals) && said(&msg, ""));
		/* Each `recipe` line is one value. */
		check(vals.nr == 2 && vals.v[0].words.nr == 4 &&
		      !strcmp(vals.v[0].words.v[0], "cc") &&
		      !strcmp(vals.v[0].words.v[1], "-DLIB") &&
		      !strcmp(vals.v[0].words.v[2], "-Ilib") &&
		      !strcmp(vals.v[0].words.v[3], "-DAPP"));
		check(vals.nr == 2 && vals.v[1].words.nr == 2 &&
		      !strcmp(vals.v[1].words.v[1], "a.out"));
		/* The same name from the same node again is a loop. */
		check(arbo_eval(arbo_find(t.root, "bad.x"), ctx, &vals) ==
		      ARBO_EDATA);
		check(said(&msg, "f:12: loop: y -> x -> y") && vals.nr == 2);
		arbo_values_release(&vals);
	}
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/* One use of the rule of instances(): a scope, and the scope inside it. */
struct inst {
	const struct arbo *t;
	const char *scope;
	struct inst *inner;
};

/*
 * `${scope}` is the name of the scope. `${inner}` is the output of the
 * rule for the scope inside it.
 */
static int inst(const struct arbo_ctx *ctx, const char *name,
		struct bazo_svec *value, void *data)
{
	const struct inst *in = data;
	struct arbo_ctx inner = *ctx;

	if (!strcmp(name, "scope"))
		return bazo_svec_push(value, in->scope);
	if (strcmp(name, "inner"))
		return ARBO_ENOENT;
	if (!in->inner)
		return 0;
	/* The same node again, with the values of the other scope. */
	inner.data = in->inner;
	return arbo_eval_one(arbo_find(in->t->root, "rule.output"),
			     &inner, value, NULL);
}

/* The same lookup with other data is not a loop. */
static void instances(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	struct inst boot = { &t, "boot", NULL };
	struct inst app = { &t, "app", &boot };
	struct arbo_ctx ctx = ARBO_CTX_INIT(inst, &app, &msg);
	const struct arbo_node *out;

	check(!parse(&t, "rule {\n\toutput ${scope}.elf ${inner}\n}\n", &msg));
	out = arbo_find(t.root, "rule.output");
	/* `${inner}` of app evaluates the line again, for boot. */
	check(!arbo_eval_one(out, &ctx, &words, NULL) && said(&msg, ""));
	check(words.nr == 2 && !strcmp(words.v[0], "app.elf") &&
	      !strcmp(words.v[1], "boot.elf"));
	/* boot inside boot: the same lookup with the same data. */
	boot.inner = &boot;
	check(arbo_eval_one(out, &ctx, &words, NULL) == ARBO_EDATA);
	check(said(&msg, "f:2: loop: inner -> inner") && words.nr == 2);
	bazo_svec_release(&words);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/*
 * Evaluate the value of `name`, as if the node `node` were in the node
 * `parent`. Is `want` its words with one space between them, or the message
 * of the error?
 */
static int in_parent(const char *text, const char *node, const char *parent,
		     const char *name, const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	size_t i;
	int ok;

	ok = !parse(&t, text, &msg);
	ctx.node = arbo_find(t.root, node);
	ctx.parent = arbo_find(t.root, parent);
	ok = ok && ctx.node && ctx.parent;
	if (ok && arbo_eval_one(arbo_find(t.root, name), &ctx, &words, NULL)) {
		ok = said(&msg, want) && !words.nr;
	} else if (ok) {
		for (i = 0; i < words.nr; i++)
			check(!bazo_sbuf_addf(&sb, "%s%s", i ? " " : "",
					      words.v[i]));
		ok = said(&msg, "") && !strcmp(sb.buf, want);
	}
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/*
 * `${sub}` is the value of `tool.names`, as if `tool` were in the block `sub`
 * of the block where it is now.
 */
static int sub(const struct arbo_ctx *ctx, const char *name,
	       struct bazo_svec *value, void *data)
{
	const struct arbo *t = data;
	struct arbo_ctx next = *ctx;

	if (strcmp(name, "sub"))
		return arbo_lookup_default(ctx, name, value);
	next.parent = arbo_child(ctx->parent, "sub");
	if (!next.parent)
		return 0;
	return arbo_eval_one(arbo_find(t->root, "tool.names"), &next, value,
			     NULL);
}

/* The context can evaluate a node as if it were in another node. */
static void parents(void)
{
	static const char text[] =
		"flags -O2\n"
		"tool {\n"
		"\town ${flags} -c\n"
		"\trun cc ${own} ${inc}\n"
		"\tpath cc ${tool.own}\n"
		"\tup ${^flags}\n"
		"\tup2 ${^^flags}\n"
		"\ttop ${.flags}\n"
		"\tif ${fast}\n"
		"\t\tmode fast\n"
		"\telse\n"
		"\t\tmode slow\n"
		"\tendif\n"
		"\tin {\n"
		"\t\trun ld ${own} ${inc}\n"
		"\t}\n"
		"}\n"
		"link ld ${flags}\n"
		"app {\n"
		"\tflags -O1\n"
		"\tinc -Iapp\n"
		"\tfast 1\n"
		"\tlib {\n"
		"\t\tflags -O0\n"
		"\t\tinc -Ilib\n"
		"\t\tfast 0\n"
		"\t}\n"
		"}\n"
		"bad {\n"
		"\tfast yes\n"
		"}\n";
	static const char loops[] =
		"tool {\n"
		"\tx ${y}\n"
		"}\n"
		"app {\n"
		"\ty ${tool.x}\n"
		"}\n";
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;

	/* The search goes from `tool` to `app.lib`, `app` and the root. */
	check(in_parent(text, "tool", "app.lib", "tool.own", "-O0 -c"));
	check(in_parent(text, "tool", "app", "tool.own", "-O1 -c"));
	/* A value in the block is evaluated in the same place. */
	check(in_parent(text, "tool", "app.lib", "tool.run",
			"cc -O0 -c -Ilib"));
	check(in_parent(text, "tool", "app", "tool.run", "cc -O1 -c -Iapp"));
	check(in_parent(text, "tool", "app.lib", "tool.path", "cc -O0 -c"));
	check(in_parent(text, "tool", "app.lib", "tool.in.run",
			"ld -O0 -c -Ilib"));
	/* `^` is the node above in this place. `.` is the root. */
	check(in_parent(text, "tool", "app.lib", "tool.up", "-O0"));
	check(in_parent(text, "tool", "app.lib", "tool.up2", "-O1"));
	check(in_parent(text, "tool", "app", "tool.up2", "-O2"));
	check(in_parent(text, "tool", "app.lib", "tool.top", "-O2"));
	/* A condition in the block. */
	check(in_parent(text, "tool", "app.lib", "tool.mode", "slow"));
	check(in_parent(text, "tool", "app", "tool.mode", "fast"));
	/* The node can also be a value. */
	check(in_parent(text, "link", "app", "link", "ld -O1"));
	/* The other nodes stay where they are. */
	check(in_parent(text, "tool", "app.lib", "link", "ld -O2"));
	check(in_parent(text, "tool", "app.lib", "app.flags", "-O1"));

	/* A message has the line of the block. */
	check(in_parent(text, "tool", "bad", "tool.run",
			"f:4: unknown name 'inc'"));
	check(in_parent(text, "tool", "bad", "tool.mode",
			"f:9: ${fast} is 'yes', which is not a number"));
	check(in_parent(loops, "tool", "app", "tool.x",
			"f:2: loop: y -> tool.x -> y"));

	/* A lookup of the program, and the whole tree. */
	check(!parse(&t, "a 1\ntool.x ${a}\nb.a 2\n", &msg));
	ctx.node = arbo_find(t.root, "tool");
	ctx.parent = arbo_find(t.root, "b");
	check(!arbo_lookup(&ctx, ctx.node, "a", ARBO_TEXT, &words));
	check(words.nr == 1 && !strcmp(words.v[0], "2"));
	check(!arbo_eval_tree(&t, &ctx, &out) &&
	      same(&out, "a=[1]\ntool.x=[2]\nb.a=[2]\n"));
	bazo_svec_release(&words);
	arbo_release(&out);
	arbo_release(&t);

	/* The same lookup in another place is not a loop. */
	check(!parse(&t,
		     "tool.names ${name} ${sub}\n"
		     "a {\n"
		     "\tname A\n"
		     "\tsub.name B\n"
		     "}\n", &msg));
	ctx.lookup = sub;
	ctx.data = &t;
	ctx.node = arbo_find(t.root, "tool");
	ctx.parent = arbo_find(t.root, "a");
	check(!arbo_eval_one(arbo_find(t.root, "tool.names"), &ctx, &words,
			     NULL));
	check(words.nr == 2 && !strcmp(words.v[0], "A") &&
	      !strcmp(words.v[1], "B") && said(&msg, ""));
	bazo_svec_release(&words);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/* Without a lookup function, arbo searches the tree for a name. */
static void default_lookup(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	int i;

	/* A value in a word, and `.` and `^` before a name. */
	check(finds("flags -Wall -g\n"
		    "dir src\n"
		    "all ${flags}\n"
		    "one \"${flags}\"\n"
		    "inc -I${dir}/include\n"
		    "cost 5$ $dir\n",
		    "flags=[-Wall][-g]\n"
		    "dir=[src]\n"
		    "all=[-Wall][-g]\n"
		    "one=[-Wall -g]\n"
		    "inc=[-Isrc/include]\n"
		    "cost=[5$][$dir]\n"));
	check(finds("flags -Wall\n"
		    "program {\n"
		    "\tflags ${^flags} -O1\n"
		    "\tedit {\n"
		    "\t\tflags ${^flags} -g\n"
		    "\t\twarn ${.flags}\n"
		    "\t\tbase ${.program.flags}\n"
		    "\t}\n"
		    "}\n",
		    "flags=[-Wall]\n"
		    "program.flags=[-Wall][-O1]\n"
		    "program.edit.flags=[-Wall][-O1][-g]\n"
		    "program.edit.warn=[-Wall]\n"
		    "program.edit.base=[-Wall][-O1]\n"));
	/* The node under the closest node above the line gives the value. */
	check(finds("flags -Wall\n"
		    "program {\n"
		    "\tflags -O1\n"
		    "\tedit {\n"
		    "\t\tflags -O2\n"
		    "\t\trun cc ${flags}\n"
		    "\t}\n"
		    "\tview {\n"
		    "\t\trun cc ${flags}\n"
		    "\t}\n"
		    "}\n"
		    "tool.run cc ${flags}\n",
		    "flags=[-Wall]\n"
		    "program.flags=[-O1]\n"
		    "program.edit.flags=[-O2]\n"
		    "program.edit.run=[cc][-O2]\n"
		    "program.view.run=[cc][-O1]\n"
		    "tool.run=[cc][-Wall]\n"));
	/* A line with a path gives the same as the line in its blocks. */
	check(finds("flags -Wall\n"
		    "program.edit.flags -O2\n"
		    "program.edit.run cc ${flags}\n"
		    "program {\n"
		    "\tedit {\n"
		    "\t\trun2 cc ${flags}\n"
		    "\t}\n"
		    "\tedit.run3 cc ${flags}\n"
		    "}\n",
		    "flags=[-Wall]\n"
		    "program.edit.flags=[-O2]\n"
		    "program.edit.run=[cc][-O2]\n"
		    "program.edit.run2=[cc][-O2]\n"
		    "program.edit.run3=[cc][-O2]\n"));
	/*
	 * A name with dots is searched as a whole. `view` has a node `cc`,
	 * but no `cc.path`, so the search goes on.
	 */
	check(finds("cc.path /usr/bin/cc\n"
		    "program {\n"
		    "\tcc.path /opt/cc\n"
		    "\tedit {\n"
		    "\t\tcc.path /home/me/cc\n"
		    "\t\trun ${cc.path}\n"
		    "\t}\n"
		    "\tview {\n"
		    "\t\tcc.name mycc\n"
		    "\t\trun ${cc.path}\n"
		    "\t}\n"
		    "}\n"
		    "tool.run ${cc.path}\n",
		    "cc.path=[/usr/bin/cc]\n"
		    "program.cc.path=[/opt/cc]\n"
		    "program.edit.cc.path=[/home/me/cc]\n"
		    "program.edit.run=[/home/me/cc]\n"
		    "program.view.cc.name=[mycc]\n"
		    "program.view.run=[/opt/cc]\n"
		    "tool.run=[/usr/bin/cc]\n"));
	/* A node in a block side by side is found only with its path. */
	check(misses("program {\n\tview.flags -O1\n\tedit.run cc ${flags}\n}\n",
		     "f:3: unknown name 'flags'"));
	check(finds("program {\n"
		    "\tview.flags -O1\n"
		    "\tedit.run cc ${view.flags} ${program.view.flags}\n"
		    "}\n",
		    "program.view.flags=[-O1]\n"
		    "program.edit.run=[cc][-O1][-O1]\n"));

	/* Only a kept value line gives a value: here the outer one. */
	check(finds("flags -O2\n"
		    "debug 0\n"
		    "program.edit {\n"
		    "\tif ${debug}\n"
		    "\t\tflags -g\n"
		    "\tendif\n"
		    "\trun cc ${flags}\n"
		    "}\n",
		    "flags=[-O2]\n"
		    "debug=[0]\n"
		    "program.edit.run=[cc][-O2]\n"));
	check(finds("flags -O2\n"
		    "debug 1\n"
		    "program.edit {\n"
		    "\tif ${debug}\n"
		    "\t\tflags -g\n"
		    "\tendif\n"
		    "\trun cc ${flags}\n"
		    "}\n",
		    "flags=[-O2]\n"
		    "debug=[1]\n"
		    "program.edit.flags=[-g]\n"
		    "program.edit.run=[cc][-g]\n"));
	/* A kept line without words is a value: the search ends there. */
	check(finds("flags -O2\n"
		    "program.edit {\n"
		    "\tflags\n"
		    "\trun cc ${flags}\n"
		    "}\n",
		    "flags=[-O2]\n"
		    "program.edit.flags=\n"
		    "program.edit.run=[cc]\n"));
	/* A node with only nodes or a block under it gives no value. */
	check(finds("cc gcc\n"
		    "program.edit {\n"
		    "\tcc.flags -O2\n"
		    "\trun ${cc} ${cc.flags}\n"
		    "}\n",
		    "cc=[gcc]\n"
		    "program.edit.cc.flags=[-O2]\n"
		    "program.edit.run=[gcc][-O2]\n"));
	check(finds("cc gcc\nprogram.edit {\n\tcc {\n\t}\n\trun ${cc}\n}\n",
		    "cc=[gcc]\n"
		    "program.edit.cc\n"
		    "program.edit.run=[gcc]\n"));
	check(misses("a.cc {\n}\na.run ${cc}\n", "f:3: unknown name 'cc'"));

	/* The value is the words of all kept lines, in their order. */
	check(finds("flags -O2\n"
		    "flags -g \"a b\"\n"
		    "if 1\n"
		    "\tflags -Wall\n"
		    "endif\n"
		    "if 0\n"
		    "\tflags -Werror\n"
		    "endif\n"
		    "run cc ${flags}\n"
		    "all \"${flags}\" x${flags}\n",
		    "flags=[-O2]\n"
		    "flags=[-g][a b]\n"
		    "flags=[-Wall]\n"
		    "run=[cc][-O2][-g][a b][-Wall]\n"
		    "all=[-O2 -g a b -Wall][x-O2 -g a b -Wall]\n"));
	check(finds("t\n| a  b\nx ${t} end\n", "t=[a  b]\nx=[a  b][end]\n"));
	/* The lines of two files. */
	check(!parse_as(&t, "f", "flags -O2\n", &msg) &&
	      !parse_as(&t, "g", "flags -g\nrun cc ${flags}\n", &msg));
	check(!arbo_eval_one(arbo_find(t.root, "run"), &none, &words, NULL));
	check(words.nr == 3 && !strcmp(words.v[1], "-O2") &&
	      !strcmp(words.v[2], "-g") && said(&msg, ""));
	arbo_release(&t);

	/*
	 * A name in the value of a node is searched from the place of that
	 * node: `${dir}` of `inc` is the outer `dir`.
	 */
	check(finds("dir /usr\n"
		    "inc -I${dir}/include\n"
		    "program {\n"
		    "\tdir /opt\n"
		    "\trun cc ${inc}\n"
		    "}\n",
		    "dir=[/usr]\n"
		    "inc=[-I/usr/include]\n"
		    "program.dir=[/opt]\n"
		    "program.run=[cc][-I/usr/include]\n"));
	/* A name in a condition is searched from the block around it. */
	check(finds("on 0\n"
		    "program.edit {\n"
		    "\ton 1\n"
		    "\tif ${on}\n"
		    "\t\tflags -g\n"
		    "\tendif\n"
		    "}\n"
		    "if ${on}\n"
		    "\tprogram.edit.other 1\n"
		    "endif\n",
		    "on=[0]\n"
		    "program.edit.on=[1]\n"
		    "program.edit.flags=[-g]\n"));
	check(finds("n 3\nif ${n} > 2 && \"${n}\" eq \"3\"\nbig 1\nendif\n",
		    "n=[3]\nbig=[1]\n"));
	check(misses("name x\nif ${name}\ny 1\nendif\n",
		     "f:2: ${name} is 'x', which is not a number"));
	check(misses("n 1 2\nif ${n}\ny 1\nendif\n",
		     "f:2: ${n} is '1 2', which is not a number"));
	check(misses("n\nif ${n}\ny 1\nendif\n",
		     "f:2: ${n} is '', which is not a number"));

	/* No node, and errors in the value of a node. */
	check(misses("a 1\nb.c x ${nope}\n", "f:2: unknown name 'nope'"));
	check(misses("b ${a}\na 1 ${nope}\n", "f:2: unknown name 'nope'"));
	check(misses("b ${a}\nif ${nope}\na 1\nendif\n",
		     "f:2: unknown name 'nope'"));

	/* An error in the closest node ends the search. */
	check(!parse(&t, "a 2\np {\n\ta 1 ${nope}\n\tb ${a}\n}\n", &msg));
	check(arbo_eval_one(arbo_find(t.root, "p.b"), &none, &words, NULL) ==
	      ARBO_EDATA);
	check(said(&msg, "f:3: unknown name 'nope'") && words.nr == 3);
	bazo_sbuf_setlen(&msg, 0);
	arbo_release(&t);

	/* A value that needs its own node is a loop. */
	check(misses("flags ${flags} -g\n", "f:1: loop: flags -> flags"));
	check(misses("flags -O2\nprogram {\n\tflags ${flags} -g\n}\n",
		     "f:3: loop: flags -> flags"));
	check(misses("flags -O2\n"
		     "program.edit {\n"
		     "\tmyflags ${flags}\n"
		     "\tflags ${myflags} -g\n"
		     "}\n",
		     "f:3: loop: flags -> myflags -> flags"));
	check(misses("if ${on}\non 1\nendif\n", "f:1: loop: on -> on"));
	/* The same name from another node is not a loop. */
	check(finds("flags -O2\n"
		    "myflags ${flags}\n"
		    "program.edit {\n"
		    "\tflags ${myflags} -g\n"
		    "\trun cc ${flags}\n"
		    "}\n",
		    "flags=[-O2]\n"
		    "myflags=[-O2]\n"
		    "program.edit.flags=[-O2][-g]\n"
		    "program.edit.run=[cc][-O2][-g]\n"));

	/* 100 lookups can need each other, but not 101. */
	for (i = 0; i < 100; i++)
		check(!bazo_sbuf_addf(&sb, "n%d ${n%d}\n", i, i + 1));
	check(!bazo_sbuf_addstr(&sb, "n100 1\n"));
	check(!parse(&t, sb.buf, &msg));
	check(!arbo_eval_one(arbo_find(t.root, "n0"), &none, &words, NULL));
	check(words.nr == 4 && !strcmp(words.v[3], "1") && said(&msg, ""));
	arbo_release(&t);
	bazo_sbuf_setlen(&sb, sb.len - strlen("n100 1\n"));
	check(!bazo_sbuf_addstr(&sb, "n100 ${n101}\nn101 1\n"));
	check(!parse(&t, sb.buf, &msg));
	check(arbo_eval_one(arbo_find(t.root, "n0"), &none, &words, NULL) ==
	      ARBO_EDATA);
	check(said(&msg, "f:101: more than 100 lookups need each other") &&
	      words.nr == 4);
	arbo_release(&t);
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	bazo_sbuf_release(&msg);
}

/* `.` and `^` before a name set the node where the search starts. */
static void prefixes(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec value = BAZO_SVEC_INIT;
	const struct arbo_node *edit;

	/* `.` is a full path. Each `^` starts the search one node higher. */
	check(finds("flags -Wall\n"
		    "program {\n"
		    "\tflags -O1\n"
		    "\tedit {\n"
		    "\t\tflags -O2\n"
		    "\t\ta ${flags}\n"
		    "\t\tb ${.flags}\n"
		    "\t\tc ${.program.flags}\n"
		    "\t\td ${.program.edit.flags}\n"
		    "\t\te ${^flags}\n"
		    "\t\tf ${^^flags}\n"
		    "\t\tg ${^program.flags}\n"
		    "\t\th \"${.flags} ${^flags}\" -x${^^flags}\n"
		    "\t}\n"
		    "}\n",
		    "flags=[-Wall]\n"
		    "program.flags=[-O1]\n"
		    "program.edit.flags=[-O2]\n"
		    "program.edit.a=[-O2]\n"
		    "program.edit.b=[-Wall]\n"
		    "program.edit.c=[-O1]\n"
		    "program.edit.d=[-O2]\n"
		    "program.edit.e=[-O1]\n"
		    "program.edit.f=[-Wall]\n"
		    "program.edit.g=[-O1]\n"
		    "program.edit.h=[-Wall -O1][-x-Wall]\n"));
	/* A full path is not searched in the nodes above. */
	check(misses("flags -Wall\nprogram.edit {\n\tflags -O2\n"
		     "\ta ${.edit.flags}\n}\n",
		     "f:4: unknown name '.edit.flags'"));
	/* There is no node above the root. */
	check(misses("flags -Wall\na ${^flags}\n",
		     "f:2: unknown name '^flags'"));
	check(misses("flags -Wall\np.q.a ${^^^flags}\n",
		     "f:2: unknown name '^^^flags'"));
	check(finds("flags -Wall\np.q.a ${^^flags}\n",
		    "flags=[-Wall]\np.q.a=[-Wall]\n"));
	/* A node adds words to the value of the closest node above it. */
	check(finds("flags -Wall\n"
		    "program {\n"
		    "\tflags ${^flags} -O1\n"
		    "\tedit {\n"
		    "\t\tflags ${^flags} -g\n"
		    "\t\trun cc ${flags}\n"
		    "\t\ttwo ${^^flags}\n"
		    "\t}\n"
		    "}\n",
		    "flags=[-Wall]\n"
		    "program.flags=[-Wall][-O1]\n"
		    "program.edit.flags=[-Wall][-O1][-g]\n"
		    "program.edit.run=[cc][-Wall][-O1][-g]\n"
		    "program.edit.two=[-Wall]\n"));
	/* In a condition. */
	check(finds("on 1\n"
		    "program {\n"
		    "\ton 0\n"
		    "\tif ${^on}\n"
		    "\t\tx 1\n"
		    "\tendif\n"
		    "\tif ${.on} && !${on}\n"
		    "\t\ty 1\n"
		    "\tendif\n"
		    "}\n",
		    "on=[1]\nprogram.on=[0]\nprogram.x=[1]\nprogram.y=[1]\n"));
	check(misses("if ${.n}\ny 1\nendif\nn x\n",
		     "f:1: ${.n} is 'x', which is not a number"));
	/*
	 * `^` counts from the place where it is written: `${^x}` of `a.y`
	 * is the `x` of the root, also for a lookup of `y` in `a.b`.
	 */
	check(finds("x 1\n"
		    "a {\n"
		    "\tx 2\n"
		    "\ty ${^x}\n"
		    "\tb {\n"
		    "\t\tx 3\n"
		    "\t\tz ${y}\n"
		    "\t}\n"
		    "}\n",
		    "x=[1]\na.x=[2]\na.y=[1]\na.b.x=[3]\na.b.z=[1]\n"));
	/* The node where the search starts is a part of the loop rule. */
	check(misses("x ${.x}\n", "f:1: loop: x -> x"));
	check(misses("p {\n\tx ${y}\n\ty ${^p.x}\n}\n",
		     "f:2: loop: y -> p.x -> y"));
	check(misses("p.x ${^x}\nx ${p.x}\n", "f:1: loop: x -> p.x -> x"));

	/* A lookup function gets the name without the `.` or the `^`. */
	check(evals("v ${.A} ${^A} ${^^a.b} \"${.C}\"\n",
		    "v=[1][1][7][x y]\n"));
	check(fails("a ${^NOPE}\n", "f:1: unknown name '^NOPE'"));
	check(fails("a.b ${.NOPE}\n", "f:1: unknown name '.NOPE'"));
	check(sees("p.q {\n x ${.A}\n}\n", "A", ARBO_TEXT, "", 2));
	check(sees("p.q {\n x ${^A}\n}\n", "A", ARBO_TEXT, "p", 2));
	check(sees("p.q {\n x ${^^A}\n}\n", "A", ARBO_TEXT, "", 2));
	check(sees("p.q {\n x ${^^^A}\n}\n", "A", ARBO_TEXT, "-", 2));
	check(sees("p.q.x ${^A}\n", "A", ARBO_TEXT, "p", 1));
	check(sees("x ${.A}\n", "A", ARBO_TEXT, "", 1));
	check(sees("x ${^a.b}\n", "a.b", ARBO_TEXT, "-", 1));
	check(sees("p {\n if ${^A}\n  x 1\n endif\n}\n", "A", ARBO_NUMBER, "",
		   2));
	check(sees("p {\n if ${.X} == 16\n  x 1\n endif\n}\n", "X",
		   ARBO_NUMBER, "", 2));

	/* The program asks for a name from a node. */
	check(!parse(&t, "flags -Wall\nprogram {\n\tflags -O1\n\tedit {\n"
		     "\t\tflags -O2 -g\n\t}\n}\n", &msg));
	edit = arbo_find(t.root, "program.edit");
	check(!bazo_svec_push(&value, "old"));
	check(!arbo_lookup(&none, edit, "flags", ARBO_TEXT, &value));
	check(value.nr == 3 && !strcmp(value.v[0], "old") &&
	      !strcmp(value.v[1], "-O2") && !strcmp(value.v[2], "-g"));
	check(!arbo_lookup(&none, edit, "^flags", ARBO_TEXT, &value));
	check(value.nr == 4 && !strcmp(value.v[3], "-O1"));
	check(!arbo_lookup(&none, edit, "^^flags", ARBO_TEXT, &value));
	check(value.nr == 5 && !strcmp(value.v[4], "-Wall"));
	check(!arbo_lookup(&none, edit, ".program.flags", ARBO_TEXT, &value));
	check(value.nr == 6 && !strcmp(value.v[5], "-O1"));
	/* `edit.flags` is under `program`, the node above `edit`. */
	check(!arbo_lookup(&none, edit, "edit.flags", ARBO_TEXT, &value));
	check(value.nr == 8 && !strcmp(value.v[7], "-g"));
	check(!arbo_lookup(&none, t.root, "program.edit.flags", ARBO_TEXT,
			   &value));
	check(value.nr == 10 && !strcmp(value.v[8], "-O2") && said(&msg, ""));
	check(arbo_lookup(&none, edit, ".edit.flags", ARBO_TEXT, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "unknown name '.edit.flags'") && value.nr == 10);
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&none, edit, "^^^flags", ARBO_TEXT, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "unknown name '^^^flags'") && value.nr == 10);
	/* Without a node, there is no root to start at. */
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&none, NULL, ".flags", ARBO_TEXT, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "unknown name '.flags'") && value.nr == 10);
	bazo_svec_release(&value);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/*
 * The lookup function of a program that knows `os` and `debug`. It lets
 * arbo search the tree for every other name.
 */
static int partly(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	size_t nr = value->nr;
	int err;

	(void)data;
	nlookups++;
	if (!strcmp(name, "os"))
		return bazo_svec_push(value, "linux");
	if (!strcmp(name, "debug"))
		return bazo_svec_push(value, "1");
	err = arbo_lookup_default(ctx, name, value);
	/* On an error, the value does not change. */
	check(!err || value->nr == nr);
	return err;
}

/* A lookup function can let arbo search the tree for a name. */
static void own_lookup(void)
{
	/* The function decides: its `os` wins over the node `os`. */
	nlookups = 0;
	check(evals_with(partly, NULL,
			 "os none\n"
			 "flags -O2 -D${os}\n"
			 "program {\n"
			 "\tif ${debug}\n"
			 "\t\tflags ${^flags} -g\n"
			 "\tendif\n"
			 "\trun cc ${flags} ${.os}\n"
			 "}\n",
			 "os=[none]\n"
			 "flags=[-O2][-Dlinux]\n"
			 "program.flags=[-O2][-Dlinux][-g]\n"
			 "program.run=[cc][-O2][-Dlinux][-g][linux]\n"));
	/*
	 * Line 2: os. Line 4: debug. Line 5: flags, os. Line 7: flags,
	 * debug, flags, os, and then os.
	 */
	check(nlookups == 9);
	/*
	 * arbo does not search the tree after the function: a name that the
	 * function does not know is unknown, also when a node has the name.
	 */
	check(fails("NOPE 1\na ${NOPE}\n", "f:2: unknown name 'NOPE'"));
	check(fails("NOPE 1\nif ${.NOPE}\na 1\nendif\n",
		    "f:2: unknown name '.NOPE'"));
	/* The search finds no node: the name is unknown. */
	check(fails_with(partly, NULL, "a 1\nb.c x ${a} ${nope}\n",
			 "f:2: unknown name 'nope'"));
	/* An error in the value of a node, after the search added a word. */
	check(fails_with(partly, NULL, "b ${os} ${a}\na 1 ${nope}\n",
			 "f:2: unknown name 'nope'"));
	check(fails_with(partly, NULL, "flags ${flags} -D${os}\n",
			 "f:1: loop: flags -> flags"));
}

/* The value of "n<i>" is the value of "n<i+1>". "n<last>" is 1. */
static int chain(const struct arbo_ctx *ctx, const char *name,
		 struct bazo_svec *value, void *data)
{
	int last = *(int *)data;
	int i = atoi(name + 1);
	char next[16];

	check(ctx->depth == (size_t)i + 1);
	if (i == last)
		return bazo_svec_push(value, "1");
	snprintf(next, sizeof(next), "n%d", i + 1);
	return arbo_lookup(ctx, ctx->from, next, ctx->use, value);
}

/* A lookup function that asks for its own name, or for another one. */
static int self(const struct arbo_ctx *ctx, const char *name,
		struct bazo_svec *value, void *data)
{
	(void)data;
	if (!strcmp(name, "P"))
		return arbo_lookup(ctx, NULL, "Q", ARBO_TEXT, value);
	if (!strcmp(name, "Q"))
		return arbo_lookup(ctx, NULL, "P", ARBO_NUMBER, value);
	if (!strcmp(name, "W")) {
		int err = bazo_svec_push(value, "w");

		if (err)
			return err;
		return arbo_lookup(ctx, NULL, "NOPE", ARBO_TEXT, value);
	}
	return ARBO_ENOENT;
}

/* Lookups that the program asks for. */
static void asks(void)
{
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_svec value = BAZO_SVEC_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	int last;

	/* The words are added at the end. */
	check(!bazo_svec_push(&value, "old"));
	check(!arbo_lookup(&ctx, NULL, "C", ARBO_TEXT, &value));
	check(value.nr == 3 && !strcmp(value.v[0], "old") &&
	      !strcmp(value.v[2], "y"));
	check(arbo_lookup(&ctx, NULL, "NOPE", ARBO_TEXT, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "unknown name 'NOPE'") && value.nr == 3);

	/*
	 * Without a lookup function, arbo searches the tree. Without a
	 * node, and in a tree without the name, there is no value.
	 */
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&none, NULL, "A", ARBO_TEXT, &value) == ARBO_EDATA);
	check(said(&msg, "unknown name 'A'") && value.nr == 3);
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&none, t.root, "A", ARBO_TEXT, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "unknown name 'A'") && value.nr == 3);
	bazo_sbuf_setlen(&msg, 0);
	check(!parse(&t, "x 1\ny ${A}\n", &msg));
	check(arbo_eval_tree(&t, &none, &out) == ARBO_EDATA);
	check(said(&msg, "f:2: unknown name 'A'"));
	arbo_release(&t);

	/* P needs Q, and Q needs P. */
	bazo_sbuf_setlen(&msg, 0);
	ctx.lookup = self;
	check(arbo_lookup(&ctx, NULL, "P", ARBO_TEXT, &value) == ARBO_EDATA);
	check(said(&msg, "loop: P -> Q -> P") && value.nr == 3);
	/* The words of a lookup that fails later are removed. */
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&ctx, NULL, "W", ARBO_TEXT, &value) == ARBO_EDATA);
	check(said(&msg, "unknown name 'NOPE'") && value.nr == 3);
	/* The message has the place of the nearest lookup in a file. */
	bazo_sbuf_setlen(&msg, 0);
	check(!parse(&t, "x 1\ny {\n z ${W}\n}\n", &msg));
	check(arbo_eval_tree(&t, &ctx, &out) == ARBO_EDATA);
	check(said(&msg, "f:3: unknown name 'NOPE'"));
	arbo_release(&t);

	/* 100 lookups can need each other, but not 101. */
	bazo_sbuf_setlen(&msg, 0);
	ctx.lookup = chain;
	ctx.data = &last;
	last = 99;
	check(!arbo_lookup(&ctx, NULL, "n0", ARBO_NUMBER, &value));
	check(value.nr == 4 && !strcmp(value.v[3], "1"));
	last = 100;
	check(arbo_lookup(&ctx, NULL, "n0", ARBO_NUMBER, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "more than 100 lookups need each other") &&
	      value.nr == 4);

	bazo_svec_release(&value);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
}

static void eval_node(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	const struct arbo_item *line;
	const struct arbo_node *n;

	check(!parse(&t,
		     "src a.c\n"
		     "if ${A}\n"
		     "  src b.c ${C}\n"
		     "  one 1\n"
		     "else\n"
		     "  src c.c\n"
		     "  one 2\n"
		     "  none 1\n"
		     "endif\n"
		     "src\n"
		     "two 1\n"
		     "if ${X} == 16\n"
		     "  two ${T}\n"
		     "endif\n"
		     "bad ${NOPE}\n"
		     "sub.x 1\n", &msg));

	/* All the values of a node, in the order of the lines. */
	n = arbo_find(t.root, "src");
	check(!arbo_eval(n, &ctx, &vals) && vals.nr == 3);
	check(vals.nr == 3 && vals.v[0].item == value_at(n, 0) &&
	      vals.v[0].words.nr == 1 && !vals.v[0].words.v[1]);
	check(vals.nr == 3 && vals.v[1].item == value_at(n, 1) &&
	      vals.v[1].words.nr == 3 && !strcmp(vals.v[1].words.v[2], "y"));
	check(vals.nr == 3 && vals.v[2].item == value_at(n, 3) &&
	      !vals.v[2].words.nr);
	/* The next values are added at the end. */
	check(!arbo_eval(arbo_find(t.root, "one"), &ctx, &vals));
	check(vals.nr == 4 && !strcmp(vals.v[3].words.v[0], "1"));
	/* No kept line, no value line, and no node. */
	check(!arbo_eval(arbo_find(t.root, "none"), &ctx, &vals));
	check(!arbo_eval(arbo_find(t.root, "sub"), &ctx, &vals));
	check(!arbo_eval(NULL, &ctx, &vals) && vals.nr == 4);
	/* On an error, the values do not change. */
	check(arbo_eval(arbo_find(t.root, "bad"), &ctx, &vals) == ARBO_EDATA);
	check(said(&msg, "f:15: unknown name 'NOPE'") && vals.nr == 4);
	bazo_sbuf_setlen(&msg, 0);

	/* A node with at most one value. */
	check(!bazo_svec_push(&words, "old"));
	line = value_at(n, 0);
	check(!arbo_eval_one(arbo_find(t.root, "none"), &ctx, &words, &line));
	check(!line && words.nr == 1);
	line = value_at(n, 0);
	check(!arbo_eval_one(NULL, &ctx, &words, &line) && !line);
	check(!arbo_eval_one(arbo_find(t.root, "one"), &ctx, &words, &line));
	check(line && line->lineno == 4 && words.nr == 2 &&
	      !strcmp(words.v[1], "1"));
	line = NULL;
	check(arbo_eval_one(arbo_find(t.root, "two"), &ctx, &words,
			    &line) == ARBO_EDATA);
	check(said(&msg, "f:13: second value of 'two'; the first one is at "
		   "f:11") && !line && words.nr == 2);
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_eval_one(arbo_find(t.root, "bad"), &ctx, &words,
			    &line) == ARBO_EDATA);
	check(said(&msg, "f:15: unknown name 'NOPE'") && words.nr == 2);

	/* Without a buffer, an error gives only the code. */
	ctx.msg = NULL;
	check(arbo_eval(arbo_find(t.root, "bad"), &ctx, &vals) ==
	      ARBO_EDATA && vals.nr == 4);
	check(parse(&t, "a \"b\n", NULL) == ARBO_EDATA);
	/* A message is added at the end of the buffer. */
	check(!bazo_sbuf_addstr(&msg, " | "));
	check(parse(&t, "}\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:15: unknown name 'NOPE' | f:1: '}' without a "
		   "block"));

	bazo_svec_release(&words);
	arbo_values_release(&vals);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/*
 * A file with a block, conditions, lookups and text lines. arbo_write()
 * gives the same text.
 */
static const char example[] =
	"# The text editor of the project.\n"
	"program.edit {\n"
	"\tversion 1.10\n"
	"\tsummary \"A small text editor\"\n"
	"\tpackage edit-${version}.tar.gz\n"
	"\tsources main.c buffer.c\n"
	"\tif ${os} eq \"windows\"\n"
	"\t\tsources console_win.c\n"
	"\t\tlibs user32\n"
	"\telse\n"
	"\t\tsources console_posix.c\n"
	"\t\tif ${os} eq \"linux\"\n"
	"\t\t\tflags -D_GNU_SOURCE\n"
	"\t\tendif\n"
	"\tendif\n"
	"\thelp\n"
	"\t\t| Edits text files.\n"
	"\t\t| Press F1 for the list of keys.\n"
	"}\n";

/*
 * A program with one value of its own: the function gives the value of
 * `os`, and arbo searches the tree for the other names.
 */
static int os_lookup(const struct arbo_ctx *ctx, const char *name,
		     struct bazo_svec *value, void *data)
{
	nlookups++;
	if (strcmp(name, "os"))
		return arbo_lookup_default(ctx, name, value);
	return bazo_svec_push(value, data);
}

static const struct var os_linux[] = {
	{ "os", { "linux" } }, { NULL, { NULL } }
};

static const struct var os_windows[] = {
	{ "os", { "windows" } }, { NULL, { NULL } }
};

static void eval_tree(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(os_lookup, "linux", &msg);
	const struct arbo_node *n;

	check(!parse_as(&t, "example.arbo", example, &msg));
	check(writes(file_at(&t, 0), example));
	/* One lookup of `version`, and two of `os`. */
	nlookups = 0;
	check(!arbo_eval_tree(&t, &ctx, &out) && nlookups == 3);
	check(same(&out,
		   "program.edit.version=[1.10]\n"
		   "program.edit.summary=[A small text editor]\n"
		   "program.edit.package=[edit-1.10.tar.gz]\n"
		   "program.edit.sources=[main.c][buffer.c]\n"
		   "program.edit.sources=[console_posix.c]\n"
		   "program.edit.flags=[-D_GNU_SOURCE]\n"
		   "program.edit.help=[Edits text files.\n"
		   "Press F1 for the list of keys.]\n"));
	/* The result is a file without conditions and comments. */
	check(out.nr_files == 1 && writes(file_at(&out, 0),
	      "program.edit {\n"
	      "\tversion 1.10\n"
	      "\tsummary \"A small text editor\"\n"
	      "\tpackage edit-1.10.tar.gz\n"
	      "\tsources main.c buffer.c\n"
	      "\tsources console_posix.c\n"
	      "\tflags -D_GNU_SOURCE\n"
	      "\thelp\n"
	      "\t\t| Edits text files.\n"
	      "\t\t| Press F1 for the list of keys.\n"
	      "}\n"));

	/* The result does not need the first tree. */
	arbo_release(&t);
	n = arbo_find(out.root, "program.edit.flags");
	check(n && n->nr_values == 1 &&
	      !strcmp(value_at(n, 0)->file->name, "example.arbo") &&
	      value_at(n, 0)->lineno == 13 &&
	      value_at(n, 0)->block == n->parent && value_at(n, 0)->node == n &&
	      value_at(n, 0)->parent->kind == ARBO_BLOCK);
	n = arbo_find(out.root, "program.edit");
	check(n && n->nr_blocks == 1 && block_at(n, 0)->lineno == 2 &&
	      block_at(n, 0)->block == out.root && !n->nr_values &&
	      block_at(n, 0)->nr_items == 7 && !block_at(n, 0)->comment);
	check(sound(&out));

	/* The result of another evaluation is added to the tree. */
	ctx.data = "windows";
	check(!parse(&t, "extra {\n\tx ${os}\n}\nprogram.edit.libs m\n", &msg));
	check(!arbo_eval_tree(&t, &ctx, &out));
	n = arbo_find(out.root, "program.edit.libs");
	check(n && n->nr_values == 1 &&
	      !strcmp(value_at(n, 0)->file->name, "f") &&
	      !strcmp(value_at(n, 0)->words[0], "m"));
	n = arbo_find(out.root, "extra.x");
	check(n && !strcmp(value_at(n, 0)->words[0], "windows") &&
	      out.nr_files == 2 && sound(&out));

	/* On an error, the tree does not change. */
	arbo_release(&t);
	check(!parse(&t, "more.a 1\nextra.y 2\nmore.b ${NOPE}\n", &msg));
	check(arbo_eval_tree(&t, &ctx, &out) == ARBO_EDATA);
	check(said(&msg, "f:3: unknown name 'NOPE'") && out.nr_files == 2);
	check(!arbo_find(out.root, "more") &&
	      !arbo_find(out.root, "extra.y") &&
	      arbo_find(out.root, "extra.x") && sound(&out));

	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
}

/* The lines of a file as items: what the file says. */
static void items(void)
{
	static const char text[] =
		"# head\n"
		"\n"
		"\n"
		"a 1 # one\n"
		"b {\n"
		"  c\n"
		"  | t\n"
		"}\n"
		"if ${A}==1\n"
		"  d 2\n"
		"elif !${B}\n"
		"else\n"
		"  #!x\n"
		"endif\n";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_item *f;
	const struct arbo_item *it;
	const struct arbo_item *in;

	check(!parse(&t, text, NULL));
	f = file_at(&t, 0);
	check(t.nr_files == 1 && f->kind == ARBO_FILE &&
	      !strcmp(f->name, "f") && !f->parent && f->file == f &&
	      f->block == t.root && f->nr_items == 5 && !f->lineno &&
	      !f->node && !f->comment);

	it = it_at(f, 0);
	check(it->kind == ARBO_COMMENT && !strcmp(it->comment, "head") &&
	      it->lineno == 1 && it->parent == f && it->file == f &&
	      it->block == t.root && !it->node && !it->name && !it->nr_items);
	/* A row of empty lines is one item. */
	it = it_at(f, 1);
	check(it->kind == ARBO_BLANK && it->lineno == 2 && !it->comment);

	/* Only a comment line has a comment: `#` after a name is a word. */
	it = it_at(f, 2);
	check(it->kind == ARBO_VALUE && !strcmp(it->name, "a") &&
	      it->nr_words == 3 && !strcmp(it->words[0], "1") &&
	      !strcmp(it->words[1], "#") && !strcmp(it->words[2], "one") &&
	      !it->comment && it->lineno == 4 &&
	      it->node == arbo_find(t.root, "a") && !it->expr);

	it = it_at(f, 3);
	check(it->kind == ARBO_BLOCK && !strcmp(it->name, "b") &&
	      !it->comment && it->lineno == 5 &&
	      it->nr_items == 1 && it->node == arbo_find(t.root, "b"));
	in = it_at(it, 0);
	check(in->kind == ARBO_VALUE && !strcmp(in->name, "c") &&
	      in->is_text && in->nr_words == 1 && !strcmp(in->words[0], "t") &&
	      in->block == it->node && in->parent == it && in->lineno == 6 &&
	      in->file == f);

	/* An `if` statement holds its branches, and a branch its lines. */
	it = it_at(f, 4);
	check(it->kind == ARBO_IF && it->lineno == 9 && it->nr_items == 3 &&
	      !it->expr && !it->comment &&
	      !it->node && !it->name && it->block == t.root);
	in = it_at(it, 0);
	check(in->kind == ARBO_BRANCH && !strcmp(in->expr, "${A} == 1") &&
	      !in->comment && in->lineno == 9 &&
	      in->parent == it && in->block == t.root && in->nr_items == 1 &&
	      it_at(in, 0)->kind == ARBO_VALUE &&
	      it_at(in, 0)->parent == in && it_at(in, 0)->lineno == 10);
	in = it_at(it, 1);
	check(in->kind == ARBO_BRANCH && !strcmp(in->expr, "!${B}") &&
	      in->lineno == 11 && !in->nr_items && !in->comment);
	in = it_at(it, 2);
	check(in->kind == ARBO_BRANCH && !in->expr &&
	      !in->comment && in->lineno == 12 &&
	      in->nr_items == 1 && it_at(in, 0)->kind == ARBO_COMMENT &&
	      !strcmp(it_at(in, 0)->comment, "!x") &&
	      it_at(in, 0)->lineno == 13);

	check(writes(f,
		     "# head\n"
		     "\n"
		     "a 1 # one\n"
		     "b {\n"
		     "\tc\n"
		     "\t\t| t\n"
		     "}\n"
		     "if ${A} == 1\n"
		     "\td 2\n"
		     "elif !${B}\n"
		     "else\n"
		     "\t#!x\n"
		     "endif\n"));
	/* The text of one item: its lines, without the tabs around it. */
	check(writes(it_at(it_at(f, 3), 0), "c\n\t| t\n"));
	check(writes(it_at(f, 3), "b {\n\tc\n\t\t| t\n}\n"));
	check(writes(it_at(it_at(it_at(f, 4), 0), 0), "d 2\n"));
	check(writes(it_at(f, 0), "# head\n") && writes(it_at(f, 1), "\n"));
	check(writes(it_at(f, 2), "a 1 # one\n"));
	/* A branch is only a part of its `if` statement. */
	check(arbo_write(it_at(it_at(f, 4), 0), &sb) == ARBO_EINVAL &&
	      !sb.len);
	check(sound(&t));
	arbo_release(&t);
	bazo_sbuf_release(&sb);
}

/* Empty lines: a row of them is one line in the text. */
static void blanks(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *f;
	struct arbo_item *it;

	/* The parser makes one item from a row of empty lines. */
	check(!parse(&t, "a 1\n\n\n\nb 2\n", NULL));
	f = file_at(&t, 0);
	check(f->nr_items == 3 && it_at(f, 1)->kind == ARBO_BLANK);
	/* New empty lines after an empty line are a part of its row. */
	check(!add_lines(f, it_at(f, 2), "\n\n", NULL) && f->nr_items == 3);
	/* Before an empty line, a new empty line is an item of its own. */
	check(!add_lines(f, it_at(f, 1), "\nc 3\n", NULL) && f->nr_items == 5);
	check(writes(f, "a 1\n\nc 3\n\nb 2\n") && sound(&t));
	/* A program can add two empty lines in a row: one is written. */
	check(!arbo_add_blank(f, it_at(f, 1), &it) && f->nr_items == 6 &&
	      it->kind == ARBO_BLANK && arbo_next(it)->kind == ARBO_BLANK);
	check(writes(f, "a 1\n\nc 3\n\nb 2\n") && sound(&t));
	/* None is written at the start or at the end. */
	check(!arbo_add_blank(f, arbo_first(f), NULL) &&
	      !arbo_add_blank(f, NULL, NULL) && !arbo_add_blank(f, NULL, NULL));
	check(f->nr_items == 9 && writes(f, "a 1\n\nc 3\n\nb 2\n") &&
	      sound(&t));
	arbo_release(&t);
}

/* The lists of a tree: the loops, and the functions that give one item. */
static void lists(void)
{
	static const char text[] =
		"# head\n"
		"a 1\n"
		"b {\n"
		"  a 2\n"
		"  c 3\n"
		"}\n"
		"a 4\n"
		"if ${A}\n"
		"  b.c 5\n"
		"else\n"
		"endif\n"
		"b {\n"
		"}\n";
	static const char *const w[] = { "w" };
	struct arbo t = ARBO_INIT(t);
	const struct arbo_node *a;
	const struct arbo_node *b;
	const struct arbo_node *bc;
	const struct arbo_node *child;
	struct arbo_item *f;
	struct arbo_item *g;
	struct arbo_item *it;
	struct arbo_item *next;
	struct arbo_item *blk;
	struct arbo_item *cond;
	size_t n;
	int err = 0;

	/* A tree without files. */
	check(!arbo_first_file(&t) && !arbo_last_file(&t));
	n = 0;
	ARBO_FOR_EACH_FILE(f, &t)
		n++;
	check(!n && !f);
	n = 0;
	ARBO_FOR_EACH_CHILD(child, t.root)
		n++;
	check(!n && !child);

	/* The files, in the order they were added. */
	check(!parse(&t, text, NULL));
	f = arbo_first_file(&t);
	check(f && f == arbo_last_file(&t) && !strcmp(f->name, "f"));
	check(!parse_as(&t, "g", "a 6\n", NULL));
	g = arbo_last_file(&t);
	check(arbo_first_file(&t) == f && g != f && !strcmp(g->name, "g"));
	check(!arbo_add_file(&t, "h", &it) && arbo_last_file(&t) == it &&
	      arbo_first_file(&t) == f);
	n = 0;
	ARBO_FOR_EACH_FILE(it, &t)
		check(it == (n == 0 ? f : n == 1 ? g : arbo_last_file(&t)) &&
		      n++ < 3);
	check(n == 3 && !it && t.nr_files == 3);
	check(!arbo_remove(&t, arbo_last_file(&t)) &&
	      arbo_last_file(&t) == g && t.nr_files == 2);

	/* The items in a file: the first, the last and the neighbors. */
	it = arbo_first(f);
	check(it->kind == ARBO_COMMENT && !arbo_prev(it) && f->nr_items == 6);
	it = arbo_next(it);
	check(writes(it, "a 1\n") && arbo_prev(it) == arbo_first(f));
	blk = arbo_next(it);
	check(blk->kind == ARBO_BLOCK && arbo_prev(blk) == it);
	it = arbo_last(f);
	check(it->kind == ARBO_BLOCK && it != blk && !arbo_next(it));
	cond = arbo_prev(it);
	check(cond->kind == ARBO_IF && arbo_next(cond) == it);
	n = 0;
	ARBO_FOR_EACH_ITEM(it, f)
		check(it->parent == f && it_at(f, n++) == it);
	check(n == 6 && !it);
	/* A break keeps the item. */
	ARBO_FOR_EACH_ITEM(it, f)
		if (it->kind == ARBO_IF)
			break;
	check(it == cond);

	/* The loop does not go into the items. */
	check(blk->nr_items == 2 && writes(arbo_first(blk), "a 2\n") &&
	      writes(arbo_last(blk), "c 3\n") &&
	      arbo_next(arbo_first(blk)) == arbo_last(blk) &&
	      !arbo_next(arbo_last(blk)) && !arbo_prev(arbo_first(blk)));
	/* An `if` statement holds its branches. */
	check(cond->nr_items == 2 && arbo_first(cond)->expr &&
	      !arbo_last(cond)->expr &&
	      arbo_next(arbo_first(cond)) == arbo_last(cond));
	/* An item without items. */
	check(!arbo_first(arbo_first(f)) && !arbo_last(arbo_first(f)) &&
	      !arbo_first(arbo_last(cond)) && !arbo_first(arbo_last(f)));

	/* The value lines of a node, in the order of the files and lines. */
	a = arbo_find(t.root, "a");
	b = arbo_find(t.root, "b");
	bc = arbo_find(t.root, "b.c");
	check(a && b && bc && a->nr_values == 3 && bc->nr_values == 2);
	n = 0;
	ARBO_FOR_EACH_VALUE(it, a) {
		check(it->node == a && it->kind == ARBO_VALUE);
		check(writes(it, n == 0 ? "a 1\n" :
				 n == 1 ? "a 4\n" : "a 6\n"));
		check(it->file == (n < 2 ? f : g));
		n++;
	}
	check(n == 3 && !it);
	n = 0;
	ARBO_FOR_EACH_VALUE(it, bc) {
		check(writes(it, n ? "b.c 5\n" : "c 3\n"));
		n++;
	}
	check(n == 2 && !it);
	/* A node without value lines. */
	n = 0;
	ARBO_FOR_EACH_VALUE(it, b)
		n++;
	check(!n && !it && !b->nr_values);

	/* The blocks of a node. */
	n = 0;
	ARBO_FOR_EACH_BLOCK(it, b) {
		check(it->node == b && it->kind == ARBO_BLOCK);
		check(it == (n ? arbo_last(f) : blk));
		n++;
	}
	check(n == 2 && !it && b->nr_blocks == 2);
	n = 0;
	ARBO_FOR_EACH_BLOCK(it, a)
		n++;
	check(!n && !it);

	/* The children of a node, in the order of their first line. */
	n = 0;
	ARBO_FOR_EACH_CHILD(child, t.root) {
		check(child->parent == t.root && child == (n ? b : a));
		n++;
	}
	check(n == 2 && !child && t.root->nr_children == 2);
	n = 0;
	ARBO_FOR_EACH_CHILD(child, b) {
		check(!strcmp(child->name, n ? "c" : "a"));
		n++;
	}
	check(n == 2 && !child);
	n = 0;
	ARBO_FOR_EACH_CHILD(child, a)
		n++;
	check(!n && !child);

	/* Every other step is a macro of bazo list. */
	check(BAZO_LIST_FIRST_ENTRY(&b->blocks, struct arbo_item,
				    node_link) == blk);
	check(BAZO_LIST_LAST_ENTRY(&a->values, struct arbo_item,
				   node_link) == arbo_first(g));
	check(BAZO_LIST_NEXT_ENTRY(f, &t.files, struct arbo_item, link) == g &&
	      !BAZO_LIST_NEXT_ENTRY(g, &t.files, struct arbo_item, link));
	check(BAZO_LIST_FIRST_ENTRY(&t.root->children, struct arbo_node,
				    link) == a);

	/* arbo_next() is the place after an item. */
	it = arbo_first(blk);
	check(!arbo_add_value(blk, arbo_next(it), "x", w, 1, &next) &&
	      arbo_next(it) == next && writes(blk, "b {\n"
						   "\ta 2\n"
						   "\tx w\n"
						   "\tc 3\n"
						   "}\n"));
	it = arbo_last(blk);
	check(!arbo_add_value(blk, arbo_next(it), "y", w, 1, &next) &&
	      arbo_last(blk) == next && arbo_prev(next) == it);

	/* A loop that removes items reads the next item first. */
	for (it = arbo_first(blk); it && !err; it = next) {
		next = arbo_next(it);
		if (strcmp(it->name, "c"))
			err = arbo_remove(&t, it);
	}
	check(!err && blk->nr_items == 1 && writes(blk, "b {\n\tc 3\n}\n"));
	for (it = arbo_first(f); it && !err; it = next) {
		next = arbo_next(it);
		err = arbo_remove(&t, it);
	}
	check(!err && !f->nr_items && !arbo_first(f) && !arbo_last(f) &&
	      writes(f, ""));
	check(a->nr_values == 1 && !arbo_find(t.root, "b") &&
	      same(&t, "a=[6]\n"));
	check(sound(&t));
	arbo_release(&t);
	check(!arbo_first_file(&t) && !arbo_last_file(&t));
}

/* The text that arbo_write() gives has one form. */
static void write(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	/* One space between words, and one tab for each block and branch. */
	check(formats("  a   1\t2  \n\tb\n", "a 1 2\nb\n"));
	check(formats("a {\nb.c {\nd 1\n}\n}\n",
		      "a {\n\tb.c {\n\t\td 1\n\t}\n}\n"));
	check(formats("a{\nif 1\nif 0\nb 1\nelse\nc {\n}\nendif\nendif\n}\n",
		      "a {\n\tif 1\n\t\tif 0\n\t\t\tb 1\n\t\telse\n"
		      "\t\t\tc {\n\t\t\t}\n\t\tendif\n\tendif\n}\n"));

	/* Quotes stay where the file has them. A word gets them when needed. */
	check(formats("a \"b\" c \"\" \"d e\"\n", "a \"b\" c \"\" \"d e\"\n"));
	check(formats("a \"b c\" \"#d\" \"$e\" \"\\${e}\"\n",
		      "a \"b c\" \"#d\" \"$e\" \"\\${e}\"\n"));
	check(formats("a \"x\\\"y\" \"\\\\\" \"\\$\" \"\\#\"\n",
		      "a \"x\\\"y\" \"\\\\\" \"$\" \"#\"\n"));
	check(formats("a -DNAME=\"x y\" a\"\"b\n",
		      "a \"-DNAME=x y\" \"ab\"\n"));
	/* Outside quotes, only a space, a tab, `"` and `${` are special. */
	check(formats("a \"'\" \\' x#y \"#z\" | }x{ it's $ C:\\x\\ \\\\\n",
		      "a \"'\" \\' x#y \"#z\" | }x{ it's $ C:\\x\\ \\\\\n"));
	/* The one word `{` keeps its quotes: `a {` starts a block. */
	check(formats("a \"{\"\nb { x\nc x {\nd {}\n",
		      "a \"{\"\nb { x\nc x {\nd {}\n"));
	/* After a name, `#` is in a word, and it needs no quotes. */
	check(formats("a 1 #c\na 2     # d  \nc #\n",
		      "a 1 #c\na 2 # d\nc #\n"));
	/* Lookups are written as they are. */
	check(formats("a ${X} \"${X}\" a${X}b \"${X} ${Y}\" ${X}${Y} "
		      "\"\"${X}\n",
		      "a ${X} \"${X}\" a${X}b \"${X} ${Y}\" ${X}${Y} "
		      "\"${X}\"\n"));
	check(formats("a \"x\"${X} ${a.b}/\\$\n",
		      "a \"x${X}\" ${a.b}/\\$\n"));
	/* The `.` and the `^` before a name are written as they are. */
	check(formats("a ${.X} ${^X} ${^^a.b} \"${.X}${^Y}\" x${^^^X}y\n",
		      "a ${.X} ${^X} ${^^a.b} \"${.X}${^Y}\" x${^^^X}y\n"));
	check(formats("if ${.A}&&${^B}||\"${^^a.b}\"eq\"x\"\nendif\n",
		      "if ${.A} && ${^B} || \"${^^a.b}\" eq \"x\"\nendif\n"));
	/* After `}`, `^` is a character of the word. */
	check(formats("a ${X}^ ^${X}\n", "a ${X}^ ^${X}\n"));
	/* `$` before a lookup, and `{` after one, are text. */
	check(formats("a $${X} ${X}{ \"$${X}{\" \"\\${X}\"${X}\n",
		      "a $${X} ${X}{ \"$${X}{\" \"\\${X}${X}\"\n"));

	/* Comments keep their text. The spaces at the end go away. */
	check(formats("#x\n# x\n#\n#   \n#  two\n#\ty\n",
		      "#x\n# x\n#\n#\n#  two\n#\ty\n"));
	check(formats("b {\n  # e\n}\nif 1\n#a\nelse\n\t#  d \nendif\n",
		      "b {\n\t# e\n}\nif 1\n\t#a\nelse\n\t#  d\nendif\n"));
	/* A new text of a comment is written after one space. */
	check(!parse(&t, "#x\n#\t\n", NULL));
	check(!arbo_set_comment(it_at(file_at(&t, 0), 0), "y") &&
	      !arbo_set_comment(it_at(file_at(&t, 0), 1), "z"));
	check(writes(file_at(&t, 0), "# y\n# z\n"));
	arbo_release(&t);

	/* At most one empty line, and none at a start or at an end. */
	check(formats("\n\na 1\n\n\n\nb {\n\n c 1\n\n\n d 2\n\n}\n\n",
		      "a 1\n\nb {\n\tc 1\n\n\td 2\n}\n"));
	check(formats("if 1\n\n a 1\n\nelse\n\n\n b 1\n\nendif\n",
		      "if 1\n\ta 1\nelse\n\tb 1\nendif\n"));
	check(formats("\n \n\t\n", "") && formats("", ""));
	check(formats("a {\n\n}\nif 1\n\nendif\n", "a {\n}\nif 1\nendif\n"));

	/* Text lines are one tab deeper than their value line. */
	check(formats("t\n|x\n|  y \n|\n", "t\n\t| x\n\t|  y \n\t|\n"));
	check(formats("a {\nt\n| x\n}\n", "a {\n\tt\n\t\t| x\n}\n"));
	check(formats("t\n|\n", "t\n\t|\n"));

	/* An expression has one space around `&&`, `||` and a comparison. */
	check(formats("if(${A})&&!  ${B}||1<2\nendif\n",
		      "if (${A}) && !${B} || 1 < 2\nendif\n"));
	check(formats("if \"a\"eq\"b\"||${X}>=0x10&&-1!=${a.b}\n"
		      "elif ! ! ( ${A} )\nendif\n",
		      "if \"a\" eq \"b\" || ${X} >= 0x10 && -1 != ${a.b}\n"
		      "elif !!(${A})\nendif\n"));
	check(formats("if\t\"a b\"\tne\t\"a\\\"\\$b\"\nendif\n",
		      "if \"a b\" ne \"a\\\"\\$b\"\nendif\n"));

	/* A name is written as it is. */
	check(formats("a.b.c_d 1\nx {\n}\nif.y 3\n_0.1 2\n",
		      "a.b.c_d 1\nx {\n}\nif.y 3\n_0.1 2\n"));

	/* The line ends are LF, and the last line has one. */
	check(formats("a 1\r\nb {\r\n}\r\n", "a 1\nb {\n}\n"));
	check(formats("\xEF\xBB\xBF" "a 1", "a 1\n"));

	/* A word with a line end or a tab is written with an escape. */
	check(formats("a 1\r", "a \"1\\r\"\n"));
	check(formats("a \"x\\ty\" b\"\\n\"c \"x\ty\"\n",
		      "a \"x\\ty\" \"b\\nc\" \"x\\ty\"\n"));
	/* Outside quotes, `\n` is the two characters. */
	check(formats("a b\\nc \\t\n", "a b\\nc \\t\n"));
	/* One word with a newline is written as text lines. */
	check(formats("a \"b\\nc\"\n", "a\n\t| b\n\t| c\n"));
	check(formats("a \"\\n\"\n", "a\n\t|\n\t|\n"));
	/* A text line cannot end with a CR, so the word gets quotes. */
	check(formats("a\n| x\r\r\n", "a \"x\\r\"\n"));
	check(formats("a\n| x\r\r\n| y\n", "a \"x\\r\\ny\"\n"));
	check(formats("a\n| x\ry\n", "a\n\t| x\ry\n"));

	/* The text is added at the end of the buffer. */
	check(!parse(&t, "a 1\n", NULL) && !bazo_sbuf_addstr(&sb, "old:"));
	check(!arbo_write(file_at(&t, 0), &sb) && !strcmp(sb.buf, "old:a 1\n"));
	arbo_release(&t);

	/* A string in quotes, for an expression. */
	bazo_sbuf_setlen(&sb, 0);
	check(!arbo_quote("", &sb) && !strcmp(sb.buf, "\"\""));
	check(!arbo_quote("a \"b\" $c ${d} \\ \n\t\r'#{}$", &sb));
	check(!strcmp(sb.buf,
		      "\"\"\"a \\\"b\\\" $c \\${d} \\\\ \\n\\t\\r'#{}$\""));
	bazo_sbuf_release(&sb);
}

/* Is `want` the first value of the node at `path`, after an evaluation? */
static int gives(const struct arbo *t, const struct var *user,
		 const char *path, const char *want)
{
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)user, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t i;
	size_t j;
	int ok;

	ok = !arbo_eval(arbo_find(t->root, path), &ctx, &vals);
	for (i = 0; ok && i < vals.nr; i++) {
		for (j = 0; j < vals.v[i].words.nr; j++)
			check(!bazo_sbuf_addf(&sb, "[%s]",
					      vals.v[i].words.v[j]));
		check(!bazo_sbuf_addch(&sb, '\n'));
	}
	ok = ok && !strcmp(sb.buf, want);
	if (!ok)
		printf("# the values are:\n%s# end of the values\n", sb.buf);
	arbo_values_release(&vals);
	bazo_sbuf_release(&sb);
	return ok;
}

/* A program makes a file from nothing. */
static void build(void)
{
	static const char *const version[] = { "1.10" };
	static const char *const summary[] = { "A small text editor" };
	static const char *const sources[] = { "main.c", "buffer.c" };
	static const char *const win[] = { "console_win.c" };
	static const char *const user32[] = { "user32" };
	static const char *const posix[] = { "console_posix.c" };
	static const char *const gnu[] = { "-D_GNU_SOURCE" };
	static const char *const odd[] = {
		"${x}", "a b", "", "#c", "it's", "a#b", "{", "x\ty", "$", "\\",
		"}", "a\"b", "C:\\x", "$}"
	};
	static const char *const brace[] = { "{" };
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(os_lookup, "linux", &msg);
	struct arbo out = ARBO_INIT(out);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct arbo_item *file = NULL;
	struct arbo_item *block = NULL;
	struct arbo_item *branch = NULL;
	struct arbo_item *inner = NULL;
	struct arbo_item *it = NULL;
	size_t i;

	check(!arbo_add_file(&t, "example.arbo", &file));
	check(file && file->kind == ARBO_FILE && t.nr_files == 1 &&
	      file_at(&t, 0) == file && t.root != &arbo_empty &&
	      file->block == t.root && !file->nr_items);
	check(!arbo_add_comment(file, NULL, "The text editor of the project.",
				&it));
	check(it && it->kind == ARBO_COMMENT && it->parent == file &&
	      !it->lineno);
	check(!arbo_add_block(file, NULL, "program.edit", &block));
	check(block && block->node == arbo_find(t.root, "program.edit"));
	check(!arbo_add_value(block, NULL, "version", version, 1, NULL));
	check(!arbo_add_value(block, NULL, "summary", summary, 1, NULL));
	/* A word with a lookup is added as text. */
	check(!add_lines(block, NULL, "package edit-${version}.tar.gz\n",
			 &msg));
	check(!arbo_add_value(block, NULL, "sources", sources, 2, &it));
	check(it && it->nr_words == 2 && !strcmp(it->words[1], "buffer.c") &&
	      !it->words[2] && it->block == block->node &&
	      it->node == arbo_find(t.root, "program.edit.sources"));
	check(!arbo_add_if(block, NULL, "${os}  eq\"windows\"", &branch));
	check(branch && branch->kind == ARBO_BRANCH &&
	      branch->parent->kind == ARBO_IF &&
	      branch->parent->parent == block &&
	      !strcmp(branch->expr, "${os} eq \"windows\""));
	check(!arbo_add_value(branch, NULL, "sources", win, 1, NULL));
	check(!arbo_add_value(branch, NULL, "libs", user32, 1, NULL));
	check(!arbo_add_else(branch, &branch));
	check(branch && branch->kind == ARBO_BRANCH && !branch->expr);
	check(!arbo_add_value(branch, NULL, "sources", posix, 1, NULL));
	check(!arbo_add_if(branch, NULL, "${os} eq \"linux\"", &inner));
	check(!arbo_add_value(inner, NULL, "flags", gnu, 1, NULL));
	check(!arbo_add_text(block, NULL, "help", "Edits text files.\n"
			     "Press F1 for the list of keys.", &it));
	check(it && it->is_text && it->nr_words == 1);
	check(writes(file, example) && sound(&t));

	/* The tree is evaluated as the tree of a parsed file. */
	check(gives(&t, os_linux, "program.edit.sources",
		    "[main.c][buffer.c]\n[console_posix.c]\n"));
	check(gives(&t, os_windows, "program.edit.sources",
		    "[main.c][buffer.c]\n[console_win.c]\n"));
	check(gives(&t, os_linux, "program.edit.flags", "[-D_GNU_SOURCE]\n"));
	check(gives(&t, os_windows, "program.edit.flags", ""));
	check(!arbo_eval_tree(&t, &ctx, &out) && sound(&out));
	check(arbo_find(out.root, "program.edit.flags") &&
	      !arbo_find(out.root, "program.edit.libs"));
	it = arbo_first(block_at(arbo_find(out.root, "program.edit"), 0));
	check(writes(arbo_next(arbo_next(it)), "package edit-1.10.tar.gz\n"));
	arbo_release(&out);

	/* A word is plain text: arbo writes its quotes and escapes. */
	check(!arbo_add_value(file, NULL, "odd", odd, 14, &it));
	for (i = 0; it && i < 14; i++)
		check(!strcmp(it->words[i], odd[i]));
	/* Quotes are for a space, a tab, `"`, `${` and an empty word. */
	check(writes(it, "odd \"\\${x}\" \"a b\" \"\" #c it's a#b { "
		     "\"x\\ty\" $ \\ } \"a\\\"b\" C:\\x $}\n"));
	check(gives(&t, NULL, "odd",
		    "[${x}][a b][][#c][it's][a#b][{][x\ty][$][\\][}][a\"b]"
		    "[C:\\x][$}]\n"));
	/* The one word `{` gets quotes: `name {` is the start of a block. */
	check(!arbo_add_value(file, NULL, "brace", brace, 1, &it));
	check(writes(it, "brace \"{\"\n"));
	check(gives(&t, NULL, "brace", "[{]\n"));
	/* A value without words, and text of one line. */
	check(!arbo_add_value(file, NULL, "none", NULL, 0, &it));
	check(it && it->words && !it->nr_words && writes(it, "none\n"));
	check(!arbo_add_text(file, NULL, "one", "a \"b\" ${c} # d", &it));
	check(writes(it, "one\n\t| a \"b\" ${c} # d\n"));
	check(gives(&t, NULL, "one", "[a \"b\" ${c} # d]\n"));
	check(!arbo_add_text(file, NULL, "one", "", &it));
	check(writes(it, "one\n\t|\n") && sound(&t));

	/* A name is written as in a file: levels with dots between them. */
	check(!arbo_add_value(file, NULL, "file.0.flags", gnu, 1, &it));
	check(it && !strcmp(it->name, "file.0.flags") &&
	      it->node == arbo_child(arbo_child(arbo_child(t.root, "file"),
						"0"), "flags"));
	check(!arbo_add_block(file, NULL, "a.if", &it));
	check(it && !strcmp(it->name, "a.if"));
	check(!arbo_add_value(file, NULL, "else.x", NULL, 0, &it));
	check(it && !strcmp(it->name, "else.x") && sound(&t));
	check(arbo_add_value(file, NULL, "", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "a b", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "a..b", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "a.", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, ".a", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "${a}", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "a ", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_block(file, NULL, "a{", &it) == ARBO_EINVAL);
	check(arbo_add_text(file, NULL, "a#", "x", &it) == ARBO_EINVAL);
	/* A level has no quotes and no `-`. */
	check(arbo_add_value(file, NULL, "\"a\"", NULL, 0, &it) ==
	      ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "a.\"b\"", NULL, 0, &it) ==
	      ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "a-b", NULL, 0, &it) == ARBO_EINVAL);
	/* A line with only a keyword as its name is not a value line. */
	check(arbo_add_value(file, NULL, "if", NULL, 0, &it) == ARBO_EINVAL);
	check(arbo_add_value(file, NULL, "else", gnu, 1, &it) == ARBO_EINVAL);
	check(arbo_add_block(file, NULL, "endif", &it) == ARBO_EINVAL);
	check(arbo_add_block(file, NULL, "elif", &it) == ARBO_EINVAL);
	check(arbo_add_text(file, NULL, "elseif", "x", &it) == ARBO_EINVAL);
	check(arbo_add_text(file, NULL, "elsif", "x", &it) == ARBO_EINVAL);
	check(!arbo_add_value(file, NULL, "If", NULL, 0, &it) && it &&
	      !strcmp(it->name, "If") && sound(&t));
	/* A name that only starts as a keyword is a name. */
	check(!arbo_add_value(file, NULL, "ifx", NULL, 0, &it) && it &&
	      !strcmp(it->name, "ifx"));
	check(!arbo_add_value(file, NULL, "i", NULL, 0, NULL) &&
	      !arbo_add_value(file, NULL, "els", NULL, 0, NULL) &&
	      !arbo_add_value(file, NULL, "elses", NULL, 0, NULL) &&
	      !arbo_add_block(file, NULL, "endif_", NULL) &&
	      !arbo_add_text(file, NULL, "elif2", "x", NULL) && sound(&t));

	/* Only a file, a block and a branch hold lines. */
	it = it_at(file, 0);
	check(arbo_add_value(it, NULL, "a", NULL, 0, NULL) == ARBO_EINVAL);
	check(arbo_add_block(branch->parent, NULL, "a", NULL) == ARBO_EINVAL);
	check(arbo_add_blank(it_at(block, 0), NULL, NULL) == ARBO_EINVAL);
	check(arbo_add_comment(NULL, NULL, "x", NULL) == ARBO_EINVAL);
	check(arbo_add_if(it, NULL, "1", NULL) == ARBO_EINVAL);
	/* The item before the new one is in the same place. */
	check(arbo_add_value(file, it_at(block, 0), "a", NULL, 0, NULL) ==
	      ARBO_EINVAL);
	check(arbo_add_if(block, it_at(file, 0), "1", NULL) == ARBO_EINVAL);
	check(arbo_add_comment(file, branch, "x", NULL) == ARBO_EINVAL);

	/* An expression is written as after `if` in a file. */
	check(arbo_add_if(file, NULL, "", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, "linux", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, "${a} ==", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, "${a} # c", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, "${a}) ", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, "1\nx 1", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, "\"a\nb\" eq \"\"", &it) == ARBO_EINVAL);
	check(arbo_add_elif(branch, "\"a\nb\" eq \"\"", &it) == ARBO_EINVAL);
	check(arbo_add_if(file, NULL, NULL, &it) == ARBO_EINVAL);
	check(arbo_add_elif(branch, "1 <", &it) == ARBO_EINVAL);
	check(arbo_add_elif(branch, NULL, &it) == ARBO_EINVAL);
	check(arbo_add_elif(block, "1", &it) == ARBO_EINVAL);
	check(arbo_add_elif(NULL, "1", &it) == ARBO_EINVAL);
	check(arbo_add_else(file, &it) == ARBO_EINVAL);
	/* Only one `else`, and `elif` goes before it. */
	check(arbo_add_else(branch, &it) == ARBO_EINVAL);
	check(arbo_add_else(branch->parent, &it) == ARBO_EINVAL);
	/* `else` has no expression. */
	check(arbo_set_expr(branch, "1") == ARBO_EINVAL);
	check(!arbo_add_elif(branch, " ${os}eq\"mac\" ", &it));
	check(it && pos_of(it) == 1 && pos_of(branch) == 2 &&
	      !strcmp(it->expr, "${os} eq \"mac\"") &&
	      it->parent == branch->parent);
	check(!arbo_add_elif(branch->parent, "0", &it) && it &&
	      pos_of(it) == 2);
	check(writes(branch->parent,
		     "if ${os} eq \"windows\"\n"
		     "\tsources console_win.c\n"
		     "\tlibs user32\n"
		     "elif ${os} eq \"mac\"\n"
		     "elif 0\n"
		     "else\n"
		     "\tsources console_posix.c\n"
		     "\tif ${os} eq \"linux\"\n"
		     "\t\tflags -D_GNU_SOURCE\n"
		     "\tendif\n"
		     "endif\n"));
	check(arbo_add_comment(file, NULL, "a\nb", &it) == ARBO_EINVAL);
	check(sound(&t));

	/* A line that a program added has no number. */
	check(!add_lines(inner, NULL, "bad ${NOPE}\n", &msg));
	check(arbo_eval(arbo_find(t.root, "program.edit.bad"), &ctx, &vals) ==
	      ARBO_EDATA);
	check(said(&msg, "example.arbo: unknown name 'NOPE'") && !vals.nr);
	arbo_values_release(&vals);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/* A program changes a file that it has parsed. */
static void edit(void)
{
	static const char text[] =
		"# settings\n"
		"name old\n"
		"list {\n"
		"\titem a\n"
		"\titem c\n"
		"}\n"
		"if ${A}\n"
		"\tflag 1\n"
		"endif\n"
		"note\n"
		"\t| x\n";
	static const char *const two[] = { "new", "two words" };
	static const char *const b[] = { "b" };
	static const char *const lines[] = { "l1\nl2" };
	struct arbo t = ARBO_INIT(t);
	struct arbo other = ARBO_INIT(other);
	struct arbo_item *file;
	struct arbo_item *list;
	struct arbo_item *stmt;
	struct arbo_item *note;
	struct arbo_item *it = NULL;
	struct arbo_item *br = NULL;
	const struct arbo_node *n;

	check(!parse(&t, text, NULL) && !parse(&other, "x 1\n", NULL));
	file = file_at(&t, 0);
	list = it_at(file, 2);
	stmt = it_at(file, 3);
	note = it_at(file, 4);

	/* The words of a value line. */
	check(!arbo_set_words(it_at(file, 1), two, 2));
	check(writes(it_at(file, 1), "name new \"two words\"\n"));
	check(it_at(file, 1)->nr_words == 2 && it_at(file, 1)->lineno == 2);
	check(!arbo_set_words(it_at(file, 1), NULL, 0));
	check(writes(it_at(file, 1), "name\n") && !it_at(file, 1)->nr_words);
	/* The words can be the words of the line. */
	check(!arbo_set_words(it_at(file, 1), two, 2));
	check(!arbo_set_words(it_at(file, 1), it_at(file, 1)->words, 1));
	check(writes(it_at(file, 1), "name new\n"));
	/* Text lines stay text lines while the value has one word. */
	check(!arbo_set_words(note, lines, 1) && note->is_text);
	check(writes(note, "note\n\t| l1\n\t| l2\n"));
	check(!arbo_set_words(note, b, 1) && writes(note, "note\n\t| b\n"));
	check(!arbo_set_words(note, two, 2) && !note->is_text);
	check(writes(note, "note new \"two words\"\n"));
	check(!arbo_set_words(note, b, 1) && writes(note, "note b\n"));
	check(arbo_set_words(list, b, 1) == ARBO_EINVAL);
	check(arbo_set_words(file, b, 1) == ARBO_EINVAL);
	check(arbo_set_words(NULL, b, 1) == ARBO_EINVAL);

	/* The expression of a branch. */
	check(gives(&t, vars, "flag", "[1]\n"));
	check(!arbo_set_expr(it_at(stmt, 0), " ${B}||!${A} "));
	check(!strcmp(it_at(stmt, 0)->expr, "${B} || !${A}") &&
	      it_at(stmt, 0)->lineno == 7);
	check(gives(&t, vars, "flag", "") && sound(&t));
	check(writes(stmt, "if ${B} || !${A}\n\tflag 1\nendif\n"));
	check(arbo_set_expr(it_at(stmt, 0), "${A} &&") == ARBO_EINVAL);
	check(arbo_set_expr(it_at(stmt, 0), "\"a\nb\" eq \"\"") == ARBO_EINVAL);
	check(arbo_set_expr(it_at(stmt, 0), NULL) == ARBO_EINVAL);
	check(arbo_set_expr(stmt, "1") == ARBO_EINVAL);
	check(arbo_set_expr(list, "1") == ARBO_EINVAL);
	check(arbo_set_expr(NULL, "1") == ARBO_EINVAL);
	check(!strcmp(it_at(stmt, 0)->expr, "${B} || !${A}"));
	check(!arbo_set_expr(it_at(stmt, 0), "${A}"));

	/* A new line between two lines of the same node. */
	check(!arbo_add_value(list, it_at(list, 1), "item", b, 1, &it));
	n = arbo_find(t.root, "list.item");
	check(n && n->nr_values == 3 && value_at(n, 1) == it && it &&
	      pos_of(it) == 1 && !it->lineno && sound(&t));
	check(same(&t, "name=[new]\nlist.item=[a]\nlist.item=[b]\n"
		   "list.item=[c]\nflag=[1]\nnote=[b]\n"));

	/* The text of a comment line. */
	check(!arbo_set_comment(it_at(file, 0), "new settings"));
	check(!strcmp(it_at(file, 0)->comment, "new settings") &&
	      it_at(file, 0)->lineno == 1);
	check(!arbo_set_comment(it_at(file, 0), "  again  ") &&
	      writes(it_at(file, 0), "#   again\n"));
	/* A file cannot keep spaces or a CR at the end of a line. */
	check(!strcmp(it_at(file, 0)->comment, "  again") &&
	      !arbo_set_comment(it_at(file, 0), "cr \t\r") &&
	      !strcmp(it_at(file, 0)->comment, "cr"));
	check(!arbo_set_comment(it_at(file, 0), "") &&
	      writes(it_at(file, 0), "#\n"));
	check(!arbo_set_comment(it_at(file, 0), "new settings") && sound(&t));
	check(writes(file,
		     "# new settings\n"
		     "name new\n"
		     "list {\n"
		     "\titem a\n"
		     "\titem b\n"
		     "\titem c\n"
		     "}\n"
		     "if ${A}\n"
		     "\tflag 1\n"
		     "endif\n"
		     "note b\n"));
	/* Only a comment line has a comment, and it always has its text. */
	check(arbo_set_comment(it_at(file, 0), NULL) == ARBO_EINVAL);
	check(arbo_set_comment(it_at(file, 0), "a\nb") == ARBO_EINVAL);
	check(arbo_set_comment(it, "x") == ARBO_EINVAL);
	check(arbo_set_comment(list, "x") == ARBO_EINVAL);
	check(arbo_set_comment(stmt, "x") == ARBO_EINVAL);
	check(arbo_set_comment(it_at(stmt, 0), "x") == ARBO_EINVAL);
	check(arbo_set_comment(file, "x") == ARBO_EINVAL);
	check(arbo_set_comment(NULL, "x") == ARBO_EINVAL);
	check(!strcmp(it_at(file, 0)->comment, "new settings") &&
	      !it->comment && !list->comment && !stmt->comment);
	check(!arbo_add_blank(file, list, &it) && it && pos_of(it) == 2);
	check(arbo_set_comment(it, "x") == ARBO_EINVAL);

	/* More branches for an `if` of the file. */
	check(!arbo_add_elif(stmt, "${B}", &br));
	check(!arbo_add_value(br, NULL, "flag", b, 1, NULL));
	check(!arbo_add_else(br, &br));
	check(!arbo_add_block(br, NULL, "list", &it));
	check(!arbo_add_comment(it, NULL, "empty", NULL) && sound(&t));
	check(writes(stmt,
		     "if ${A}\n"
		     "\tflag 1\n"
		     "elif ${B}\n"
		     "\tflag b\n"
		     "else\n"
		     "\tlist {\n"
		     "\t\t# empty\n"
		     "\t}\n"
		     "endif\n"));
	n = arbo_find(t.root, "list");
	check(n && n->nr_blocks == 2 && block_at(n, 0) == list &&
	      block_at(n, 1) == it);

	/* Remove lines. A node goes away with its last line. */
	check(arbo_remove(&t, it_at(stmt, 0)) == ARBO_EINVAL);
	check(arbo_remove(&t, NULL) == ARBO_EINVAL);
	check(arbo_remove(&other, it_at(file, 1)) == ARBO_EINVAL);
	check(arbo_remove(&other, file) == ARBO_EINVAL);
	check(!arbo_remove(&t, it_at(stmt, 1)) && stmt->nr_items == 2);
	check(!arbo_remove(&t, it_at(file, 1)) && !arbo_find(t.root, "name"));
	check(!arbo_remove(&t, it) && n->nr_blocks == 1 && sound(&t));
	check(!arbo_remove(&t, it_at(stmt, 1)) && stmt->nr_items == 1);
	check(!arbo_remove(&t, stmt) && !arbo_find(t.root, "flag"));
	check(!arbo_remove(&t, list) && !arbo_find(t.root, "list") &&
	      !arbo_find(t.root, "list.item") && sound(&t));
	check(writes(file, "# new settings\n\nnote b\n"));
	check(!arbo_remove(&t, it_at(file, 0)) &&
	      !arbo_remove(&t, it_at(file, 0)));
	check(writes(file, "note b\n") && t.root->nr_children == 1);
	check(!arbo_remove(&t, file) && !t.nr_files && t.root == &arbo_empty &&
	      bazo_list_empty(&t.files));
	check(sound(&t) && sound(&other));
	arbo_release(&t);
	arbo_release(&other);
}

/* The lines of a node and its children stay in the order of the files. */
static void order(void)
{
	static const char *const w[] = { "0", "1.5", "9" };
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *f;
	struct arbo_item *g;
	struct arbo_item *it = NULL;
	struct arbo_item *blk = NULL;
	const struct arbo_node *x;

	check(!parse(&t, "x 1\na.b 1\nx 2\nc 1\n", NULL));
	f = file_at(&t, 0);
	x = arbo_find(t.root, "x");
	check(same(&t, "x=[1]\nx=[2]\na.b=[1]\nc=[1]\n"));

	/* A line before the first line of the other children. */
	check(!arbo_add_value(f, it_at(f, 0), "c", w, 1, &it));
	check(same(&t, "c=[0]\nc=[1]\nx=[1]\nx=[2]\na.b=[1]\n") && sound(&t));
	/* A node stays at its address. */
	check(arbo_find(t.root, "x") == x && child_at(t.root, 1) == x);
	/* A line between two lines of its node. */
	check(!arbo_add_value(f, it_at(f, 3), "x", w + 1, 1, NULL));
	check(same(&t, "c=[0]\nc=[1]\nx=[1]\nx=[1.5]\nx=[2]\na.b=[1]\n") &&
	      sound(&t));
	/* The first line of a node goes away: the node moves back. */
	check(!arbo_remove(&t, it));
	check(same(&t, "x=[1]\nx=[1.5]\nx=[2]\na.b=[1]\nc=[1]\n") &&
	      sound(&t) && arbo_find(t.root, "x") == x);
	/* A new node with levels, in a block at the start. */
	check(!arbo_add_block(f, it_at(f, 0), "a", &blk));
	check(!arbo_add_value(blk, NULL, "d.e", w, 1, &it));
	check(same(&t, "a.d.e=[0]\na.b=[1]\nx=[1]\nx=[1.5]\nx=[2]\nc=[1]\n") &&
	      sound(&t));
	check(!arbo_add_value(blk, it, "b", w + 2, 1, NULL));
	check(same(&t, "a.b=[9]\na.b=[1]\na.d.e=[0]\nx=[1]\nx=[1.5]\nx=[2]\n"
		   "c=[1]\n") && sound(&t));
	/* The block goes away with its lines. `a` still has a line. */
	check(!arbo_remove(&t, blk) && !arbo_find(t.root, "a.d"));
	check(same(&t, "x=[1]\nx=[1.5]\nx=[2]\na.b=[1]\nc=[1]\n") && sound(&t));

	/* Lines in branches are in the order of the file too. */
	check(!add_lines(f, it_at(f, 1),
			 "if ${A}\n x 1.1\n c 0\nelse\n x 1.2\nendif\n", NULL));
	check(same(&t, "x=[1]\nx=[1.1]\nx=[1.2]\nx=[1.5]\nx=[2]\nc=[0]\n"
		   "c=[1]\na.b=[1]\n") && sound(&t));
	it = it_at(it_at(f, 1), 0);
	check(!arbo_add_value(it, it_at(it, 0), "x", w, 1, NULL));
	check(arbo_find(t.root, "x") == x && x->nr_values == 6 &&
	      !strcmp(value_at(x, 1)->words[0], "0") && sound(&t));

	/* A second file: its lines are after the lines of the first one. */
	check(!parse_as(&t, "g", "x 3\nnew 1\na.b 2\n", NULL));
	g = file_at(&t, 1);
	check(!arbo_add_value(f, NULL, "x", w + 2, 1, NULL));
	check(!arbo_add_value(f, NULL, "last", w, 1, NULL));
	check(x->nr_values == 8 && !strcmp(value_at(x, 6)->words[0], "9") &&
	      value_at(x, 7)->file == g && sound(&t));
	check(child_at(t.root, 3) == arbo_find(t.root, "last") &&
	      child_at(t.root, 4) == arbo_find(t.root, "new"));
	/* Without the first file, only the lines of the second one are left. */
	check(!arbo_remove(&t, f) && t.nr_files == 1 && file_at(&t, 0) == g);
	check(same(&t, "x=[3]\nnew=[1]\na.b=[2]\n") && sound(&t));
	check(!arbo_add_file(&t, "h", &it) && !arbo_remove(&t, g));
	check(same(&t, "") && t.nr_files == 1 && t.root != &arbo_empty &&
	      !t.root->nr_children && sound(&t));
	check(!arbo_remove(&t, it) && t.root == &arbo_empty && !t.nr_files);
	arbo_release(&t);
}

/* An item moves to another place, and its lines keep their nodes. */
/* The item in `top`, at any depth, that has the text `text`, or NULL. */
static struct arbo_item *item_of(const struct arbo_item *top,
				 const char *text)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_item *found = NULL;
	struct arbo_item *it;

	ARBO_FOR_EACH_ITEM(it, top) {
		bazo_sbuf_setlen(&sb, 0);
		/* A branch has no text of its own. */
		if (it->kind != ARBO_BRANCH && !arbo_write(it, &sb) &&
		    !strcmp(sb.buf, text))
			found = it;
		else
			found = item_of(it, text);
		if (found)
			break;
	}
	bazo_sbuf_release(&sb);
	return found;
}

/*
 * Does the text give the nodes `want` after the lines `add` are added
 * before the item with the text `at`? With `up`, they are added before
 * the item that is `up` levels above it.
 */
static int places(const char *text, const char *at, int up, const char *add,
		  const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *it;
	int ok;

	ok = !parse(&t, text, NULL);
	it = ok ? item_of(file_at(&t, 0), at) : NULL;
	for (; it && up; up--)
		it = it->parent;
	ok = it && !add_lines(it->parent, it, add, NULL) && same(&t, want) &&
	     sound(&t);
	arbo_release(&t);
	return ok;
}

/*
 * A new line gets its place among the lines of its node, and a new node
 * among the children of its parent. Three searches look for the place:
 * back from the new line, forth from it, and back from the last line of
 * the node. In each case here, another one of them finds the place first.
 */
static void search(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *f;
	struct arbo_item *it;

	/* Lines: the search back from the new line finds the place. */
	check(places("x 1\nx 2\no 1\no 2\nx 3\nx 4\nx 5\n", "o 1\n", 0,
		     "x n\n",
		     "x=[1]\nx=[2]\nx=[n]\nx=[3]\nx=[4]\nx=[5]\n"
		     "o=[1]\no=[2]\n"));
	/* It goes into the items before the new line. */
	check(places("x 1\nif ${A}\n x 2\nendif\no 1\no 2\no 3\no 4\n"
		     "x 3\nx 4\nx 5\nx 6\nx 7\nx 8\n", "o 1\n", 0, "x n\n",
		     "x=[1]\nx=[2]\nx=[n]\nx=[3]\nx=[4]\nx=[5]\nx=[6]\n"
		     "x=[7]\nx=[8]\no=[1]\no=[2]\no=[3]\no=[4]\n"));
	/* It goes out of the item of the new line. */
	check(places("x 1\nif ${A}\n o 0\nendif\no 1\no 2\no 3\no 4\n"
		     "x 3\nx 4\nx 5\nx 6\nx 7\nx 8\n", "o 0\n", 0, "x n\n",
		     "x=[1]\nx=[n]\nx=[3]\nx=[4]\nx=[5]\nx=[6]\nx=[7]\n"
		     "x=[8]\no=[0]\no=[1]\no=[2]\no=[3]\no=[4]\n"));
	/* Lines: the search forth finds it, in an item after the new line. */
	check(places("x 1\no 1\no 2\no 3\no 4\nif ${A}\n x 2\nendif\n"
		     "x 3\nx 4\nx 5\nx 6\nx 7\nx 8\n", "x 2\n", 2, "x n\n",
		     "x=[1]\nx=[n]\nx=[2]\nx=[3]\nx=[4]\nx=[5]\nx=[6]\n"
		     "x=[7]\nx=[8]\no=[1]\no=[2]\no=[3]\no=[4]\n"));
	/* Lines: the search back from the last line of the node finds it. */
	check(places("x 1\no 1\no 2\no 3\no 4\no 5\no 6\no 7\no 8\nx 2\n"
		     "x 3\n", "o 5\n", 0, "x n\n",
		     "x=[1]\nx=[n]\nx=[2]\nx=[3]\no=[1]\no=[2]\no=[3]\n"
		     "o=[4]\no=[5]\no=[6]\no=[7]\no=[8]\n"));
	/* A block of the node is not one of its value lines. */
	check(places("a 1\na {\n}\no 1\na 2\na 3\na 4\n", "o 1\n", 0, "a 9\n",
		     "a=[1]\na=[9]\na=[2]\na=[3]\na=[4]\no=[1]\n"));
	check(!parse(&t, "a {\n}\na 1\no 1\na {\n}\na {\n}\na {\n}\n", NULL));
	f = file_at(&t, 0);
	check(!arbo_add_block(f, item_of(f, "o 1\n"), "a", &it));
	check(block_at(arbo_find(t.root, "a"), 1) == it && sound(&t));
	arbo_release(&t);
	/* Lines that move together: the second one has no place yet. */
	check(!parse(&t, "x 1\nif ${A}\n x 2\n x 3\nendif\no 1\nx 4\nx 5\n"
		     "x 6\n", NULL));
	f = file_at(&t, 0);
	check(!arbo_move(it_at(f, 1), f, item_of(f, "x 5\n")));
	check(same(&t, "x=[1]\nx=[4]\nx=[2]\nx=[3]\nx=[5]\nx=[6]\no=[1]\n") &&
	      sound(&t));
	arbo_release(&t);

	/* Nodes: the search back from the new line finds the place. */
	check(places("c1 1\nc2 1\nc3 1\nc1 2\nc1 3\nc1 4\nc4 1\nc5 1\nc6 1\n"
		     "c7 1\n", "c1 2\n", 0, "n 1\n",
		     "c1=[1]\nc1=[2]\nc1=[3]\nc1=[4]\nc2=[1]\nc3=[1]\nn=[1]\n"
		     "c4=[1]\nc5=[1]\nc6=[1]\nc7=[1]\n"));
	/* Nodes: the search forth finds it. */
	check(places("c1 1\nc2 1\nc1 2\nc3 1\nc4 1\nc5 1\nc6 1\n", "c3 1\n", 0,
		     "n 1\n",
		     "c1=[1]\nc1=[2]\nc2=[1]\nn=[1]\nc3=[1]\nc4=[1]\nc5=[1]\n"
		     "c6=[1]\n"));
	/* Only the first line of a node is its place. */
	check(places("c1 1\nc2 1\nc3 1\nc1 2\nc4 1\nc5 1\nc6 1\n", "c4 1\n", 0,
		     "n 1\n",
		     "c1=[1]\nc1=[2]\nc2=[1]\nc3=[1]\nn=[1]\nc4=[1]\nc5=[1]\n"
		     "c6=[1]\n"));
	check(places("c1 1\nc2 1\nc3 1\nc2 2\nc1 2\nc4 1\nc5 1\nc6 1\n",
		     "c1 2\n", 0, "n 1\n",
		     "c1=[1]\nc1=[2]\nc2=[1]\nc2=[2]\nc3=[1]\nn=[1]\nc4=[1]\n"
		     "c5=[1]\nc6=[1]\n"));
	/* The same in a block, with names that have more levels. */
	check(places("a {\n c1.p 1\n c2 1\n c1.q 2\n c3.r.s 1\n c4 1\n c5 1\n"
		     " c6 1\n}\n", "c3.r.s 1\n", 0, "n.m 1\n",
		     "a.c1.p=[1]\na.c1.q=[2]\na.c2=[1]\na.n.m=[1]\n"
		     "a.c3.r.s=[1]\na.c4=[1]\na.c5=[1]\na.c6=[1]\n"));
	/* Nodes: the search back from the last node finds it. */
	check(places("c1 1\nc1 2\nc1 3\nc1 4\nc1 5\nc1 6\nc1 7\nc1 8\nc2 1\n"
		     "c3 1\n", "c1 5\n", 0, "n 1\n",
		     "c1=[1]\nc1=[2]\nc1=[3]\nc1=[4]\nc1=[5]\nc1=[6]\nc1=[7]\n"
		     "c1=[8]\nn=[1]\nc2=[1]\nc3=[1]\n"));

	/* The place of a node is its first line, a block or a line under it. */
	check(parses("a {\n}\nb 1\na 2\n", "a=[2]\nb=[1]\n"));
	check(parses("a.x 1\nb 1\na 2\n", "a=[2]\na.x=[1]\nb=[1]\n"));
	check(parses("a {\n x 1\n}\nb 1\na.x 2\n",
		     "a.x=[1]\na.x=[2]\nb=[1]\n"));
	/* Without its first line, the node is after the next node. */
	check(!parse(&t, "a 1\nb 1\na {\n c 1\n}\n", NULL));
	f = file_at(&t, 0);
	check(same(&t, "a=[1]\na.c=[1]\nb=[1]\n"));
	check(!arbo_remove(&t, it_at(f, 0)) && same(&t, "b=[1]\na.c=[1]\n") &&
	      sound(&t));
	arbo_release(&t);
}

/*
 * Each item has a key that grows along its list. Many new items at one
 * place leave no key free there: then the items around it get new keys.
 */
static void keys(void)
{
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf want = BAZO_SBUF_INIT;
	struct bazo_sbuf num = BAZO_SBUF_INIT;
	const struct arbo_node *x;
	struct arbo_item *f;
	struct arbo_item *at;
	const char *word;
	size_t n;
	int i;

	check(!parse(&t, "x a\nx z\n", NULL));
	f = file_at(&t, 0);
	x = arbo_find(t.root, "x");

	/* Before one line: each new line is after the new lines before it. */
	at = arbo_last(f);
	check(!bazo_sbuf_addstr(&want, "x=[a]\n"));
	for (i = 0; i < 300; i++) {
		bazo_sbuf_setlen(&num, 0);
		check(!bazo_sbuf_addf(&num, "%d", i) &&
		      !bazo_sbuf_addf(&want, "x=[%d]\n", i));
		word = num.buf;
		check(!arbo_add_value(f, at, "x", &word, 1, NULL));
	}
	check(!bazo_sbuf_addstr(&want, "x=[z]\n"));
	check(same(&t, want.buf) && x->nr_values == 302 && sound(&t));

	/* After one line: each new line is before the new lines before it. */
	for (i = 0; i < 300; i++) {
		bazo_sbuf_setlen(&num, 0);
		check(!bazo_sbuf_addf(&num, "r%d", i));
		word = num.buf;
		check(!arbo_add_value(f, arbo_next(arbo_first(f)), "x", &word,
				      1, NULL));
	}
	check(x->nr_values == 602 && sound(&t) &&
	      !strcmp(value_at(x, 1)->words[0], "r299") &&
	      !strcmp(value_at(x, 300)->words[0], "r0") &&
	      !strcmp(value_at(x, 301)->words[0], "0"));

	/* At many places, and at one place again after lines went away. */
	for (i = 0; i < 300; i++) {
		n = (size_t)i * 7919 % f->nr_items;
		check(!arbo_add_value(f, it_at(f, n), "y", NULL, 0, NULL));
	}
	check(f->nr_items == 902 && sound(&t));
	for (i = 0; i < 400; i++)
		check(!arbo_remove(&t, it_at(f, (size_t)i + 1)));
	at = it_at(f, 250);
	for (i = 0; i < 200; i++)
		check(!arbo_add_value(f, at, "y", NULL, 0, NULL));
	check(f->nr_items == 702 && sound(&t));
	arbo_release(&t);

	/*
	 * The ends of the key range. A program gets there only with 2^31
	 * lines at one end of a list, so the test sets the keys.
	 */
	check(!parse(&t, "x 1\nx 2\nx 3\n", NULL));
	f = file_at(&t, 0);
	it_at(f, 0)->key = 0;
	it_at(f, 1)->key = 1;
	it_at(f, 2)->key = 2;
	for (i = 0; i < 100; i++)
		check(!arbo_add_value(f, arbo_first(f), "y", NULL, 0, NULL));
	check(sound(&t));
	for (i = 0; i < 100; i++)
		check(!arbo_add_value(f, it_at(f, 101), "y", NULL, 0, NULL));
	check(f->nr_items == 203 && sound(&t));
	arbo_last(f)->key = UINT64_MAX - 1;
	for (i = 0; i < 100; i++)
		check(!arbo_add_value(f, NULL, "y", NULL, 0, NULL));
	check(sound(&t));
	for (i = 0; i < 100; i++)
		check(!arbo_add_value(f, arbo_last(f), "y", NULL, 0, NULL));
	x = arbo_find(t.root, "x");
	check(f->nr_items == 403 && sound(&t) && x->nr_values == 3 &&
	      !strcmp(value_at(x, 0)->words[0], "1") &&
	      !strcmp(value_at(x, 1)->words[0], "2") &&
	      !strcmp(value_at(x, 2)->words[0], "3"));
	arbo_release(&t);
	bazo_sbuf_release(&want);
	bazo_sbuf_release(&num);
}

static void move(void)
{
	static const char text[] =
		"# top\n"
		"x 1\n"
		"a {\n"
		"\tb 1\n"
		"\tif ${A}\n"
		"\t\tb 2\n"
		"\tendif\n"
		"}\n"
		"x 2\n"
		"if ${B}\n"
		"\tx 3\n"
		"else\n"
		"\tx 4\n"
		"endif\n";
	struct arbo t = ARBO_INIT(t);
	struct arbo other = ARBO_INIT(other);
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct bazo_sbuf deep = BAZO_SBUF_INIT;
	struct arbo_item *f;
	struct arbo_item *g;
	struct arbo_item *blk;
	struct arbo_item *stmt;
	struct arbo_item *in;
	struct arbo_item *line;
	struct arbo_item *br = NULL;
	struct arbo_item *blk2 = NULL;
	const struct arbo_node *x;
	const struct arbo_node *b;
	int i;

	check(!parse(&t, text, NULL) && !parse_as(&t, "g", "x 5\n", NULL));
	check(!parse(&other, "x 1\n", NULL));
	f = file_at(&t, 0);
	g = file_at(&t, 1);
	blk = it_at(f, 2);
	stmt = it_at(f, 4);
	in = it_at(blk, 1);
	x = arbo_find(t.root, "x");
	b = arbo_find(t.root, "a.b");

	/* A line goes under a new condition. */
	line = it_at(f, 1);
	check(!arbo_add_if(f, line, "${A} == 1", &br));
	check(!arbo_move(line, br, NULL) && line->parent == br && sound(&t));
	check(writes(it_at(f, 1), "if ${A} == 1\n\tx 1\nendif\n"));
	check(line->lineno == 2 && value_at(x, 0) == line && f->nr_items == 5);
	check(gives(&t, vars, "x", "[1]\n[2]\n[4]\n[5]\n"));

	/* Into a branch, before one of its lines: the values change places. */
	line = it_at(f, 3);
	check(!arbo_move(line, it_at(stmt, 1), it_at(it_at(stmt, 1), 0)));
	check(same(&t, "x=[1]\nx=[3]\nx=[2]\nx=[4]\nx=[5]\na.b=[1]\n"
		   "a.b=[2]\n") && sound(&t));
	check(arbo_find(t.root, "x") == x && value_at(x, 2) == line &&
	      !pos_of(line) && line->parent == it_at(stmt, 1));
	/* Out of a branch, to the start of the file. */
	line = it_at(it_at(stmt, 0), 0);
	check(!arbo_move(line, f, it_at(f, 0)) && !it_at(stmt, 0)->nr_items);
	check(same(&t, "x=[3]\nx=[1]\nx=[2]\nx=[4]\nx=[5]\na.b=[1]\n"
		   "a.b=[2]\n") && sound(&t));
	/* To another place in the same list. */
	check(!arbo_move(it_at(f, 1), f, line) && it_at(f, 1) == line &&
	      it_at(f, 0)->kind == ARBO_COMMENT && sound(&t));
	show(&t, &was);
	/* An item that is at the place already. */
	check(!arbo_move(line, f, line) && !arbo_move(line, f, it_at(f, 2)) &&
	      !arbo_move(stmt, f, NULL) && unchanged(&t, &was));
	check(writes(f,
		     "# top\n"
		     "x 3\n"
		     "if ${A} == 1\n"
		     "\tx 1\n"
		     "endif\n"
		     "a {\n"
		     "\tb 1\n"
		     "\tif ${A}\n"
		     "\t\tb 2\n"
		     "\tendif\n"
		     "}\n"
		     "if ${B}\n"
		     "else\n"
		     "\tx 2\n"
		     "\tx 4\n"
		     "endif\n"));

	/* In a block: the names start from the node of the block. */
	line = it_at(blk, 0);
	check(!arbo_move(line, it_at(in, 0), NULL) && blk->nr_items == 1);
	check(same(&t, "x=[3]\nx=[1]\nx=[2]\nx=[4]\nx=[5]\na.b=[2]\n"
		   "a.b=[1]\n") && sound(&t));
	/* An `if` statement moves with its lines, also to another file. */
	check(!arbo_add_block(g, NULL, "a", &blk2));
	check(!arbo_move(in, blk2, NULL) && !blk->nr_items && sound(&t));
	check(in->file == g && !in->lineno && it_at(in, 0)->file == g &&
	      !it_at(in, 0)->lineno && line->file == g && !line->lineno &&
	      line->block == blk2->node && in->parent == blk2);
	check(arbo_find(t.root, "a.b") == b && b->nr_values == 2 &&
	      value_at(b, 1) == line);
	check(writes(g, "x 5\na {\n\tif ${A}\n\t\tb 2\n\t\tb 1\n\tendif\n"
		     "}\n") && writes(blk, "a {\n}\n"));
	line = it_at(g, 0);
	check(!arbo_move(line, f, it_at(f, 0)) && line->file == f &&
	      !line->lineno && it_at(f, 1)->lineno == 1 && sound(&t));
	check(same(&t, "x=[5]\nx=[3]\nx=[1]\nx=[2]\nx=[4]\na.b=[2]\n"
		   "a.b=[1]\n"));

	/* What cannot move, and where an item cannot go. */
	bazo_sbuf_setlen(&was, 0);
	show(&t, &was);
	check(arbo_move(f, g, NULL) == ARBO_EINVAL);
	check(arbo_move(it_at(stmt, 1), f, NULL) == ARBO_EINVAL);
	check(arbo_move(NULL, f, NULL) == ARBO_EINVAL);
	check(arbo_move(line, NULL, NULL) == ARBO_EINVAL);
	check(arbo_move(line, it_at(f, 1), NULL) == ARBO_EINVAL);
	check(arbo_move(line, stmt, NULL) == ARBO_EINVAL);
	check(arbo_move(line, f, it_at(it_at(stmt, 1), 0)) == ARBO_EINVAL);
	check(arbo_move(line, g, it_at(f, 1)) == ARBO_EINVAL);
	/* Into itself. */
	check(arbo_move(stmt, it_at(stmt, 0), NULL) == ARBO_EINVAL);
	check(arbo_move(blk2, it_at(in, 0), NULL) == ARBO_EINVAL);
	/* Into a block and out of a block: the names would change. */
	check(arbo_move(line, blk, NULL) == ARBO_EINVAL);
	check(arbo_move(line, it_at(in, 0), NULL) == ARBO_EINVAL);
	check(arbo_move(in, f, NULL) == ARBO_EINVAL);
	check(arbo_move(it_at(it_at(in, 0), 0), g, NULL) == ARBO_EINVAL);
	check(arbo_move(blk2, blk, NULL) == ARBO_EINVAL);
	/* Into another tree. */
	check(arbo_move(line, file_at(&other, 0), NULL) == ARBO_EINVAL);
	check(unchanged(&t, &was) && sound(&other));
	/* Another block of the same node is the same place for the names. */
	check(!arbo_move(in, blk, NULL) && in->file == f && sound(&t));
	check(writes(blk, "a {\n\tif ${A}\n\t\tb 2\n\t\tb 1\n\tendif\n}\n"));
	arbo_release(&t);

	/* The limit of 64 `if` statements holds after a move too. */
	check(!bazo_sbuf_addstr(&deep, "x 1\nif 1\nendif\n"));
	for (i = 0; i < 63; i++)
		check(!bazo_sbuf_addstr(&deep, "if 1\n"));
	for (i = 0; i < 63; i++)
		check(!bazo_sbuf_addstr(&deep, "endif\n"));
	check(!parse(&t, deep.buf, NULL));
	f = file_at(&t, 0);
	for (br = it_at(f, 2); br->nr_items; br = it_at(br, 0))
		;
	check(br->kind == ARBO_BRANCH);
	/* 63 around the branch and one more is 64. */
	check(!arbo_move(it_at(f, 1), br, NULL) && sound(&t));
	check(!add_lines(f, NULL, "if 1\nif 1\nendif\nendif\n", NULL));
	check(arbo_move(it_at(f, 2), br, NULL) == ARBO_EINVAL);
	check(!arbo_move(it_at(f, 0), it_at(it_at(br, 0), 0), NULL) &&
	      f->nr_items == 2 && sound(&t));
	arbo_release(&t);
	arbo_release(&other);
	bazo_sbuf_release(&was);
	bazo_sbuf_release(&deep);
}

/* Lines of text become items at a place of a tree. */
static void fragments(void)
{
	static const char frag[] =
		"x 1 # c\r\n"
		"# note\n"
		"\n"
		"if ${A}\n"
		" y ${B} \"a b\"\n"
		"else\n"
		" p {\n"
		" }\n"
		"endif\n"
		"t\n"
		"| text";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct bazo_sbuf deep = BAZO_SBUF_INIT;
	struct arbo_item *f;
	struct arbo_item *blk;
	struct arbo_item *it;
	int i;

	check(!parse(&t, "a {\n b 1\n b 2\n}\nif 1\nelse\nendif\n", NULL));
	f = file_at(&t, 0);
	blk = it_at(f, 0);
	check(!add_lines(blk, it_at(blk, 1), frag, &msg));
	check(said(&msg, "") && sound(&t));
	check(writes(f,
		     "a {\n"
		     "\tb 1\n"
		     "\tx 1 # c\n"
		     "\t# note\n"
		     "\n"
		     "\tif ${A}\n"
		     "\t\ty ${B} \"a b\"\n"
		     "\telse\n"
		     "\t\tp {\n"
		     "\t\t}\n"
		     "\tendif\n"
		     "\tt\n"
		     "\t\t| text\n"
		     "\tb 2\n"
		     "}\n"
		     "if 1\n"
		     "else\n"
		     "endif\n"));
	/* The names are under the block, and the lines have no number. */
	it = it_at(blk, 1);
	check(blk->nr_items == 7 && it->node == arbo_find(t.root, "a.x") &&
	      !it->lineno && it->block == blk->node && it->file == f);
	check(arbo_find(t.root, "a.p") && arbo_find(t.root, "a.y") &&
	      !it_at(blk, 4)->lineno && !it_at(it_at(blk, 4), 0)->lineno &&
	      it_at(blk, 6)->lineno == 3);
	/* At the end of a branch, and in a file. */
	it = it_at(it_at(f, 1), 1);
	check(!add_lines(it, NULL, "c 1\n", &msg) &&
	      !add_lines(it, NULL, "c 2", &msg) &&
	      !add_lines(f, it_at(f, 0), "# top\n", &msg));
	check(writes(it_at(f, 2), "if 1\nelse\n\tc 1\n\tc 2\nendif\n") &&
	      it_at(f, 0)->kind == ARBO_COMMENT && sound(&t));
	/* No text is no line. */
	show(&t, &was);
	check(!arbo_parse_items(f, NULL, NULL, 0, NULL, &msg) &&
	      !add_lines(f, it_at(f, 0), "", &msg) &&
	      unchanged(&t, &was));

	/* An error leaves the tree as it was. */
	check(add_lines(blk, it_at(blk, 2), "n.m 1\nq {\n r \"x\n}\n",
			&msg) == ARBO_EDATA);
	check(said(&msg, "f:3: '\"' without the closing '\"'") &&
	      unchanged(&t, &was));
	bazo_sbuf_setlen(&msg, 0);
	/* A block and an `if` that start in the text also end in it. */
	check(add_lines(blk, NULL, "q {\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:1: '{' without '}'") && unchanged(&t, &was));
	bazo_sbuf_setlen(&msg, 0);
	check(add_lines(blk, NULL, "u 1\nif 1\nu 2\n", &msg) ==
	      ARBO_EDATA);
	check(said(&msg, "f:2: 'if' without 'endif'") && unchanged(&t, &was));
	bazo_sbuf_setlen(&msg, 0);
	/* The text cannot end the block or the `if` that it is in. */
	check(add_lines(blk, NULL, "u 1\n}\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:2: '}' without a block") && unchanged(&t, &was));
	bazo_sbuf_setlen(&msg, 0);
	check(add_lines(it, NULL, "elif 1\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:1: 'elif' without 'if'"));
	bazo_sbuf_setlen(&msg, 0);
	check(add_lines(it, NULL, "endif\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:1: 'endif' without 'if'") && unchanged(&t, &was));
	bazo_sbuf_setlen(&msg, 0);
	/* A text line needs its value line in the same text. */
	check(add_lines(f, NULL, "| x\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:1: a text line follows only a value line without "
		   "words, or another text line") && unchanged(&t, &was));
	check(add_lines(f, NULL, "x \"y\n", NULL) == ARBO_EDATA);

	/* The place. */
	check(add_lines(it_at(f, 2), NULL, "x 1\n", NULL) ==
	      ARBO_EINVAL);
	check(add_lines(it_at(blk, 0), NULL, "x 1\n", NULL) ==
	      ARBO_EINVAL);
	check(add_lines(f, it_at(blk, 0), "x 1\n", NULL) ==
	      ARBO_EINVAL);
	check(add_lines(NULL, NULL, "x 1\n", NULL) == ARBO_EINVAL);
	check(unchanged(&t, &was));
	arbo_release(&t);

	/* The limit of 64 `if` statements holds at every place. */
	for (i = 0; i < 64; i++)
		check(!bazo_sbuf_addstr(&deep, "if 1\n"));
	for (i = 0; i < 64; i++)
		check(!bazo_sbuf_addstr(&deep, "endif\n"));
	check(!parse(&t, deep.buf, NULL));
	for (it = file_at(&t, 0); it->nr_items; it = it_at(it, 0))
		;
	check(it->kind == ARBO_BRANCH);
	bazo_sbuf_setlen(&msg, 0);
	check(add_lines(it, NULL, "x 1\nif 1\nendif\n", &msg) ==
	      ARBO_EDATA);
	check(said(&msg, "f:2: more than 64 'if' statements inside each "
		   "other"));
	check(arbo_add_if(it, NULL, "1", NULL) == ARBO_EINVAL);
	check(!add_lines(it, NULL, "x 1\n", NULL) && !pos_of(it));
	check(!arbo_add_if(it->parent->parent, NULL, "1", NULL) && sound(&t));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&was);
	bazo_sbuf_release(&deep);
}

/*
 * Does arbo_simplify() of the whole text give `want`? The result means
 * the same as the text, with the values of vars.
 */
static int simplifies(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out1 = ARBO_INIT(out1);
	struct arbo out2 = ARBO_INIT(out2);
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, NULL) && !arbo_eval_tree(&t, &ctx, &out1);
	if (ok) {
		arbo_simplify(file_at(&t, 0));
		ok = writes(file_at(&t, 0), want) && sound(&t) &&
		     !arbo_eval_tree(&t, &ctx, &out2);
	}
	dump(out1.root, &a);
	dump(out2.root, &b);
	ok = ok && !strcmp(a.buf, b.buf);
	/* A second call finds nothing. */
	if (ok)
		arbo_simplify(file_at(&t, 0));
	ok = ok && writes(file_at(&t, 0), want);
	arbo_release(&t);
	arbo_release(&out1);
	arbo_release(&out2);
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
	return ok;
}

static void simplify(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *f;

	/* Two `if` statements in a row with the same expression. */
	check(simplifies("if ${A}\n a 1\nendif\nif ${A}\n b 1\nendif\n",
			 "if ${A}\n\ta 1\n\tb 1\nendif\n"));
	check(simplifies("if ${A}\n a 1\nendif\nif ${A}\n a 2\nendif\n"
			 "if ${A}\n a 3\nendif\nb 1\nif ${A}\n a 4\nendif\n",
			 "if ${A}\n\ta 1\n\ta 2\n\ta 3\nendif\nb 1\n"
			 "if ${A}\n\ta 4\nendif\n"));
	/* The expressions are the same when their written text is. */
	check(simplifies("if ${A}==1&&!${B}\n a 1\nendif\n"
			 "if  ${A} == 1  &&  ! ${B}\n a 2\nendif\n",
			 "if ${A} == 1 && !${B}\n\ta 1\n\ta 2\nendif\n"));
	/* An `if` statement in a branch with the same expression. */
	check(simplifies("if ${A}\n if ${A}\n  a 1\n endif\n b 1\nendif\n",
			 "if ${A}\n\ta 1\n\tb 1\nendif\n"));
	check(simplifies("if ${A}\n x 0\n if ${A}\n  if ${A}\n   a 1\n  endif\n"
			 " endif\n x 2\nendif\n",
			 "if ${A}\n\tx 0\n\ta 1\n\tx 2\nendif\n"));
	check(simplifies("if ${A}\n if ${A}\n endif\nendif\n",
			 "if ${A}\nendif\n"));
	/* Also in a branch further out, and in an `elif` branch. */
	check(simplifies("if ${A}\n if ${X} == 16\n  if ${A}\n   x 1\n  endif\n"
			 " else\n  if ${X} == 16\n   x 2\n  endif\n endif\n"
			 "endif\n",
			 "if ${A}\n\tif ${X} == 16\n\t\tx 1\n\telse\n"
			 "\t\tif ${X} == 16\n\t\t\tx 2\n\t\tendif\n\tendif\n"
			 "endif\n"));
	check(simplifies("if ${B}\nelif ${A}\n if ${A}\n  x 1\n endif\nendif\n",
			 "if ${B}\nelif ${A}\n\tx 1\nendif\n"));
	/* An `if` statement with more branches stays in its branch. */
	check(simplifies("if ${A}\n if ${A}\n  x 1\n else\n  x 2\n endif\n"
			 "endif\n",
			 "if ${A}\n\tif ${A}\n\t\tx 1\n\telse\n\t\tx 2\n"
			 "\tendif\nendif\n"));
	/* A block between the two stops it: a lookup can depend on a block. */
	check(simplifies("if ${A}\n p {\n  if ${A}\n   x 1\n  endif\n }\n"
			 "endif\n",
			 "if ${A}\n\tp {\n\t\tif ${A}\n\t\t\tx 1\n\t\tendif\n"
			 "\t}\nendif\n"));

	/* Two blocks in a row with the same name. */
	check(simplifies("a {\n x 1\n}\na {\n y 1\n}\na.b {\n}\na {\n}\n",
			 "a {\n\tx 1\n\ty 1\n}\na.b {\n}\na {\n}\n"));
	check(simplifies("p {\n a.b {\n }\n a.b {\n  c 1\n }\n}\na.b {\n}\n",
			 "p {\n\ta.b {\n\t\tc 1\n\t}\n}\na.b {\n}\n"));

	/* Statements with the same branches. The lines of a node move. */
	check(simplifies("if ${A}\n a 1\nelif ${B}\n a 2\nelse\n a 3\nendif\n"
			 "if ${A}\n a 4\nelif ${B}\n a 5\nelse\n a 6\nendif\n",
			 "if ${A}\n\ta 1\n\ta 4\nelif ${B}\n\ta 2\n\ta 5\n"
			 "else\n\ta 3\n\ta 6\nendif\n"));
	check(!parse(&t, "if ${B}\n a 1\n b.c 1\nelse\n a 2\nendif\n"
		     "if ${B}\n b {\n  c 2\n }\nelse\n d 1\n a 3\nendif\na 4\n",
		     NULL));
	check(same(&t, "a=[1]\na=[2]\na=[3]\na=[4]\nb.c=[1]\nb.c=[2]\n"
		   "d=[1]\n"));
	arbo_simplify(file_at(&t, 0));
	check(sound(&t));
	check(same(&t, "a=[1]\na=[2]\na=[3]\na=[4]\nb.c=[1]\nb.c=[2]\n"
		   "d=[1]\n"));
	check(writes(file_at(&t, 0),
		     "if ${B}\n\ta 1\n\tb.c 1\n\tb {\n\t\tc 2\n\t}\nelse\n"
		     "\ta 2\n\td 1\n\ta 3\nendif\na 4\n"));
	arbo_release(&t);
	check(!parse(&t, "if ${A}\n a 1\nelse\n a 2\nendif\n"
		     "if ${A}\n a 3\nelse\n a 4\nendif\n", NULL));
	arbo_simplify(file_at(&t, 0));
	check(sound(&t));
	check(same(&t, "a=[1]\na=[3]\na=[2]\na=[4]\n"));
	arbo_release(&t);
	/* Statements with different numbers of branches stay. */
	check(simplifies("if ${A}\n a 1\nendif\n"
			 "if ${A}\n a 2\nelse\n a 3\nendif\n",
			 "if ${A}\n\ta 1\nendif\n"
			 "if ${A}\n\ta 2\nelse\n\ta 3\nendif\n"));
	check(simplifies("if ${A}\n a 1\nelse\n a 2\nendif\n"
			 "if ${A}\n a 3\nendif\n",
			 "if ${A}\n\ta 1\nelse\n\ta 2\nendif\n"
			 "if ${A}\n\ta 3\nendif\n"));
	/* Other expressions, or other branches: nothing changes. */
	check(simplifies("if ${A}\n a 1\nendif\nif ${B}\n a 2\nendif\n"
			 "if ${A}\n a 3\nelse\n a 4\nendif\n",
			 "if ${A}\n\ta 1\nendif\nif ${B}\n\ta 2\nendif\n"
			 "if ${A}\n\ta 3\nelse\n\ta 4\nendif\n"));
	check(simplifies("if ${A}\n a 1\nelif ${B}\n a 2\nendif\n"
			 "if ${A}\n a 3\nelif ${X}\n a 4\nendif\n",
			 "if ${A}\n\ta 1\nelif ${B}\n\ta 2\nendif\n"
			 "if ${A}\n\ta 3\nelif ${X}\n\ta 4\nendif\n"));

	/* A line between the two stops it, also a comment or an empty line. */
	check(simplifies("if ${A}\n a 1\nendif\n\nif ${A}\n a 2\nendif\n# c\n"
			 "if ${A}\n a 3\nendif\nx\nif ${A}\n a 4\nendif\n",
			 "if ${A}\n\ta 1\nendif\n\nif ${A}\n\ta 2\nendif\n# c\n"
			 "if ${A}\n\ta 3\nendif\nx\nif ${A}\n\ta 4\nendif\n"));
	check(simplifies("a {\n}\n\na {\n}\n# c\na {\n}\n",
			 "a {\n}\n\na {\n}\n# c\na {\n}\n"));
	/* The comment lines in the items stay, in their order. */
	check(simplifies("if ${A}\n # one\n a 1\nendif\n"
			 "if ${A}\n # two\n\n a 2\nendif\n",
			 "if ${A}\n\t# one\n\ta 1\n\t# two\n\n\ta 2\nendif\n"));
	check(simplifies("a {\n b 1\n}\na {\n # z\n}\n",
			 "a {\n\tb 1\n\t# z\n}\n"));
	check(simplifies("if ${A}\n if ${A}\n  # why\n  a 1\n endif\nendif\n",
			 "if ${A}\n\t# why\n\ta 1\nendif\n"));

	/* One change makes the next one possible. */
	check(simplifies("if ${A}\n a {\n  x 1\n }\nendif\n"
			 "if ${A}\n if ${A}\n  a {\n   y 1\n  }\n endif\n"
			 "endif\n",
			 "if ${A}\n\ta {\n\t\tx 1\n\t\ty 1\n\t}\nendif\n"));
	check(simplifies("a {\n if ${A}\n  x 1\n endif\n}\n"
			 "a {\n if ${A}\n  x 2\n endif\n}\n",
			 "a {\n\tif ${A}\n\t\tx 1\n\t\tx 2\n\tendif\n}\n"));

	/* Only the items in the argument change. */
	check(!parse(&t, "a {\n if ${A}\n  x 1\n endif\n if ${A}\n  x 2\n"
		     " endif\n}\na {\n}\nif ${A}\n if ${A}\n  y 1\n endif\n"
		     "endif\n", NULL));
	f = file_at(&t, 0);
	arbo_simplify(it_at(f, 0));
	check(f->nr_items == 3 && sound(&t));
	check(writes(it_at(f, 0), "a {\n\tif ${A}\n\t\tx 1\n\t\tx 2\n\tendif\n"
		     "}\n"));
	arbo_simplify(it_at(it_at(it_at(it_at(f, 0), 0), 0), 0));
	arbo_simplify(it_at(f, 1));
	check(f->nr_items == 3);
	/* The branches around the argument count. */
	arbo_simplify(it_at(it_at(f, 2), 0));
	check(sound(&t));
	check(writes(it_at(f, 2), "if ${A}\n\ty 1\nendif\n"));
	arbo_simplify(f);
	check(f->nr_items == 2 && sound(&t));
	arbo_release(&t);
}

/* Each allocation of a parse fails once. The tree stays as it was. */
static void nomem_parse(void)
{
	static const char before[] = "old.a=[1]\nold.b=?\n";
	static const char text[] =
		"# a comment\n"
		"\n"
		"a.b {\n"
		"  # open\n"
		"  src x.c \"y z\" ${A}/${X} # c\n"
		"  help\n"
		"  | line one\n"
		"  | line two\n"
		"  if ${A} && (${X} == 16 || !${B})\n"
		"    #c\n"
		"    old.a 2\n"
		"    c.d.e {\n"
		"    }\n"
		"  elif ${T} eq \"linux\"\n"
		"    f 3\n"
		"  else\n"
		"    g 4\n"
		"  endif\n"
		"}\n";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	int err;
	int n;

	/* The first file of a tree. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = parse(&t, "old.a 1\nold.b ${A}\n", &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && same(&t, "") &&
		      !t.nr_files && t.root == &arbo_empty &&
		      bazo_list_empty(&t.files));
	}
	check(n > 5 && n < 1000 && same(&t, before));

	/* A file for a tree that has nodes. */
	show(&t, &was);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = parse(&t, text, &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && unchanged(&t, &was) &&
		      t.nr_files == 1);
	}
	check(n > 30 && n < 1000 && sound(&t));
	check(same(&t,
		   "old.a=[1]\nold.b=?\n"
		   "a.b.src=?\na.b.help=[line one\nline two]\n"
		   "a.b.old.a=[2]\na.b.c.d.e\na.b.f=[3]\na.b.g=[4]\n"));

	/* The message of a syntax error needs memory too. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = parse(&t, "h {\n i 1\n j \"x\n}\n", &msg);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && !arbo_find(t.root, "h"));
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA && msg.len &&
	      !arbo_find(t.root, "h") && t.nr_files == 2);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&was);
}

/* Each allocation of an evaluation fails once. The result does not change. */
static void nomem_eval(void)
{
	static const char text[] =
		"old 1\n"
		"if ${A} && ${X} == 16\n"
		"  a.b {\n"
		"    src x.c ${C} \"${C} ${T}\" -I${T}\n"
		"    if ${T} eq \"linux\"\n"
		"      src y.c\n"
		"    endif\n"
		"  }\n"
		"  one ${T}\n"
		"endif\n";
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	static const char search[] =
		"dir /usr\n"
		"flags -I${dir}/include -O2\n"
		"program {\n"
		"\tif ${.on}\n"
		"\t\tflags ${^flags} \"${dir} x\"\n"
		"\tendif\n"
		"\trun cc ${flags}\n"
		"}\n"
		"on 1\n";
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	struct bazo_svec found = BAZO_SVEC_INIT;
	const struct arbo_item *line = NULL;
	const struct arbo_node *src;
	int err;
	int n;

	check(!parse(&t, text, &msg));
	src = arbo_find(t.root, "a.b.src");

	check(!arbo_eval(arbo_find(t.root, "old"), &ctx, &vals));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval(src, &ctx, &vals);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && vals.nr == 1);
	}
	check(n > 10 && n < 1000 && vals.nr == 3 && vals.v[1].words.nr == 5 &&
	      !strcmp(vals.v[1].words.v[3], "x y linux"));
	arbo_values_release(&vals);

	check(!bazo_svec_push(&words, "old"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_one(arbo_find(t.root, "one"), &ctx,
				    &words, &line);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && words.nr == 1 && !line);
	}
	check(n > 3 && n < 1000 && words.nr == 2 && line &&
	      !strcmp(words.v[1], "linux"));

	/* The message of an error needs memory too. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_one(src, &ctx, &words, &line);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && words.nr == 2);
	}
	check(n > 10 && n < 1000 && err == ARBO_EDATA && words.nr == 2);
	check(said(&msg, "f:6: second value of 'a.b.src'; the first one is at "
		   "f:4"));
	bazo_sbuf_setlen(&msg, 0);

	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_lookup(&ctx, NULL, "C", ARBO_TEXT, &words);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && words.nr == 2);
	}
	check(n > 1 && n < 1000 && words.nr == 4);
	bazo_svec_release(&words);

	/* An empty buffer has no room, so the path needs memory. */
	test_fail_alloc(1);
	check(arbo_path(src, &path) == ARBO_ENOMEM);
	test_fail_alloc(0);
	check(!path.len && !arbo_path(src, &path) &&
	      !strcmp(path.buf, "a.b.src"));
	bazo_sbuf_release(&path);

	/* The whole tree, into a tree that has a node. */
	check(!parse(&out, "keep 1\n", &msg));
	show(&out, &was);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &ctx, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && out.nr_files == 1 &&
		      unchanged(&out, &was));
	}
	check(n > 20 && n < 1000 && sound(&out));
	check(same(&out,
		   "keep=[1]\nold=[1]\n"
		   "a.b.src=[x.c][x][y][x y linux][-Ilinux]\na.b.src=[y.c]\n"
		   "one=[linux]\n"));
	/* Into a tree without files. */
	arbo_release(&out);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &ctx, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && same(&out, "") &&
		      !out.nr_files && out.root == &arbo_empty &&
		      bazo_list_empty(&out.files));
	}
	check(n > 20 && n < 1000 && out.nr_files == 1 &&
	      writes(file_at(&out, 0),
		     "old 1\na.b {\n\tsrc x.c x y \"x y linux\" -Ilinux\n"
		     "\tsrc y.c\n}\none linux\n"));

	/* An error whose message cannot be written. */
	arbo_release(&t);
	arbo_release(&out);
	check(!parse(&t, "x ${NOPE}\n", &msg));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &ctx, &out);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && same(&out, "") && !out.nr_files);
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA);
	check(said(&msg, "f:1: unknown name 'NOPE'") && same(&out, "") &&
	      out.root == &arbo_empty);

	/* The search in the tree, without a lookup function. */
	arbo_release(&t);
	bazo_sbuf_setlen(&msg, 0);
	check(!parse(&t, search, &msg));
	check(!bazo_svec_push(&found, "old"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_one(arbo_find(t.root, "program.run"), &none,
				    &found, NULL);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && found.nr == 1);
	}
	check(n > 10 && n < 1000 && found.nr == 5 &&
	      !strcmp(found.v[1], "cc") &&
	      !strcmp(found.v[2], "-I/usr/include") &&
	      !strcmp(found.v[3], "-O2") && !strcmp(found.v[4], "/usr x"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_lookup(&none, arbo_find(t.root, "program"),
				  "^flags", ARBO_TEXT, &found);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && found.nr == 5);
	}
	check(n > 3 && n < 1000 && found.nr == 7 &&
	      !strcmp(found.v[5], "-I/usr/include") &&
	      !strcmp(found.v[6], "-O2"));
	bazo_svec_release(&found);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &none, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && same(&out, "") &&
		      !out.nr_files);
	}
	check(n > 20 && n < 1000 && sound(&out));
	check(same(&out,
		   "dir=[/usr]\n"
		   "flags=[-I/usr/include][-O2]\n"
		   "program.flags=[-I/usr/include][-O2][/usr x]\n"
		   "program.run=[cc][-I/usr/include][-O2][/usr x]\n"
		   "on=[1]\n"));
	/* A loop whose message cannot be written. */
	arbo_release(&t);
	arbo_release(&out);
	check(!parse(&t, "p {\n\tx ${y}\n\ty ${^p.x}\n}\n", &msg));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &none, &out);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && same(&out, "") && !out.nr_files);
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA);
	check(said(&msg, "f:2: loop: y -> p.x -> y") && same(&out, ""));

	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&was);
}

/* Long rows of items are joined in one pass. */
static void simplify_rows(void)
{
	enum { NR = 300 };
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct bazo_sbuf want = BAZO_SBUF_INIT;
	int i;

	/* `if` statements with one branch. */
	check(!bazo_sbuf_addstr(&want, "if ${A}\n"));
	for (i = 0; i < NR; i++)
		check(!bazo_sbuf_addf(&text, "if ${A}\n\tx %d\nendif\n", i) &&
		      !bazo_sbuf_addf(&want, "\tx %d\n", i));
	check(!bazo_sbuf_addstr(&text, "sep 1\n") &&
	      !bazo_sbuf_addstr(&want, "endif\nsep 1\nif ${B}\n"));

	/* With `else`: the lines of the nodes change places. */
	for (i = 0; i < NR; i++)
		check(!bazo_sbuf_addf(&text, "if ${B}\n\ty %d\nelse\n\ty -%d\n"
				      "\tu %d\nendif\n", i, i, i) &&
		      !bazo_sbuf_addf(&want, "\ty %d\n", i));
	check(!bazo_sbuf_addstr(&want, "else\n"));
	for (i = 0; i < NR; i++)
		check(!bazo_sbuf_addf(&want, "\ty -%d\n\tu %d\n", i, i));
	check(!bazo_sbuf_addstr(&text, "sep 2\n") &&
	      !bazo_sbuf_addstr(&want, "endif\nsep 2\nb {\n"));

	/* Blocks of one node. The node has more blocks after them. */
	for (i = 0; i < NR; i++)
		check(!bazo_sbuf_addf(&text, "b {\n\tz %d\n}\n", i) &&
		      !bazo_sbuf_addf(&want, "\tz %d\n", i));
	check(!bazo_sbuf_addstr(&text, "sep 3\nif ${A}\n") &&
	      !bazo_sbuf_addstr(&want, "}\nsep 3\nif ${A}\n\tb {\n"));

	/* Each line in an `if` that repeats its branch, and in a block. */
	for (i = 0; i < NR; i++)
		check(!bazo_sbuf_addf(&text, "\tif ${A}\n\t\tb {\n\t\t\tw %d\n"
				      "\t\t}\n\tendif\n", i) &&
		      !bazo_sbuf_addf(&want, "\t\tw %d\n", i));
	check(!bazo_sbuf_addstr(&text, "endif\nsep 4\nif ${A}\n") &&
	      !bazo_sbuf_addstr(&want, "\t}\nendif\nsep 4\nif ${A}\n"));

	/* The same `if` two times around each line. */
	for (i = 0; i < NR; i++)
		check(!bazo_sbuf_addf(&text, "\tif ${A}\n\t\tif ${A}\n"
				      "\t\t\tv %d\n\t\tendif\n\tendif\n", i) &&
		      !bazo_sbuf_addf(&want, "\tv %d\n", i));
	/* More lines of the same nodes follow. */
	check(!bazo_sbuf_addstr(&text, "endif\nb {\n\tlast 1\n}\ny 9\nx 9\n") &&
	      !bazo_sbuf_addstr(&want, "endif\nb {\n\tlast 1\n}\ny 9\nx 9\n"));

	check(simplifies(text.buf, want.buf));
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&want);
}

/* The text of the tree for nomem_edit(). */
static const char edited[] =
	"# top\n"
	"a {\n"
	"\tb 1\n"
	"\tb 2\n"
	"}\n"
	"if ${A}\n"
	"\tc 1\n"
	"else\n"
	"\tc 2\n"
	"endif\n"
	"if ${A}\n"
	"\tif ${A}\n"
	"\t\tc 3\n"
	"\tendif\n"
	"elif ${B}\n"
	"endif\n";

/* The number of edits that change() knows. */
#define NR_CHANGES 16

/* The edit of change() that moves a line. */
#define MOVE 13

/* Do the edit number `op` on the tree of `edited`. */
static int change(struct arbo *t, int op)
{
	static const char *const w[] = { "x y", "${z}" };
	static const char frag[] =
		"n.m ${A} \"q\" # c\n# d\nb {\n e\n | f\n}\n"
		"if ${B} || !${A}\n g 1\nelse\n # h\nendif\n";
	struct arbo_item *f = file_at(t, 0);
	struct arbo_item *blk = it_at(f, 1);
	struct arbo_item *stmt = it_at(f, 3);

	switch (op) {
	case 0:
		return arbo_add_file(t, "g", NULL);
	case 1:
		return arbo_add_value(blk, it_at(blk, 1), "new.deep.name", w, 2,
				      NULL);
	case 2:
		return arbo_add_text(it_at(it_at(f, 2), 0), NULL, "a.t",
				     "l1\nl2", NULL);
	case 3:
		return arbo_add_block(it_at(it_at(f, 2), 1), NULL, "p.q_r",
				      NULL);
	case 4:
		return arbo_add_if(f, blk, "${A} && (${B} || \"x\" eq ${T})",
				   NULL);
	case 5:
		return arbo_add_elif(stmt, "${X} == 1", NULL);
	case 6:
		return arbo_add_else(stmt, NULL);
	case 7:
		return arbo_add_comment(f, it_at(f, 0), "first", NULL);
	case 8:
		return arbo_add_blank(blk, it_at(blk, 1), NULL);
	case 9:
		return arbo_set_words(it_at(blk, 0), w, 2);
	case 10:
		return add_lines(blk, it_at(blk, 1), frag, NULL);
	case 11:
		return parse_as(t, "g", frag, NULL);
	case 12:
		return arbo_set_comment(it_at(f, 0), "another comment");
	case MOVE:
		/* `c 1` goes into the `elif` branch, which has no line. */
		return arbo_move(it_at(it_at(it_at(f, 2), 0), 0),
				 it_at(stmt, 1), NULL);
	case 14:
		return arbo_set_expr(it_at(stmt, 1), "${B} && ${X} > 1");
	default:
		return arbo_add_value(f, it_at(f, 0), "if.x", NULL, 0, NULL);
	}
}

/* Add `nr` value lines of the node `name` to sb. */
static void add_values(struct bazo_sbuf *sb, const char *name, int nr)
{
	int i;

	for (i = 0; i < nr; i++)
		check(!bazo_sbuf_addf(sb, "%s %d\n", name, i));
}

/* Each allocation of an edit fails once. The tree stays as it was. */
static void nomem_edit(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	int total = 0;
	void *mem;
	int err;
	int op;
	int n;

	for (op = 0; op < NR_CHANGES; op++) {
		check(!parse(&t, edited, NULL));
		bazo_sbuf_setlen(&was, 0);
		show(&t, &was);
		for (n = 1; n < 1000; n++) {
			test_fail_alloc(n);
			err = change(&t, op);
			test_fail_alloc(0);
			if (!err)
				break;
			check(err == ARBO_ENOMEM && unchanged(&t, &was));
		}
		/* The edit needs memory, but a move does not. */
		check((op == MOVE ? n == 1 : n > 1) && n < 1000 && sound(&t));
		bazo_sbuf_setlen(&sb, 0);
		show(&t, &sb);
		check(strcmp(sb.buf, was.buf));
		total += n;
		arbo_release(&t);
	}
	check(total > 100);

	/* A removal needs no memory. */
	check(!parse(&t, edited, NULL));
	test_fail_alloc(1);
	check(!arbo_remove(&t, it_at(file_at(&t, 0), 3)) &&
	      !arbo_remove(&t, it_at(file_at(&t, 0), 1)) &&
	      !arbo_remove(&t, file_at(&t, 0)));
	test_fail_alloc(0);
	check(t.root == &arbo_empty);

	/* The text of an item: the buffer keeps its bytes. */
	check(!parse(&t, edited, NULL));
	bazo_sbuf_release(&sb);
	check(!bazo_sbuf_addstr(&sb, "old:"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_write(file_at(&t, 0), &sb);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !strcmp(sb.buf, "old:"));
	}
	check(n > 1 && n < 1000 && !strcmp(sb.buf + 4, edited));
	bazo_sbuf_release(&sb);
	test_fail_alloc(1);
	check(arbo_quote("a \"b\"", &sb) == ARBO_ENOMEM && !sb.len);
	test_fail_alloc(0);

	/* A text with long lists, where arbo_simplify() makes every change. */
	arbo_release(&t);
	check(!bazo_sbuf_addstr(&text, "if ${A}\n"));
	add_values(&text, "x", 17);
	check(!bazo_sbuf_addstr(&text, "if ${A}\n"));
	add_values(&text, "y", 30);
	check(!bazo_sbuf_addstr(&text, "endif\nendif\nif ${A}\n"));
	add_values(&text, "x", 30);
	check(!bazo_sbuf_addstr(&text, "endif\na {\n"));
	add_values(&text, "p", 17);
	check(!bazo_sbuf_addstr(&text, "}\na {\n"));
	add_values(&text, "p", 30);
	check(!bazo_sbuf_addstr(&text, "}\nif ${B}\n"));
	add_values(&text, "q", 17);
	check(!bazo_sbuf_addstr(&text, "else\n"));
	add_values(&text, "q", 17);
	check(!bazo_sbuf_addstr(&text, "endif\nif ${B}\n"));
	add_values(&text, "q", 30);
	check(!bazo_sbuf_addstr(&text, "else\n"));
	add_values(&text, "q", 30);
	check(!bazo_sbuf_addstr(&text, "endif\n"));
	bazo_sbuf_setlen(&was, 0);
	check(!parse(&t, text.buf, NULL));
	check(!arbo_eval_tree(&t, &ctx, &out));
	dump(out.root, &was);
	arbo_release(&out);
	/*
	 * arbo_simplify() needs no memory. So the allocation that is set to
	 * fail is still the next one after the call.
	 */
	test_fail_alloc(1);
	arbo_simplify(file_at(&t, 0));
	mem = bazo_malloc(1);
	check(!mem);
	free(mem);
	test_fail_alloc(0);
	check(sound(&t) && !arbo_eval_tree(&t, &ctx, &out));
	bazo_sbuf_setlen(&sb, 0);
	dump(out.root, &sb);
	check(!strcmp(sb.buf, was.buf));
	arbo_release(&out);
	check(t.nr_files == 1 &&
	      file_at(&t, 0)->nr_items == 3 &&
	      it_at(it_at(file_at(&t, 0), 0), 0)->nr_items == 77 &&
	      it_at(file_at(&t, 0), 1)->nr_items == 47 &&
	      it_at(it_at(file_at(&t, 0), 2), 0)->nr_items == 47 &&
	      it_at(it_at(file_at(&t, 0), 2), 1)->nr_items == 47);
	arbo_release(&t);
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&was);
	bazo_sbuf_release(&sb);
}

/* Write s to the file test-arbo.tmp in the current directory. */
static void make(const char *s)
{
	FILE *fp = NULL;

	check(!bazo_fopen(&fp, "test-arbo.tmp", "w"));
	if (!fp)
		return;
	check(!bazo_fputs(fp, s));
	fclose(fp);
}

static void file(void)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo t2 = ARBO_INIT(t2);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	make("a {\n\tb 1 2\n}\n");
	check(!arbo_parse_file(&t, "test-arbo.tmp", NULL, &msg));
	check(same(&t, "a.b=[1][2]\n") && !msg.len);
	check(t.nr_files == 1 &&
	      !strcmp(file_at(&t, 0)->name, "test-arbo.tmp"));

	/* A file that cannot be read gives the code, without a message. */
	check(arbo_parse_file(&t, "test-arbo.missing", NULL, &msg) ==
	      ARBO_ENOENT);
	check(!msg.len && same(&t, "a.b=[1][2]\n") && t.nr_files == 1);

	make("c 3\nd \"x\n");
	check(arbo_parse_file(&t, "test-arbo.tmp", NULL, &msg) == ARBO_EDATA);
	check(said(&msg, "test-arbo.tmp:2: '\"' without the closing '\"'"));
	check(same(&t, "a.b=[1][2]\n") && t.nr_files == 1);
	arbo_release(&t);

	/* Read a file, change it and write it. */
	make("# old\r\n\r\n\r\nprogram.edit {\r\n  #c \r\n"
	     "  sources   a.c\r\n}");
	check(!arbo_parse_file(&t, "test-arbo.tmp", NULL, &msg));
	check(!arbo_add_text(it_at(file_at(&t, 0), 2), NULL, "help", "x\ny",
			     NULL));
	check(!arbo_write_file(file_at(&t, 0), "test-arbo.tmp"));
	check(!bazo_read_file("test-arbo.tmp", &sb));
	check(!strcmp(sb.buf, "# old\n\nprogram.edit {\n\t#c\n\tsources a.c\n"
		      "\thelp\n\t\t| x\n\t\t| y\n}\n"));
	/* The file that is written gives the same tree. */
	check(!arbo_parse_file(&t2, "test-arbo.tmp", NULL, &msg) &&
	      writes(file_at(&t2, 0), sb.buf) &&
	      same(&t2, "program.edit.sources=[a.c]\n"
		   "program.edit.help=[x\ny]\n"));
	/* An empty file. */
	check(!arbo_remove(&t, it_at(file_at(&t, 0), 2)) &&
	      !arbo_remove(&t, it_at(file_at(&t, 0), 0)));
	check(!arbo_write_file(file_at(&t, 0), "test-arbo.tmp"));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-arbo.tmp", &sb) && !sb.len);

	/* Only a file can be written, and the directory must be there. */
	check(arbo_write_file(it_at(file_at(&t2, 0), 0), "test-arbo.tmp") ==
	      ARBO_EINVAL);
	check(arbo_write_file(file_at(&t2, 0), "test-arbo.missing/x") ==
	      ARBO_ENOENT);
	test_fail_alloc(1);
	check(arbo_write_file(file_at(&t2, 0), "test-arbo.tmp") == ARBO_ENOMEM);
	test_fail_alloc(0);
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-arbo.tmp", &sb) && !sb.len);
	remove("test-arbo.tmp");
	arbo_release(&t);
	arbo_release(&t2);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&sb);
}

/* The tests of `include` make their files in this directory. */
#define D "test-arbo.dir/"

/*
 * Write files, and make their directories. `files` has the path and the
 * text of each file, and NULL at the end.
 */
static void put(const char *const *files)
{
	struct bazo_sbuf dir = BAZO_SBUF_INIT;

	for (; *files; files += 2) {
		bazo_sbuf_setlen(&dir, 0);
		check(!bazo_sbuf_add(&dir, files[0],
				     bazo_path_dir_len(files[0])) &&
		      !bazo_mkdirs(dir.buf) &&
		      !bazo_write_file(files[0], files[1], strlen(files[1])));
	}
	bazo_sbuf_release(&dir);
}

/* Remove the files of put(), and each directory that is empty then. */
static void drop(const char *const *files)
{
	struct bazo_sbuf dir = BAZO_SBUF_INIT;

	for (; *files; files += 2) {
		check(!bazo_remove(files[0]));
		bazo_sbuf_setlen(&dir, 0);
		check(!bazo_sbuf_addstr(&dir, files[0]));
		do
			bazo_sbuf_setlen(&dir, bazo_path_dir_len(dir.buf));
		while (dir.len && !bazo_remove(dir.buf));
	}
	bazo_sbuf_release(&dir);
}

static void include(void)
{
	static const char text[] =
		"port 1\n"
		"site {\n"
		"\tinclude parts/site.arbo\n"
		"\tlast 1\n"
		"}\n"
		"if ${A}\n"
		"\tinclude \"parts/a b.arbo\"\n"
		"else\n"
		"\tinclude \"parts/other.arbo\"\n"
		"endif\n"
		"include .//parts/../parts/./end.arbo\n"
		"port 2\n";
	static const char *const files[] = {
		D "main.arbo", text,
		D "parts/site.arbo",
		"# A comment.\n\nname x\nblog {\n\tinclude blog.arbo\n}\n",
		/* A byte order mark, and no line end after the last line. */
		D "parts/blog.arbo", "\xEF\xBB\xBF" "dir /srv\r\nport 3",
		D "parts/a b.arbo", "port 4\n",
		D "parts/other.arbo", "port 5\nnote\n\t| text",
		D "parts/end.arbo", "",
		NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const struct arbo_item *f;
	const struct arbo_item *g;
	const struct arbo_item *it;
	const struct arbo_node *n;

	put(files);
	check(!arbo_parse_file(&t, D "main.arbo", NULL, &msg));
	/* The lines count at the place of the `include` line. */
	check(said(&msg, "") && same(&t,
	      "port=[1]\nport=[4]\nport=[5]\nport=[2]\n"
	      "site.name=[x]\nsite.blog.dir=[/srv]\nsite.blog.port=[3]\n"
	      "site.last=[1]\nnote=[text]\n"));
	check(sound(&t));

	/* The line holds the file, and the file holds its lines. */
	f = file_at(&t, 0);
	check(t.nr_files == 1 && f->nr_items == 5);
	n = arbo_find(t.root, "site");
	it = it_at(it_at(f, 1), 0);
	check(it->kind == ARBO_INCLUDE && it->nr_words == 1 &&
	      !strcmp(it->words[0], "parts/site.arbo") && !it->words[1] &&
	      it->lineno == 3 && it->file == f && it->block == n &&
	      !it->node && !it->name && !it->comment && it->nr_items == 1);
	g = it_at(it, 0);
	check(g->kind == ARBO_FILE && !strcmp(g->name, D "parts/site.arbo") &&
	      g->parent == it && g->file == g && g->block == n &&
	      !g->lineno && g->nr_items == 4 && !g->node && !g->words);
	check(it_at(g, 2)->lineno == 3 && it_at(g, 2)->file == g &&
	      it_at(g, 2)->node == arbo_find(t.root, "site.name"));
	/* A path in this file starts at the directory of this file. */
	it = value_at(arbo_find(t.root, "site.blog.port"), 0);
	check(it->lineno == 2 &&
	      !strcmp(it->file->name, D "parts/blog.arbo") &&
	      it->file->parent->file == g && it->file->parent->lineno == 5);
	/* The name of a file is its path in the normal form, without "a/..". */
	it = it_at(f, 3);
	check(!strcmp(it->words[0], ".//parts/../parts/./end.arbo") &&
	      !strcmp(it_at(it, 0)->name, D "parts/end.arbo") &&
	      !it_at(it, 0)->nr_items);

	/* The text of a file has the `include` line, and not its lines. */
	check(writes(f, text) &&
	      writes(it, "include .//parts/../parts/./end.arbo\n"));
	check(writes(g, "# A comment.\n\nname x\nblog {\n\tinclude blog.arbo\n"
		     "}\n"));
	arbo_release(&t);

	/* A file that is included two times gives its lines two times. */
	check(!parse_as(&t, D "f",
			"include parts/a\" \"b.arbo\n"
			"x {\ninclude \"parts/a b.arbo\" \t\n}\n", &msg));
	check(said(&msg, "") && same(&t, "port=[4]\nx.port=[4]\n") &&
	      sound(&t));
	check(writes(file_at(&t, 0), "include \"parts/a b.arbo\"\nx {\n"
		     "\tinclude \"parts/a b.arbo\"\n}\n"));
	arbo_release(&t);

	/* `include` is a keyword only when it is the whole name. */
	check(parses("include.x 1\nx.include 2\nincluded 3\n",
		     "include.x=[1]\nx.include=[2]\nincluded=[3]\n"));
	drop(files);
	bazo_sbuf_release(&msg);
}

/* Each `include` gives the lines of its file again. */
static void include_again(void)
{
	static const char *const files[] = {
		D "main.arbo",
		"x 1\ninclude a.arbo\nx 2\ninclude ./a.arbo\n"
		"include b.arbo\n",
		D "a.arbo", "x a\n",
		/* Two files that include the same file. */
		D "b.arbo", "include a.arbo\nx b\ninclude c.arbo\n",
		D "c.arbo", "x c\ninclude a.arbo\n",
		NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_item *f;
	struct arbo_item *a;
	struct arbo_item *b;

	put(files);
	check(!arbo_parse_file(&t, D "main.arbo", NULL, &msg));
	check(said(&msg, "") && sound(&t) &&
	      same(&t, "x=[1]\nx=[a]\nx=[2]\nx=[a]\nx=[a]\nx=[b]\nx=[c]\n"
		   "x=[a]\n"));
	/* Each line has a file of its own, with the same name. */
	f = file_at(&t, 0);
	a = it_at(it_at(f, 1), 0);
	b = it_at(it_at(f, 3), 0);
	check(a != b && !strcmp(a->name, D "a.arbo") &&
	      !strcmp(b->name, D "a.arbo"));
	/* A change in one of them does not change the other ones. */
	check(!add_lines(a, NULL, "x new\n", &msg) && linked(&t, f));
	check(writes(a, "x a\nx new\n") && writes(b, "x a\n"));
	check(same(&t, "x=[1]\nx=[a]\nx=[new]\nx=[2]\nx=[a]\nx=[a]\nx=[b]\n"
		   "x=[c]\nx=[a]\n"));
	/* An include goes only with its own file. */
	check(!arbo_remove(&t, it_at(f, 1)) && sound(&t) &&
	      same(&t, "x=[1]\nx=[2]\nx=[a]\nx=[a]\nx=[b]\nx=[c]\nx=[a]\n"));
	/* The next parse reads the files again too. */
	check(!arbo_parse_file(&t, D "c.arbo", NULL, &msg) && sound(&t) &&
	      same(&t, "x=[1]\nx=[2]\nx=[a]\nx=[a]\nx=[b]\nx=[c]\nx=[a]\n"
		   "x=[c]\nx=[a]\n"));
	arbo_release(&t);

	/* Also after an error. */
	check(parse_as(&t, D "f", "include a.arbo\ny \"\n", &msg) ==
	      ARBO_EDATA && !t.nr_files);
	check(!parse_as(&t, D "f", "include a.arbo\n", NULL) &&
	      same(&t, "x=[a]\n"));
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
}

/* A file is not included in itself, also not through other files. */
static void include_self(void)
{
	static const char *const files[] = {
		D "self.arbo", "x 1\ninclude self.arbo\nx 2\n",
		/* These two include each other. */
		D "a.arbo", "include b.arbo\nx a\n",
		D "b.arbo", "include a.arbo\nx b\n",
		D "main.arbo", "include a.arbo\ninclude b.arbo\n",
		/* Through a block, an `if` and another path. */
		D "deep.arbo",
		"p {\n\tif 1\n\t\tinclude sub/c.arbo\n\tendif\n}\nx 3\n",
		D "sub/c.arbo",
		"x c\ninclude ../sub/../deep.arbo\ninclude a.arbo\n",
		/* The same text as in a.arbo, but another file. */
		D "sub/a.arbo", "include b.arbo\nx a\n",
		D "sub/b.arbo", "x sub\n",
		D "sub/d.arbo", "x d\ninclude d.arbo\ninclude ../sub/d.arbo\n",
		NULL
	};
	static const char *const dirs[] = { D "sub", NULL };
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct arbo_item *f;
	struct arbo_item *a;
	struct arbo_item *b;
	const struct arbo_item *it;

	put(files);
	check(!arbo_parse_file(&t, D "self.arbo", NULL, &msg));
	check(said(&msg, "") && same(&t, "x=[1]\nx=[2]\n") && sound(&t));
	/* The line has no file, and it stays in the text. */
	it = it_at(file_at(&t, 0), 1);
	check(it->kind == ARBO_INCLUDE && !it->nr_items && !arbo_first(it) &&
	      it->lineno == 2 && !strcmp(it->words[0], "self.arbo"));
	check(writes(file_at(&t, 0), "x 1\ninclude self.arbo\nx 2\n"));
	arbo_release(&t);

	/* a.arbo has b.arbo in it, and b.arbo has a.arbo in it. */
	check(!arbo_parse_file(&t, D "main.arbo", NULL, &msg));
	check(same(&t, "x=[b]\nx=[a]\nx=[a]\nx=[b]\n") && sound(&t));
	f = file_at(&t, 0);
	a = it_at(it_at(f, 0), 0);
	b = it_at(it_at(a, 0), 0);
	check(!strcmp(b->name, D "b.arbo") && !it_at(b, 0)->nr_items &&
	      writes(b, "include a.arbo\nx b\n"));
	/* New lines: the files around their place count. */
	show(&t, &was);
	check(!add_lines(b, NULL, "include a.arbo\ninclude b.arbo\n",
			 &msg) && linked(&t, f));
	it = it_at(b, 2);
	check(!it->nr_items && !it->lineno && !it_at(b, 3)->nr_items);
	check(!arbo_remove(&t, it_at(b, 3)) && !arbo_remove(&t, it_at(b, 2)) &&
	      unchanged(&t, &was));
	check(!add_lines(a, it_at(a, 0), "include a.arbo\ninclude b.arbo\n",
			 &msg) && linked(&t, f));
	check(!it_at(a, 0)->nr_items && it_at(a, 1)->nr_items == 1 &&
	      same(&t, "x=[b]\nx=[b]\nx=[a]\nx=[a]\nx=[b]\n"));
	arbo_release(&t);

	check(!arbo_parse_file(&t, D "deep.arbo", NULL, &msg));
	check(same(&t, "p.x=[c]\np.x=[sub]\np.x=[a]\nx=[3]\n") && sound(&t));
	arbo_release(&t);

	/* A text from memory with the name of a file is this file. */
	check(!parse_as(&t, D "a.arbo", "x 7\ninclude b.arbo\n", &msg) &&
	      same(&t, "x=[7]\nx=[b]\n") && sound(&t));
	arbo_release(&t);
	/* The first directory that has the file decides which file it is. */
	check(!arbo_parse(&t, D "none/f", "include d.arbo\ninclude a.arbo\n",
			  30, dirs, &msg));
	check(same(&t, "x=[d]\nx=[sub]\nx=[a]\n") && sound_in(&t, dirs));
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&was);
}

/*
 * Parse the text as a file next to the files of the test, and evaluate it.
 * Is `want` the text of the result, or the message of the error?
 */
static int becomes(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	int ok;

	ok = !parse_as(&t, D "f", text, &msg) && sound(&t);
	if (ok && !arbo_eval_tree(&t, &ctx, &out))
		ok = linked(&out, file_at(&out, 0)) &&
		     writes(file_at(&out, 0), want);
	else
		ok = said(&msg, want) && ok;
	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
	return ok;
}

/* An `include` in an `if`: the condition is around each line of the file. */
static void include_if(void)
{
	static const char *const files[] = {
		D "de.arbo", "title Willkommen\nif ${big}\n\tsize 3\nendif\n",
		D "en.arbo", "title Welcome\ninclude more.arbo\n",
		D "more.arbo",
		"if ${big}\n\tsize 2\nelse\n\tsize 1\nendif\nnote ${title}\n",
		/* A name without a value in a condition and in a line. */
		D "wrong.arbo", "if ${nope}\n\tx 1\nendif\nx ${nope}\n",
		D "big.arbo", "big 1\n",
		NULL
	};
#define CHOOSE \
	"if ${language} eq \"de\"\n" \
	"\tinclude de.arbo\n" \
	"elif ${language} eq \"en\"\n" \
	"\tinclude en.arbo\n" \
	"else\n" \
	"\tinclude wrong.arbo\n" \
	"endif\n" \
	"end 1\n"
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, NULL);
	const struct arbo_item *f;

	put(files);
	/* A condition in the file is tested after the ones around it. */
	check(becomes("language de\nbig 1\n" CHOOSE,
		      "language de\nbig 1\ntitle Willkommen\nsize 3\n"
		      "end 1\n"));
	check(becomes("language de\nbig 0\n" CHOOSE,
		      "language de\nbig 0\ntitle Willkommen\nend 1\n"));
	check(becomes("language en\nbig 1\n" CHOOSE,
		      "language en\nbig 1\ntitle Welcome\nsize 2\n"
		      "note Welcome\nend 1\n"));
	check(becomes("language en\nbig 0\n" CHOOSE,
		      "language en\nbig 0\ntitle Welcome\nsize 1\n"
		      "note Welcome\nend 1\n"));
	/* The lines of a file are evaluated only when they count. */
	check(becomes("language fr\n" CHOOSE,
		      D "wrong.arbo:1: unknown name 'nope'\n"
		      "  included from " D "f:7"));
	check(becomes("if 1\n\tif 0\n\t\tinclude wrong.arbo\n\tendif\nendif\n",
		      ""));

	/* In a block: a file that does not count gives no value. */
	check(becomes("title None\np {\n\tif 0\n\t\tinclude de.arbo\n\tendif\n"
		      "\tnote ${title}\n}\n",
		      "title None\np {\n\tnote None\n}\n"));
	check(becomes("title None\nbig 0\np {\n\tif 1\n\t\tinclude de.arbo\n"
		      "\tendif\n\tnote ${title}\n}\n",
		      "title None\nbig 0\np {\n\ttitle Willkommen\n"
		      "\tnote Willkommen\n}\n"));
	/* A condition can use a value of a file, but not of its own file. */
	check(becomes("if ${big}\n\tx 1\nendif\ninclude big.arbo\n",
		      "x 1\nbig 1\n"));
	check(becomes("big 0\nif ${big}\n\tinclude big.arbo\nendif\n",
		      D "f:2: loop: big -> big"));
	check(becomes("big 0\nif 0\n\tinclude big.arbo\nendif\nx ${big}\n",
		      "big 0\nx 0\n"));

	/* The result has no file for an include that does not count. */
	check(!parse_as(&t, D "f", "if 0\n\tinclude de.arbo\nelse\n"
			"\tinclude big.arbo\nendif\n", NULL));
	check(!arbo_eval_tree(&t, &ctx, &out));
	f = file_at(&out, 0);
	check(f->nr_items == 1 && it_at(f, 0)->kind == ARBO_INCLUDE &&
	      it_at(f, 0)->lineno == 4 &&
	      !strcmp(it_at(it_at(f, 0), 0)->name, D "big.arbo"));
	arbo_release(&t);
	arbo_release(&out);
	drop(files);
#undef CHOOSE
}

/* Where arbo looks for a file. */
static void include_dirs(void)
{
	static const char *const files[] = {
		D "a/x.arbo", "v 1\n",
		D "b/x.arbo", "v 2\n",
		D "b/y.arbo", "v 3\ninclude z.arbo\n",
		D "b/z.arbo", "v 4\n",
		D "c/y.arbo", "v 5\n",
		D "c/z.arbo", "v 6\n",
		D "c/w.arbo", "v 7\ninclude z.arbo\ninclude y.arbo\n",
		D "c/x.arbo/y.arbo", "v 8\n",
		NULL
	};
	static const char *const dirs[] = { D "b", D "c/", NULL };
	static const char *const none[] = { NULL };
	static const char text[] = "include x.arbo\ninclude y.arbo\n"
				   "include w.arbo\n";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const struct arbo_node *v;

	put(files);
	/*
	 * The directory of the file with the line comes first, also for a
	 * line of an included file. Then the list, in its order.
	 */
	check(!arbo_parse(&t, D "a/f", text, strlen(text), dirs, &msg));
	check(said(&msg, "") && same(&t, "v=[1]\nv=[3]\nv=[4]\nv=[7]\n"
				     "v=[6]\nv=[5]\n"));
	check(sound_in(&t, dirs));
	v = arbo_find(t.root, "v");
	check(!strcmp(value_at(v, 0)->file->name, D "a/x.arbo") &&
	      !strcmp(value_at(v, 1)->file->name, D "b/y.arbo") &&
	      !strcmp(value_at(v, 3)->file->name, D "c/w.arbo") &&
	      !strcmp(value_at(v, 5)->file->name, D "c/y.arbo"));
	arbo_release(&t);

	/* Without directories in the list, only the first one is searched. */
	check(arbo_parse(&t, D "a/f", text, strlen(text), none, &msg) ==
	      ARBO_EDATA);
	check(said(&msg, D "a/f:2: cannot read 'y.arbo': "
		   "No such file or directory"));
	bazo_sbuf_setlen(&msg, 0);
	/* The name of the file has no directory: the current directory. */
	check(!arbo_parse(&t, "f", "include x.arbo\n", 15, dirs, &msg) &&
	      same(&t, "v=[2]\n"));
	arbo_release(&t);
	/* a/x.arbo is not a directory, so the file is not in it. */
	check(!arbo_parse(&t, D "a/f", "include x.arbo/y.arbo\n", 22,
			  dirs + 1, &msg) && same(&t, "v=[8]\n"));
	arbo_release(&t);
	/* An absolute path. */
	check(arbo_parse(&t, D "a/f", "include /test-arbo.missing/x\n", 29,
			 dirs, &msg) == ARBO_EDATA);
	check(said(&msg, D "a/f:1: cannot read '/test-arbo.missing/x': "
		   "No such file or directory"));
	bazo_sbuf_setlen(&msg, 0);

	/* A new line, and a file on the disk. */
	check(!arbo_parse(&t, D "a/f", "p {\n}\n", 6, NULL, &msg));
	check(!arbo_parse_items(it_at(file_at(&t, 0), 0), NULL,
				"include z.arbo\n", 15, dirs, &msg));
	check(!arbo_parse_file(&t, D "a/x.arbo", dirs, &msg) &&
	      !arbo_parse_file(&t, D "c/w.arbo", dirs, &msg));
	check(same(&t, "p.v=[4]\nv=[1]\nv=[7]\nv=[6]\nv=[5]\n") &&
	      sound_in(&t, dirs));
	/* The new line has no number, but the lines of its file have. */
	v = arbo_find(t.root, "p.v");
	check(value_at(v, 0)->lineno == 1 &&
	      !value_at(v, 0)->file->parent->lineno);
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
}

static void include_errors(void)
{
	static const char *const files[] = {
		D "open.arbo", "x 1\na {\n",
		D "if.arbo", "if 1\n",
		D "close.arbo", "}\n",
		D "else.arbo", "else\n",
		D "endif.arbo", "\nendif\n",
		D "text.arbo", "| text\n",
		D "deep.arbo", "x 1\n\n  include sub/bad.arbo\n",
		D "sub/bad.arbo", "y 1\ny \"\n",
		D "gone.arbo", "x 1\ninclude sub/gone.arbo\n",
		NULL
	};
	static const char dir[] = D "f:1: cannot read 'sub': ";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct arbo_item *blk;

	/* The line needs one path. */
	check(bad("include\n", "f:1: 'include' without a path"));
	check(bad("x 1\ninclude \t\n", "f:2: 'include' without a path"));
	check(bad("include \"\"\n", "f:1: 'include' without a path"));
	check(bad("include a b\n",
		  "f:1: nothing can follow the path of 'include'"));
	check(bad("include a # c\n", "f:1: a comment cannot follow the path "
		  "of 'include'" OWN_LINE));
	check(bad("include{\n", "f:1: unexpected '{' after 'include'"));
	check(bad("include\"a\"\n", "f:1: unexpected '\"' after 'include'"));
	check(bad("include \"a\n", "f:1: '\"' without the closing '\"'"));
	/* The files are read before a lookup is possible. */
	check(bad("include ${A}\n",
		  "f:1: the path of 'include' cannot have '${}'"));
	check(bad("include a/${A}.arbo\n",
		  "f:1: the path of 'include' cannot have '${}'"));
	check(bad("include \"${A}\"\n",
		  "f:1: the path of 'include' cannot have '${}'"));
	/* The file must be there, also in a branch that is false. */
	check(bad("if 0\ninclude test-arbo.missing\nendif\n",
		  "f:2: cannot read 'test-arbo.missing': "
		  "No such file or directory"));

	put(files);
	/* A block, an `if` and a text end in the file where they start. */
	check(bad_as(D "f", "\ninclude open.arbo\n}\n",
		     D "open.arbo:2: '{' without '}'\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "include if.arbo\nendif\n",
		     D "if.arbo:1: 'if' without 'endif'\n"
		     "  included from " D "f:1"));
	check(bad_as(D "f", "a {\ninclude close.arbo\n",
		     D "close.arbo:1: '}' without a block\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "if 1\ninclude else.arbo\nendif\n",
		     D "else.arbo:1: 'else' without 'if'\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "if 1\ninclude endif.arbo\n",
		     D "endif.arbo:2: 'endif' without 'if'\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "a\ninclude text.arbo\n",
		     D "text.arbo:1: a text line follows only a value line "
		     "without words, or another text line\n"
		     "  included from " D "f:2"));
	/* Each `include` that led to the file has a line. */
	check(bad_as(D "f", "a {\ninclude deep.arbo\n}\n",
		     D "sub/bad.arbo:2: '\"' without the closing '\"'\n"
		     "  included from " D "deep.arbo:3\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "include gone.arbo\n",
		     D "gone.arbo:2: cannot read 'sub/gone.arbo': "
		     "No such file or directory\n"
		     "  included from " D "f:1"));
	/* A directory. The end of the message depends on the system. */
	check(parse_as(&t, D "f", "include sub\n", &msg) == ARBO_EDATA &&
	      !strncmp(msg.buf, dir, sizeof(dir) - 1));
	bazo_sbuf_setlen(&msg, 0);

	/* After an error in new lines, the tree is as before. */
	check(!parse_as(&t, D "f", "b 1\na {\n\tc 1\n\tc 2\n}\n", &msg));
	blk = it_at(file_at(&t, 0), 1);
	show(&t, &was);
	check(add_lines(blk, it_at(blk, 1), "d 1\ninclude deep.arbo\n",
			&msg) == ARBO_EDATA && unchanged(&t, &was));
	check(said(&msg, D "sub/bad.arbo:2: '\"' without the closing '\"'\n"
		   "  included from " D "deep.arbo:3\n"
		   "  included from " D "f:2") && sound(&t));
	check(add_lines(blk, NULL, "include deep.arbo\n", NULL) ==
	      ARBO_EDATA && unchanged(&t, &was));
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&was);
}

/*
 * A chain of files. arbo has no limit for it, and with the "../" of every
 * line together, the path of the last file would be too long for a system.
 */
static void include_depth(void)
{
	static const char want[] =
		D "n400:1: 'include' without a path\n"
		"  included from " D "n399:1\n"
		"  included from " D "n398:1\n";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	const char *s;
	int lines = 0;
	int i;

	/* The file n0 includes n1, and so on up to n400. */
	check(!bazo_mkdirs(D));
	for (i = 0; i <= 400; i++) {
		bazo_sbuf_setlen(&path, 0);
		bazo_sbuf_setlen(&text, 0);
		check(!bazo_sbuf_addf(&path, D "n%d", i) &&
		      !bazo_sbuf_addf(&text, i < 400 ? "include ../" D "n%d\n" :
				      "x %d\n", i + 1) &&
		      !bazo_write_file(path.buf, text.buf, text.len));
	}
	check(!arbo_parse_file(&t, D "n0", NULL, &msg) &&
	      same(&t, "x=[401]\n") && sound(&t));
	arbo_release(&t);
	/* The message has all the `include` lines. */
	check(!bazo_write_file(path.buf, "include\n", 8));
	check(arbo_parse_file(&t, D "n0", NULL, &msg) == ARBO_EDATA &&
	      !t.nr_files);
	for (s = msg.buf; *s; s++)
		lines += *s == '\n';
	check(lines == 400 && !strncmp(msg.buf, want, sizeof(want) - 1));
	check(!strcmp(strrchr(msg.buf, '\n'), "\n  included from " D "n0:1"));
	for (i = 0; i <= 400; i++) {
		bazo_sbuf_setlen(&path, 0);
		check(!bazo_sbuf_addf(&path, D "n%d", i) &&
		      !bazo_remove(path.buf));
	}
	check(!bazo_remove(D));
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&text);
}

/* The limit of 64 `if` statements holds through the files. */
static void include_ifs(void)
{
	static const char *const files[] = {
		D "one.arbo", "if 1\n\tx 1\nendif\n",
		D "two.arbo", "if 1\nif 1\nendif\nendif\n",
		NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf open = BAZO_SBUF_INIT;
	struct bazo_sbuf close = BAZO_SBUF_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct arbo_item *inc;
	struct arbo_item *br;
	struct arbo_item *f;
	int i;

	put(files);
	for (i = 0; i < 63; i++)
		check(!bazo_sbuf_addstr(&open, "if 1\n") &&
		      !bazo_sbuf_addstr(&close, "endif\n"));
	/* 63 around the line, and one in the file. */
	check(!bazo_sbuf_addf(&text, "%sinclude one.arbo\n%s", open.buf,
			      close.buf));
	check(!parse_as(&t, D "f", text.buf, &msg) && sound(&t) &&
	      gives(&t, vars, "x", "[1]\n"));
	br = value_at(arbo_find(t.root, "x"), 0)->parent;
	check(arbo_add_if(br, NULL, "1", NULL) == ARBO_EINVAL);
	check(add_lines(br, NULL, "if 1\nendif\n", &msg) == ARBO_EDATA);
	check(said(&msg, D "one.arbo:1: more than 64 'if' statements inside "
		   "each other\n  included from " D "f:64") && sound(&t));
	arbo_release(&t);
	bazo_sbuf_setlen(&text, 0);
	check(!bazo_sbuf_addf(&text, "%sinclude two.arbo\n%s", open.buf,
			      close.buf));
	check(bad_as(D "f", text.buf,
		     D "two.arbo:2: more than 64 'if' statements inside each "
		     "other\n  included from " D "f:64"));

	/* After a move too: 63 around the place, and one or two in the file. */
	bazo_sbuf_setlen(&text, 0);
	check(!bazo_sbuf_addf(&text, "%s%sinclude one.arbo\n"
			      "include two.arbo\n", open.buf, close.buf));
	check(!parse_as(&t, D "f", text.buf, NULL));
	f = file_at(&t, 0);
	for (br = it_at(f, 0); br->nr_items; br = it_at(br, 0))
		;
	inc = it_at(f, 2);
	check(arbo_move(inc, br, NULL) == ARBO_EINVAL && inc->parent == f);
	check(!arbo_move(it_at(f, 1), br, NULL) && sound(&t));
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&open);
	bazo_sbuf_release(&close);
	bazo_sbuf_release(&text);
}

/* Reports every name, with the place that the context has. */
static int no_lookup(const struct arbo_ctx *ctx, const char *name,
		     struct bazo_svec *value, void *data)
{
	(void)value;
	(void)data;
	return arbo_error(ctx, "no '%s', line %d of %s", name,
			  (int)ctx->lineno, ctx->file->name);
}

static void include_eval(void)
{
	static const char *const files[] = {
		D "main.arbo",
		"base /srv\n"
		"debug 1\n"
		"site.blog {\n"
		"\tinclude site.arbo\n"
		"}\n"
		"site.shop {\n"
		"\tbase /mnt\n"
		"\tinclude site.arbo\n"
		"\tlast 1\n"
		"}\n"
		"if !${debug}\n"
		"\tinclude off.arbo\n"
		"else\n"
		"\tinclude on.arbo\n"
		"endif\n"
		"include empty.arbo\n"
		"end 1\n",
		D "site.arbo",
		"# Lines for each site.\n"
		"dir ${base}/x\n"
		"\n"
		"if ${debug}\n"
		"\tlog {\n"
		"\t\tlevel 3\n"
		"\t\tinclude on.arbo\n"
		"\t}\n"
		"endif\n",
		D "on.arbo", "mode on\n",
		D "off.arbo", "x 1\nmode ${nope}\n",
		D "empty.arbo", "# nothing\n",
		D "one.arbo", "include a.arbo\ninclude b.arbo\n",
		D "a.arbo", "cc gcc\n",
		D "b.arbo", "# clang\ncc clang\n",
		D "cond.arbo", "p {\n\tinclude cond2.arbo\n}\n",
		D "cond2.arbo", "x 1\nif 0\nelif ${nope}\n\tx 2\nendif\n",
		NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	const struct arbo_item *it;

	put(files);
	check(!arbo_parse_file(&t, D "main.arbo", NULL, &msg) && sound(&t));
	check(!arbo_eval_tree(&t, &ctx, &out) && said(&msg, ""));
	/* A lookup starts at the block around the `include` line. */
	check(same(&out,
		   "base=[/srv]\ndebug=[1]\n"
		   "site.blog.dir=[/srv/x]\n"
		   "site.blog.log.level=[3]\nsite.blog.log.mode=[on]\n"
		   "site.shop.base=[/mnt]\nsite.shop.dir=[/mnt/x]\n"
		   "site.shop.log.level=[3]\nsite.shop.log.mode=[on]\n"
		   "site.shop.last=[1]\n"
		   "mode=[on]\nend=[1]\n"));
	/* The text of the result has the lines of all files. */
	check(out.nr_files == 1 && linked(&out, file_at(&out, 0)) &&
	      writes(file_at(&out, 0),
		     "base /srv\n"
		     "debug 1\n"
		     "site.blog {\n"
		     "\tdir /srv/x\n"
		     "\tlog {\n"
		     "\t\tlevel 3\n"
		     "\t\tmode on\n"
		     "\t}\n"
		     "}\n"
		     "site.shop {\n"
		     "\tbase /mnt\n"
		     "\tdir /mnt/x\n"
		     "\tlog {\n"
		     "\t\tlevel 3\n"
		     "\t\tmode on\n"
		     "\t}\n"
		     "\tlast 1\n"
		     "}\n"
		     "mode on\n"
		     "end 1\n"));
	/* The lines keep their places, also without the first tree. */
	arbo_release(&t);
	it = value_at(arbo_find(out.root, "site.shop.log.mode"), 0);
	check(it->lineno == 1 && !strcmp(it->file->name, D "on.arbo"));
	it = it->file->parent;
	check(it->kind == ARBO_INCLUDE && it->lineno == 7 && !it->nr_words &&
	      !it->words && !strcmp(it->file->name, D "site.arbo"));
	it = it->file->parent;
	check(it->lineno == 8 && it->file == file_at(&out, 0));
	/* An include without a path is written as the lines of its file. */
	check(writes(it, "dir /mnt/x\nlog {\n\tlevel 3\n\tmode on\n}\n"));
	check(writes(it_at(it, 0),
		     "dir /mnt/x\nlog {\n\tlevel 3\n\tmode on\n}\n"));
	arbo_release(&out);

	/* A message has the `include` lines too. */
	check(!parse_as(&t, D "f", "\ninclude off.arbo\n", &msg));
	check(arbo_eval_tree(&t, &ctx, &out) == ARBO_EDATA && !out.nr_files);
	check(said(&msg, D "off.arbo:2: unknown name 'nope'\n"
		   "  included from " D "f:2"));
	bazo_sbuf_setlen(&msg, 0);
	ctx.lookup = no_lookup;
	check(arbo_eval(arbo_find(t.root, "mode"), &ctx, &vals) ==
	      ARBO_EDATA && !vals.nr);
	check(said(&msg, D "off.arbo:2: no 'nope', line 2 of " D "off.arbo\n"
		   "  included from " D "f:2"));
	bazo_sbuf_setlen(&msg, 0);
	ctx.lookup = NULL;
	arbo_release(&t);
	/* The place is the one of the condition. */
	check(!arbo_parse_file(&t, D "cond.arbo", NULL, &msg));
	check(arbo_eval(arbo_find(t.root, "p.x"), &ctx, &vals) ==
	      ARBO_EDATA && !vals.nr);
	check(said(&msg, D "cond2.arbo:3: unknown name 'nope'\n"
		   "  included from " D "cond.arbo:2"));
	bazo_sbuf_setlen(&msg, 0);
	arbo_release(&t);
	/* Two places: the `include` lines are for the first one. */
	check(!arbo_parse_file(&t, D "one.arbo", NULL, &msg));
	check(arbo_eval_one(arbo_find(t.root, "cc"), &ctx, &words, NULL) ==
	      ARBO_EDATA && !words.nr);
	check(said(&msg, D "b.arbo:2: second value of 'cc'; the first one is "
		   "at " D "a.arbo:1\n"
		   "  included from " D "one.arbo:2"));
	arbo_release(&t);
	drop(files);
	bazo_svec_release(&words);
	arbo_values_release(&vals);
	bazo_sbuf_release(&msg);
}

/* Includes move between files that are inside each other. */
static void include_move(void)
{
	static const char *const files[] = {
		D "main.arbo", "v 1\ninclude a.arbo\nv 5\ninclude c.arbo\nv 9\n",
		D "a.arbo", "v 2\ninclude b.arbo\nv 4\n",
		D "b.arbo", "v 3\n",
		D "c.arbo", "v 6\ninclude d.arbo\nv 8\n",
		D "d.arbo", "v 7\n",
		NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *f;
	struct arbo_item *a;
	struct arbo_item *b;
	struct arbo_item *c;
	struct arbo_item *d;

	put(files);
	check(!arbo_parse_file(&t, D "main.arbo", NULL, NULL));
	f = file_at(&t, 0);
	a = arbo_first(it_at(f, 1));
	b = arbo_first(it_at(a, 1));
	c = arbo_first(it_at(f, 3));
	d = arbo_first(it_at(c, 1));
	check(sound(&t));

	/* Two levels down. The files on the disk get the same lines. */
	check(!arbo_move(c->parent, b, it_at(b, 0)));
	check(!arbo_write_file(f, f->name) && !arbo_write_file(b, b->name));
	check(same(&t, "v=[1]\nv=[2]\nv=[6]\nv=[7]\nv=[8]\nv=[3]\nv=[4]\n"
		   "v=[5]\nv=[9]\n") && sound(&t));
	/* A new line, and a line that moves, find their places there. */
	check(!add_lines(d, NULL, "v 7.5\n", NULL) &&
	      !arbo_move(it_at(a, 0), c, it_at(c, 1)));
	check(same(&t, "v=[1]\nv=[6]\nv=[2]\nv=[7]\nv=[7.5]\nv=[8]\nv=[3]\n"
		   "v=[4]\nv=[5]\nv=[9]\n") && linked(&t, f));

	/* One level up, and then to the end of the first file. */
	check(!arbo_move(d->parent, b, NULL) && linked(&t, f));
	check(same(&t, "v=[1]\nv=[6]\nv=[2]\nv=[8]\nv=[3]\nv=[7]\nv=[7.5]\n"
		   "v=[4]\nv=[5]\nv=[9]\n"));
	check(!arbo_move(b->parent, f, NULL) && linked(&t, f));
	check(!add_lines(d, it_at(d, 0), "v 6.5\n", NULL));
	check(same(&t, "v=[1]\nv=[4]\nv=[5]\nv=[9]\nv=[6]\nv=[2]\nv=[8]\n"
		   "v=[3]\nv=[6.5]\nv=[7]\nv=[7.5]\n") && linked(&t, f));
	arbo_release(&t);
	drop(files);
}

/* A place for an item: before an item of the parent, or at the end. */
struct spot {
	struct arbo_item *parent;
	struct arbo_item *before;
};

/* Add the places in an item to v, but not the ones in included files. */
static size_t spots(struct arbo_item *parent, struct spot *v, size_t n)
{
	int holds = parent->kind != ARBO_IF;
	struct arbo_item *it;

	ARBO_FOR_EACH_ITEM(it, parent) {
		if (holds) {
			v[n].parent = parent;
			v[n++].before = it;
		}
		if (it->kind == ARBO_BLOCK || it->kind == ARBO_IF ||
		    it->kind == ARBO_BRANCH)
			n = spots(it, v, n);
	}
	if (holds) {
		v[n].parent = parent;
		v[n++].before = NULL;
	}
	return n;
}

/* The node that the names at a place start from. */
static const struct arbo_node *base_of(const struct spot *s)
{
	return s->parent->kind == ARBO_BLOCK ? s->parent->node :
					       s->parent->block;
}

/* An include at each place of a file, and from there to each other place. */
static void include_places(void)
{
	static const char *const files[] = {
		D "a.arbo",
		"v a1\nif 1\n\tv a2\nendif\np.w a\ninclude b.arbo\n",
		D "b.arbo", "v b\np {\n\tw b\n}\n",
		NULL
	};
	static const char text[] =
		"v 1\n"
		"include a.arbo\n"
		"if 1\n"
		"\tv 2\n"
		"\tif 0\n"
		"\telse\n"
		"\t\tv 3\n"
		"\t\tinclude b.arbo\n"
		"\tendif\n"
		"endif\n"
		"p {\n"
		"\tw 1\n"
		"\tinclude b.arbo\n"
		"\tv 1\n"
		"}\n"
		"p.w 2\n"
		"v 4\n";
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct arbo_item *inc;
	struct spot v[32];
	size_t moved = 0;
	size_t i;
	size_t j;

	put(files);
	check(!parse_as(&t, D "f", text, NULL) && sound(&t));
	show(&t, &was);
	check(spots(file_at(&t, 0), v, 0) == 18);
	for (i = 0; i < 18; i++) {
		check(!add_lines(v[i].parent, v[i].before,
				 "include a.arbo\n", NULL) && sound(&t));
		inc = v[i].before ? arbo_prev(v[i].before) :
				    arbo_last(v[i].parent);
		for (j = 0; j < 18; j++) {
			/* The names of the lines cannot change. */
			if (base_of(&v[i]) != base_of(&v[j])) {
				check(arbo_move(inc, v[j].parent,
						v[j].before) == ARBO_EINVAL);
				continue;
			}
			check(!arbo_move(inc, v[j].parent, v[j].before) &&
			      sound(&t));
			check(!arbo_move(inc, v[i].parent, v[i].before));
			moved++;
		}
		check(sound(&t) && !arbo_remove(&t, inc) &&
		      unchanged(&t, &was));
	}
	/* 14 places are outside of the block `p`, and 4 are in it. */
	check(moved == 14 * 14 + 4 * 4);
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&was);
}

/* A program makes the files. */
static void include_build(void)
{
	static const char *const one[] = { "1" };
	/* The files that this test writes. */
	static const char *const files[] = {
		D "sub/part.arbo", "", D "sub/other part.arbo", "", NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_item *f = NULL;
	struct arbo_item *blk = NULL;
	struct arbo_item *line = NULL;
	struct arbo_item *br = NULL;
	struct arbo_item *g = NULL;
	struct arbo_item *h = NULL;
	struct arbo_item *x = NULL;
	const struct arbo_item *inc;

	check(!arbo_add_file(&t, D "main.arbo", &f));
	check(!arbo_add_value(f, NULL, "x", one, 1, NULL));
	check(!arbo_add_block(f, NULL, "a", &blk));
	check(!arbo_add_include(blk, NULL, "sub/part.arbo", &g));
	check(!arbo_add_value(g, NULL, "b", one, 1, &line));
	check(!arbo_add_include(g, line, "other part.arbo", &h));
	check(!arbo_add_comment(h, NULL, "nothing", NULL));
	/* The new file takes the lines, and its name is its path. */
	inc = g->parent;
	check(g->kind == ARBO_FILE && !strcmp(g->name, D "sub/part.arbo") &&
	      !strcmp(h->name, D "sub/other part.arbo"));
	check(inc->kind == ARBO_INCLUDE && inc->parent == blk &&
	      inc->nr_words == 1 && !strcmp(inc->words[0], "sub/part.arbo") &&
	      !inc->lineno && linked(&t, f) && t.nr_files == 1);
	check(same(&t, "x=[1]\na.b=[1]\n") &&
	      line->node == arbo_find(t.root, "a.b") && line->file == g);
	check(writes(f, "x 1\na {\n\tinclude sub/part.arbo\n}\n") &&
	      writes(g, "include \"other part.arbo\"\nb 1\n") &&
	      writes(h, "# nothing\n"));
	/* A parse of the written files gives the same tree. */
	put(files);
	check(!arbo_write_file(g, g->name) && !arbo_write_file(h, h->name));
	check(sound(&t));

	/* A path that goes up, and an absolute path. */
	check(!arbo_add_include(h, NULL, "./../x.arbo", &x) &&
	      !strcmp(x->name, D "sub/../x.arbo") &&
	      !strcmp(x->parent->words[0], "./../x.arbo"));
	check(!arbo_add_include(h, it_at(h, 0), "/abs/x.arbo", &x) &&
	      !strcmp(x->name, "/abs/x.arbo"));
	check(writes(h, "include /abs/x.arbo\n# nothing\n"
		     "include ./../x.arbo\n"));
	check(!arbo_remove(&t, it_at(h, 2)) && !arbo_remove(&t, it_at(h, 0)));
	/* A path is plain text. */
	check(!arbo_add_include(h, NULL, "a \"${x}\"", NULL) &&
	      writes(it_at(h, 1), "include \"a \\\"\\${x}\\\"\"\n") &&
	      !arbo_remove(&t, it_at(h, 1)) && sound(&t));

	/* In a branch. */
	check(!arbo_add_if(f, NULL, "0", &br) &&
	      !arbo_add_include(br, NULL, "x.arbo", &x) &&
	      !arbo_add_value(x, NULL, "x", one, 1, NULL) &&
	      linked(&t, f) && same(&t, "x=[1]\nx=[1]\na.b=[1]\n"));

	/* The arguments. */
	show(&t, &was);
	check(arbo_add_include(f, NULL, "", NULL) == ARBO_EINVAL);
	check(arbo_add_include(NULL, NULL, "x", NULL) == ARBO_EINVAL);
	check(arbo_add_include(line, NULL, "x", NULL) == ARBO_EINVAL);
	check(arbo_add_include(br->parent, NULL, "x", NULL) == ARBO_EINVAL);
	check(arbo_add_include(f, line, "x", NULL) == ARBO_EINVAL);
	/* The name of a value line or a block cannot be only `include`. */
	check(arbo_add_value(f, NULL, "include", one, 1, NULL) == ARBO_EINVAL);
	check(arbo_add_block(f, NULL, "include", NULL) == ARBO_EINVAL);
	/* An include holds only its file. */
	check(arbo_add_value(g->parent, NULL, "x", one, 1, NULL) ==
	      ARBO_EINVAL);
	check(add_lines(g->parent, NULL, "x 1\n", &msg) == ARBO_EINVAL);
	check(arbo_set_words(g->parent, one, 1) == ARBO_EINVAL);
	check(arbo_write_file(g->parent, D "x") == ARBO_EINVAL);
	check(unchanged(&t, &was) && !msg.len);
	arbo_release(&t);
	drop(files);
	bazo_sbuf_release(&was);
	bazo_sbuf_release(&msg);
}

static void include_edit(void)
{
	static const char *const files[] = {
		D "one.arbo",
		"x 1\na {\n\tinclude sub/a.arbo\n\tb 9\n}\ny 1\n",
		D "two.arbo", "x 2\ninclude sub/x.arbo\n",
		D "sub/a.arbo", "b 1\ninclude b.arbo\nb 4\n",
		D "sub/b.arbo", "# comment\nb 2\nif 1\n\tb 3\nendif\nc 1\n",
		D "sub/x.arbo", "x 3\nif 1\n\tx 4\nendif\n",
		D "join.arbo",
		"if 1\n\tinclude sub/join.arbo\nendif\n"
		"if 1\n\tinclude sub/join.arbo\n"
		"\tif 1\n\t\tz 9\n\tendif\nendif\n",
		D "sub/join.arbo",
		"p {\n\tz 1\n}\np {\n\tz 2\n}\nif 1\n\tz 3\nendif\n",
		NULL
	};
	struct arbo t = ARBO_INIT(t);
	struct arbo other = ARBO_INIT(other);
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct arbo_item *f;
	struct arbo_item *g;
	struct arbo_item *a;
	struct arbo_item *b;
	struct arbo_item *x;
	struct arbo_item *line;
	struct arbo_item *br = NULL;
	const struct arbo_node *n;

	put(files);
	check(!arbo_parse_file(&t, D "one.arbo", NULL, NULL) &&
	      !arbo_parse_file(&t, D "two.arbo", NULL, NULL) &&
	      !parse(&other, "x 1\n", NULL));
	f = file_at(&t, 0);
	g = file_at(&t, 1);
	a = it_at(it_at(f, 1), 0);
	b = it_at(it_at(a, 0), 1);
	x = it_at(g, 1);
	n = arbo_find(t.root, "a.b");
	check(same(&t, "x=[1]\nx=[2]\nx=[3]\nx=[4]\na.b=[1]\na.b=[2]\n"
		   "a.b=[3]\na.b=[4]\na.b=[9]\na.c=[1]\ny=[1]\n") &&
	      sound(&t));

	/* A new line of an included file is at its place in the node. */
	line = value_at(n, 2);
	check(!add_lines(line->parent, line, "b 2.5\n", NULL) &&
	      linked(&t, f) && value_at(n, 3) == line &&
	      !strcmp(value_at(n, 2)->words[0], "2.5"));
	check(!arbo_remove(&t, value_at(n, 2)) && sound(&t));

	/* An include moves with its file, and the lines keep their places. */
	check(!arbo_add_if(a->parent, a, "1", &br) &&
	      !arbo_move(a, br, NULL) && sound(&t));
	check(writes(f, "x 1\na {\n\tif 1\n\t\tinclude sub/a.arbo\n\tendif\n"
		     "\tb 9\n}\ny 1\n") && value_at(n, 2) == line);
	check(a->lineno == 3 && line->lineno == 4 && line->file == it_at(b, 0));
	check(!arbo_move(a, br->parent->parent, NULL) && sound(&t) &&
	      !strcmp(value_at(n, 0)->words[0], "9") && value_at(n, 3) == line);
	/* To another file. The path stays: it is in the same directory. */
	check(!arbo_move(x, f, it_at(f, 0)) && sound(&t));
	check(x->file == f && !x->lineno && it_at(x, 0)->file == it_at(x, 0) &&
	      it_at(it_at(x, 0), 1)->lineno == 2 &&
	      it_at(it_at(x, 0), 1)->file == it_at(x, 0));
	check(same(&t, "x=[3]\nx=[4]\nx=[1]\nx=[2]\na.b=[9]\na.b=[1]\n"
		   "a.b=[2]\na.b=[3]\na.b=[4]\na.c=[1]\ny=[1]\n"));
	/* A line moves into an included file and out of it. */
	line = it_at(f, 1);
	check(!arbo_move(line, it_at(x, 0), it_at(it_at(x, 0), 1)) &&
	      line->file == it_at(x, 0) && !line->lineno && linked(&t, f));
	check(writes(it_at(x, 0), "x 3\nx 1\nif 1\n\tx 4\nendif\n") &&
	      same(&t, "x=[3]\nx=[1]\nx=[4]\nx=[2]\na.b=[9]\na.b=[1]\n"
		   "a.b=[2]\na.b=[3]\na.b=[4]\na.c=[1]\ny=[1]\n"));
	check(!arbo_move(line, f, NULL) && line->file == f && sound(&t));

	/* What cannot change. */
	show(&t, &was);
	/* The file of an include moves and goes only with its include. */
	check(arbo_move(it_at(x, 0), g, NULL) == ARBO_EINVAL);
	check(arbo_remove(&t, it_at(x, 0)) == ARBO_EINVAL);
	/* An include cannot go into its own file, or hold a line. */
	check(arbo_move(x, it_at(x, 0), NULL) == ARBO_EINVAL);
	check(arbo_move(a, it_at(b, 0), NULL) == ARBO_EINVAL);
	check(arbo_move(line, x, NULL) == ARBO_EINVAL);
	/* The names in the file of `b` start from another node. */
	check(arbo_move(line, it_at(b, 0), NULL) == ARBO_EINVAL);
	/* An item in an included file is in the tree of this file. */
	check(arbo_remove(&other, b) == ARBO_EINVAL);
	check(arbo_remove(&other, value_at(n, 2)) == ARBO_EINVAL);
	check(unchanged(&t, &was));

	/* An include goes with its file, and with the nodes of its lines. */
	check(!arbo_remove(&t, value_at(n, 2)) && linked(&t, f) &&
	      same(&t, "x=[3]\nx=[4]\nx=[1]\nx=[2]\na.b=[9]\na.b=[1]\n"
		   "a.b=[3]\na.b=[4]\na.c=[1]\ny=[1]\n"));
	check(!arbo_remove(&t, b) && !arbo_remove(&t, x) && linked(&t, f) &&
	      same(&t, "a.b=[9]\na.b=[1]\na.b=[4]\ny=[1]\nx=[1]\nx=[2]\n"));
	arbo_release(&t);

	/* arbo_simplify() changes one file. */
	check(!arbo_parse_file(&t, D "join.arbo", NULL, NULL));
	f = file_at(&t, 0);
	arbo_simplify(f);
	check(writes(f, "if 1\n\tinclude sub/join.arbo\n"
		     "\tinclude sub/join.arbo\n\tz 9\nendif\n") && sound(&t));
	check(same(&t, "p.z=[1]\np.z=[2]\np.z=[1]\np.z=[2]\nz=[3]\nz=[3]\n"
		   "z=[9]\n"));
	g = it_at(it_at(it_at(it_at(f, 0), 0), 1), 0);
	arbo_simplify(g);
	/* The `if` around the include is in another file, so this one stays. */
	check(writes(g, "p {\n\tz 1\n\tz 2\n}\nif 1\n\tz 3\nendif\n") &&
	      linked(&t, f));
	arbo_release(&t);
	arbo_release(&other);
	drop(files);
	bazo_sbuf_release(&was);
}

/* arbo_simplify() moves includes, but it changes only one file. */
static void include_simplify(void)
{
	static const char *const files[] = {
		D "sub/part.arbo",
		"p {\n\tz 1\n}\np {\n\tz 2\n}\nif ${A}\n\tz 3\nendif\n",
		NULL
	};
	static const char part[] =
		"p {\n\tz 1\n\tz 2\n}\nif ${A}\n\tz 3\nendif\n";
	struct arbo t = ARBO_INIT(t);
	struct arbo_item *f;
	struct arbo_item *g;

	put(files);
	check(!parse_as(&t, D "f",
			"p {\n\tz 8\n}\n"
			"p {\n\tinclude sub/part.arbo\n}\n"
			"if ${A}\n\tinclude sub/part.arbo\nendif\n"
			"if ${A}\n\tz 9\nendif\n", NULL));
	f = file_at(&t, 0);
	g = it_at(it_at(it_at(it_at(f, 2), 0), 0), 0);
	arbo_simplify(f);
	check(writes(f, "p {\n\tz 8\n\tinclude sub/part.arbo\n}\n"
		     "if ${A}\n\tinclude sub/part.arbo\n\tz 9\nendif\n") &&
	      writes(g, files[1]) && sound(&t));
	check(same(&t, "p.z=[8]\np.z=[3]\np.z=[1]\np.z=[2]\np.p.z=[1]\n"
		   "p.p.z=[2]\nz=[3]\nz=[9]\n"));
	/*
	 * The `if` of the file stays, also under the same condition: the
	 * file can have another `include`.
	 */
	arbo_simplify(g);
	check(writes(g, part) && linked(&t, f));
	arbo_release(&t);

	/* Two statements with more branches: the lines change places. */
	check(!parse_as(&t, D "f",
			"if ${A}\n\tinclude sub/part.arbo\nelse\n\tz 5\nendif\n"
			"if ${A}\n\tz 6\nelse\n\tinclude sub/part.arbo\n"
			"endif\n", NULL));
	f = file_at(&t, 0);
	check(same(&t, "p.z=[1]\np.z=[2]\np.z=[1]\np.z=[2]\nz=[3]\nz=[5]\n"
		   "z=[6]\nz=[3]\n"));
	arbo_simplify(f);
	check(writes(f, "if ${A}\n\tinclude sub/part.arbo\n\tz 6\nelse\n"
		     "\tz 5\n\tinclude sub/part.arbo\nendif\n") && sound(&t));
	check(same(&t, "p.z=[1]\np.z=[2]\np.z=[1]\np.z=[2]\nz=[3]\nz=[6]\n"
		   "z=[5]\nz=[3]\n"));
	arbo_release(&t);
	drop(files);
}

static void nomem_include(void)
{
	static const char *const files[] = {
		D "main.arbo",
		"x 1\na.b {\n\tinclude part.arbo\n}\ninclude \"b/c d.arbo\"\n",
		/* These two include each other. */
		D "sub/part.arbo", "include ../sub/more.arbo\ny ${A}\n",
		D "sub/more.arbo", "z 1 2\ninclude part.arbo\n",
		D "b/c d.arbo", "if ${A}\n\tw 1\nelse\n\tw 2\nendif\n",
		D "bad.arbo", "x 1\ninclude bad2.arbo\n",
		D "bad2.arbo", "include bad3.arbo\n",
		D "bad3.arbo", "w 1\nw \"\n",
		D "gone.arbo", "include gone2.arbo\n",
		NULL
	};
	static const char *const dirs[] = { D "missing", D "sub", NULL };
	/* Two files with an error, and the messages. */
	static const char *const wrong[][2] = {
		{ D "bad.arbo",
		  D "bad3.arbo:2: '\"' without the closing '\"'\n"
		  "  included from " D "bad2.arbo:1\n"
		  "  included from " D "bad.arbo:2" },
		{ D "gone.arbo",
		  D "gone.arbo:1: cannot read 'gone2.arbo': "
		  "No such file or directory" }
	};
	struct arbo t = ARBO_INIT(t);
	struct arbo out = ARBO_INIT(out);
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_item *f;
	struct arbo_item *g = NULL;
	int err;
	int i;
	int n;

	put(files);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_parse_file(&t, D "main.arbo", dirs, &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !t.nr_files &&
		      t.root == &arbo_empty);
	}
	check(n > 30 && n < 1000 && sound_in(&t, dirs));
	check(same(&t, "x=[1]\na.b.z=[1][2]\na.b.y=?\nw=[1]\nw=[2]\n"));

	/* New lines in a tree with nodes. */
	f = file_at(&t, 0);
	show(&t, &was);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_parse_items(f, it_at(f, 1),
				       "u 1\ninclude part.arbo\n", 22, dirs,
				       &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && unchanged(&t, &was));
	}
	check(n > 20 && n < 1000 && f->nr_items == 5 && sound_in(&t, dirs));

	/* The message of an error in an included file. */
	for (i = 0; i < 2; i++) {
		for (n = 1; n < 1000; n++) {
			test_fail_alloc(n);
			err = arbo_parse_file(&t, wrong[i][0], NULL, &msg);
			test_fail_alloc(0);
			if (err != ARBO_ENOMEM)
				break;
			check(!msg.len && t.nr_files == 1);
			/* The next round needs the memory again. */
			bazo_sbuf_release(&msg);
		}
		check(n > 10 && n < 1000 && err == ARBO_EDATA &&
		      said(&msg, wrong[i][1]) && t.nr_files == 1);
		bazo_sbuf_release(&msg);
	}

	/* An evaluation. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &ctx, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !out.nr_files &&
		      out.root == &arbo_empty);
	}
	check(n > 30 && n < 1000 && linked(&out, file_at(&out, 0)) &&
	      same(&out, "x=[1]\nu=[1]\nz=[1][2]\ny=[1]\na.b.z=[1][2]\n"
		   "a.b.y=[1]\nw=[1]\n"));

	/* An include that a program adds. */
	bazo_sbuf_setlen(&was, 0);
	show(&t, &was);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_add_include(f, it_at(f, 0), "n.arbo", &g);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !g && unchanged(&t, &was));
	}
	check(n > 3 && n < 1000 && it_at(f, 0) == g->parent && linked(&t, f));
	arbo_release(&t);
	arbo_release(&out);
	drop(files);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&was);
}

void test_arbo(void)
{
	test("arbo/errors", errors);
	test("arbo/empty", empty);
	test("arbo/values", values);
	test("arbo/names", names);
	test("arbo/blocks", blocks);
	test("arbo/text_lines", text_lines);
	test("arbo/line_ends", line_ends);
	test("arbo/syntax", syntax);
	test("arbo/escapes", escapes);
	test("arbo/undo", undo);
	test("arbo/conditions", conditions);
	test("arbo/lazy", lazy);
	test("arbo/expressions", expressions);
	test("arbo/lookups", lookups);
	test("arbo/context", context);
	test("arbo/config", config);
	test("arbo/scopes", scopes);
	test("arbo/default_lookup", default_lookup);
	test("arbo/prefixes", prefixes);
	test("arbo/own_lookup", own_lookup);
	test("arbo/instances", instances);
	test("arbo/parents", parents);
	test("arbo/asks", asks);
	test("arbo/eval_node", eval_node);
	test("arbo/eval_tree", eval_tree);
	test("arbo/items", items);
	test("arbo/lists", lists);
	test("arbo/write", write);
	test("arbo/blanks", blanks);
	test("arbo/build", build);
	test("arbo/edit", edit);
	test("arbo/order", order);
	test("arbo/search", search);
	test("arbo/keys", keys);
	test("arbo/move", move);
	test("arbo/fragments", fragments);
	test("arbo/simplify", simplify);
	test("arbo/simplify_rows", simplify_rows);
	test("arbo/nomem_parse", nomem_parse);
	test("arbo/nomem_eval", nomem_eval);
	test("arbo/nomem_edit", nomem_edit);
	test("arbo/file", file);
	test("arbo/include", include);
	test("arbo/include_again", include_again);
	test("arbo/include_self", include_self);
	test("arbo/include_if", include_if);
	test("arbo/include_dirs", include_dirs);
	test("arbo/include_errors", include_errors);
	test("arbo/include_depth", include_depth);
	test("arbo/include_ifs", include_ifs);
	test("arbo/include_eval", include_eval);
	test("arbo/include_move", include_move);
	test("arbo/include_places", include_places);
	test("arbo/include_build", include_build);
	test("arbo/include_edit", include_edit);
	test("arbo/include_simplify", include_simplify);
	test("arbo/nomem_include", nomem_include);
}
