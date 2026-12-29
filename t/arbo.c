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
static struct arbo_line *value_at(const struct arbo_node *n, size_t i)
{
	struct arbo_line *line;

	ARBO_FOR_EACH_VALUE(line, n)
		if (!i--)
			return line;
	return NULL;
}

/* The block with the number i of a node, counted from 0, or NULL. */
static struct arbo_line *block_at(const struct arbo_node *n, size_t i)
{
	struct arbo_line *line;

	ARBO_FOR_EACH_BLOCK(line, n)
		if (!i--)
			return line;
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
	{ "a.^*.b", { "8" } },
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

/* The message for a `*` that is only a part of a name. */
#define STARS "'*' and '**' must be whole name levels in '${}'"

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

/* The items of a text, and their nodes. */
struct tree {
	struct arbo_item *items;
	struct arbo_node *root;
};

#define TREE_INIT { NULL, NULL }

static void release(struct tree *t)
{
	arbo_free_items(t->items);
	arbo_free_nodes(t->root);
	t->items = NULL;
	t->root = NULL;
}

/* Make the nodes again: a change of the items does not change them. */
static struct arbo_node *nodes(struct tree *t)
{
	arbo_free_nodes(t->root);
	t->root = NULL;
	check(!arbo_expand_items(t->items, NULL, &t->root, NULL));
	return t->root;
}

/* Make the nodes of new items. On an error, the tree is empty. */
static int add_nodes(struct tree *t, int err, const char *const *dirs,
		     struct bazo_sbuf *msg)
{
	if (!err)
		err = arbo_expand_items(t->items, dirs, &t->root, msg);
	if (err)
		release(t);
	return err;
}

/* Parse a text. The tree is empty before. */
static int parse_in(struct tree *t, const char *name, const char *buf,
		    size_t len, const char *const *dirs, struct bazo_sbuf *msg)
{
	return add_nodes(t, arbo_parse_text(name, buf, len, NULL, &t->items,
					    msg), dirs, msg);
}

/* Read a file and parse it. The tree is empty before. */
static int parse_file(struct tree *t, const char *path,
		      const char *const *dirs, struct bazo_sbuf *msg)
{
	return add_nodes(t, arbo_parse_file(path, NULL, &t->items, msg), dirs,
			 msg);
}

/* Parse only the lines in a node of a text, as the file "f". */
static int scan_node(const char *text, const char *node, struct arbo_item **out,
		     struct bazo_sbuf *msg)
{
	return arbo_parse_text("f", text, strlen(text), node, out, msg);
}

/* Parse text as the file `name`, only into items. */
static int scan(const char *name, const char *text, struct arbo_item **out,
		struct bazo_sbuf *msg)
{
	return arbo_parse_text(name, text, strlen(text), NULL, out, msg);
}

/* Parse text as the file `name`. */
static int parse_as(struct tree *t, const char *name, const char *text,
		    struct bazo_sbuf *msg)
{
	return parse_in(t, name, text, strlen(text), NULL, msg);
}

/* Parse text as the file "f". */
static int parse(struct tree *t, const char *text, struct bazo_sbuf *msg)
{
	return parse_as(t, "f", text, msg);
}

/* Add the lines of text at a place of the items. */
static int add_lines(struct arbo_item *parent, struct arbo_item *before,
		     const char *text, struct bazo_sbuf *msg)
{
	return arbo_add_items(parent, before, text, strlen(text), msg);
}

/*
 * Add the text form of a node and the nodes under it: "path=[word][word]"
 * for a value line, "path=?" for a value line with a lookup, and "path"
 * for a node without value lines and without children.
 */
static void dump(const struct arbo_node *n, struct bazo_sbuf *sb)
{
	const struct arbo_line *line;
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

/* Is `want` the text form of the nodes? */
static int has(const struct arbo_node *root, const char *want)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok;

	check(!bazo_sbuf_addstr(&sb, ""));
	if (root)
		dump(root, &sb);
	ok = root && !strcmp(sb.buf, want);
	if (!ok)
		printf("# the tree is:\n%s# end of the tree\n", sb.buf);
	bazo_sbuf_release(&sb);
	return ok;
}

/* The same for the nodes of the items, as they are now. */
static int same(struct tree *t, const char *want)
{
	return has(nodes(t), want);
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

/* Add the place of a line: its file, the `include` lines and its number. */
static void show_place(const struct arbo_line *line, struct bazo_sbuf *sb)
{
	const struct arbo_file *f;

	check(!bazo_sbuf_addf(sb, "%s:%lu", line->file->name,
			      (unsigned long)line->lineno));
	for (f = line->file; f->from; f = f->from)
		check(!bazo_sbuf_addf(sb, "<%s:%lu", f->from->name,
				      (unsigned long)f->lineno));
}

/*
 * Add each node with its value lines and blocks, in their order. A line
 * without a number is an item that a program added, so `places` is 0 for a
 * tree with such items.
 */
static void show_node(const struct arbo_node *n, int places,
		      struct bazo_sbuf *sb)
{
	const struct arbo_line *line;
	const struct arbo_node *child;
	size_t i;

	check(!arbo_path(n, sb) && !bazo_sbuf_addch(sb, '\n'));
	/* Each list is whole, and it has as many entries as its number says. */
	check(list_ok(&n->values, n->nr_values) &&
	      list_ok(&n->blocks, n->nr_blocks) &&
	      list_ok(&n->children, n->nr_children));
	ARBO_FOR_EACH_VALUE(line, n) {
		check(!bazo_sbuf_addstr(sb, " v "));
		if (places)
			show_place(line, sb);
		check(!line->words || !line->words[line->nr_words]);
		for (i = 0; i < line->nr_words; i++)
			check(!bazo_sbuf_addf(sb, " [%s]", line->words[i]));
		check(!bazo_sbuf_addf(sb, "%s%s\n", line->words ? "" : " ?",
				      line->branch ? " if" : ""));
	}
	ARBO_FOR_EACH_BLOCK(line, n) {
		check(!bazo_sbuf_addstr(sb, " b "));
		if (places)
			show_place(line, sb);
		check(!bazo_sbuf_addf(sb, "%s\n", line->branch ? " if" : ""));
	}
	/* Each node has a line, or a node under it has one. */
	check(!n->parent || n->nr_values || n->nr_blocks || n->nr_children);
	check(n->index.nr == n->nr_children);
	ARBO_FOR_EACH_CHILD(child, n) {
		check(child->parent == n);
		check(arbo_child(n, child->name) == child);
		show_node(child, places, sb);
	}
}

/* Add the text of the items, and the nodes that they give. */
static void show(struct tree *t, struct bazo_sbuf *sb)
{
	check(!arbo_write(t->items, sb));
	check(!bazo_sbuf_addstr(sb, "== nodes\n"));
	show_node(nodes(t), 0, sb);
}

/* Are the pointers of an item right, and of the items in it? */
static int linked(const struct arbo_item *it)
{
	const struct arbo_item *p = it->parent;
	const struct arbo_item *x;
	int ok;

	/* The list of the items in it is whole. */
	if (!list_ok(&it->items, it->nr_items))
		return 0;
	ARBO_FOR_EACH_ITEM(x, it)
		if (x->parent != it)
			return 0;
	if (!p)
		ok = it->kind == ARBO_FILE && it->file == it;
	else
		ok = it->file == p->file && it->kind != ARBO_FILE &&
		     (it->kind == ARBO_BRANCH) == (p->kind == ARBO_IF);
	if (it->kind == ARBO_VALUE || it->kind == ARBO_BLOCK)
		ok = ok && it->name;
	if (it->kind == ARBO_IF) {
		/* Only the last branch can be `else`. */
		ok = ok && it->nr_items;
		ARBO_FOR_EACH_ITEM(x, it)
			ok = ok && (x->expr || !arbo_next(x));
	}
	if (it->kind == ARBO_VALUE || it->kind == ARBO_COMMENT ||
	    it->kind == ARBO_BLANK || it->kind == ARBO_INCLUDE)
		ok = ok && !it->nr_items;
	ARBO_FOR_EACH_ITEM(x, it) {
		ok = ok && linked(x);
		if (!ok)
			break;
	}
	return ok;
}

/*
 * Are the items sound? They are when the parse of their written text gives
 * the same text and the same nodes, with the same lines in the same order.
 */
static int sound(struct tree *t)
{
	struct tree t2 = TREE_INIT;
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	int ok;

	ok = linked(t->items) && !arbo_write(t->items, &a) &&
	     !parse_in(&t2, t->items->name, a.buf, a.len, NULL, NULL);
	bazo_sbuf_setlen(&a, 0);
	show(t, &a);
	if (ok)
		show(&t2, &b);
	ok = ok && !strcmp(a.buf, b.buf);
	if (!ok)
		printf("# the tree is:\n%s# its parse is:\n%s# end\n", a.buf,
		       b.buf);
	release(&t2);
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
	return ok;
}

/* Is `want` the text that arbo_write_nodes() gives for the final tree? */
static int prints(const struct arbo_node *root, const char *want)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int ok;

	check(!bazo_sbuf_addstr(&sb, ""));
	ok = root && !arbo_write_nodes(root, &sb) && !strcmp(sb.buf, want);
	if (!ok)
		printf("# the text is:\n%s# end of the text\n", sb.buf);
	bazo_sbuf_release(&sb);
	return ok;
}

/*
 * Is a final tree sound? Every line has its words and no condition, and the
 * parse of the written text gives the same nodes.
 */
static int final(const struct arbo_node *root)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	int ok;

	ok = root && !arbo_write_nodes(root, &text) &&
	     !parse_in(&t, "f", text.buf, text.len, NULL, NULL);
	if (ok) {
		dump(root, &a);
		dump(t.root, &b);
		ok = !strcmp(a.buf, b.buf) && prints(t.root, text.buf);
		bazo_sbuf_setlen(&a, 0);
		show_node(root, 1, &a);
		ok = ok && !strstr(a.buf, " ?\n") && !strstr(a.buf, " if\n");
	}
	if (!ok)
		printf("# the tree is:\n%s# its parse is:\n%s# end\n", a.buf,
		       b.buf);
	release(&t);
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
	bazo_sbuf_release(&text);
	return ok;
}

/* Are the items and their nodes the same as when show() filled `was`? */
static int unchanged(struct tree *t, const struct bazo_sbuf *was)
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

/* Does the text parse, and is `want` the text form of its tree? */
static int parses(const char *text, const char *want)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, &msg) && said(&msg, "") && same(&t, want) &&
	     sound(&t);
	release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/*
 * Is the text of the file `name` an error with the message `want`, and no
 * tree?
 */
static int bad_as(const char *name, const char *text, const char *want)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = parse_as(&t, name, text, &msg) == ARBO_EDATA &&
	     said(&msg, want) && !t.items && !t.root;
	release(&t);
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
	struct tree t = TREE_INIT;
	struct tree t2 = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, &msg) && said(&msg, "") &&
	     writes(t.items, want) && sound(&t) &&
	     !parse(&t2, want, &msg) && writes(t2.items, want);
	release(&t);
	release(&t2);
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
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(fn, data, &msg);
	int ok;

	ok = !parse(&t, text, &msg) && !arbo_eval_nodes(t.root, &ctx, &out) &&
	     said(&msg, "") && has(out, want) && final(out);
	if (!ok && msg.len)
		printf("# the message is: %s\n", msg.buf);
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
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
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(fn, data, &msg);
	int ok;

	ok = !parse(&t, text, &msg) &&
	     arbo_eval_nodes(t.root, &ctx, &out) == ARBO_EDATA &&
	     said(&msg, want) && !out;
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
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
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	const struct arbo_node *r;
	int res = -1;

	check(!bazo_sbuf_addf(&sb, "if %s\nr 1\nelse\nr 0\nendif\n", expr));
	if (!parse(&t, sb.buf, NULL) && !arbo_eval_nodes(t.root, &ctx, &out)) {
		r = arbo_find(out, "r");
		if (r && r->nr_values == 1 && value_at(r, 0)->nr_words == 1)
			res = !strcmp(value_at(r, 0)->words[0], "1");
	}
	/* The written expression means the same. */
	if (res >= 0)
		check(sound(&t));
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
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
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct arbo_item *file = NULL;

	/* A file without lines gives a root without children. */
	check(!parse_in(&t, "f", NULL, 0, NULL, NULL));
	check(t.items->kind == ARBO_FILE && !strcmp(t.items->name, "f") &&
	      !t.items->nr_items && writes(t.items, "") && sound(&t));
	check(t.root && !t.root->name[0] && !t.root->parent &&
	      !t.root->nr_children && !t.root->nr_values &&
	      !t.root->nr_blocks && has(t.root, ""));
	check(!arbo_find(t.root, "a") && !arbo_child(t.root, "a"));
	check(!arbo_eval(t.root, &ctx, &vals) && !vals.nr);
	check(!arbo_eval_nodes(t.root, &ctx, &out) && has(out, "") &&
	      prints(out, "") && !out->parent && !out->nr_children);
	check(parses("\n\n# only a comment\n \t\n", ""));
	/* The same without a text. */
	check(!arbo_new_items("f", &file) && file->kind == ARBO_FILE &&
	      !strcmp(file->name, "f") && !file->nr_items && !file->parent &&
	      writes(file, ""));
	/* There is nothing to free. */
	arbo_free_items(NULL);
	arbo_free_nodes(NULL);
	arbo_free_items(file);
	arbo_free_nodes(out);
	release(&t);
	arbo_values_release(&vals);
}

static void values(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const struct arbo_item *it;
	const struct arbo_line *line;
	const struct arbo_node *n;

	check(!parse(&t, "src a.c\tb.c  \n  name\nsrc c.c\n", NULL));
	check(same(&t, "src=[a.c][b.c]\nsrc=[c.c]\nname=\n"));
	n = arbo_find(t.root, "src");
	check(n && !strcmp(n->name, "src") && n->parent == t.root);
	check(n && n->nr_values == 2 && !n->nr_blocks && !n->nr_children);
	line = n ? value_at(n, 1) : NULL;
	check(line && !strcmp(line->file->name, "f") && line->lineno == 3 &&
	      !line->file->from && !line->file->lineno);
	check(line && line->nr_words == 1 && !strcmp(line->words[0], "c.c") &&
	      !line->words[1] && !line->is_text);
	/* The lines of the file, in their order. */
	it = it_at(t.items, 2);
	check(t.items->nr_items == 3 && it_at(t.items, 0)->lineno == 1 &&
	      it_at(t.items, 1)->lineno == 2 && it->lineno == 3 &&
	      it->parent == t.items && it->file == t.items);
	check(it->kind == ARBO_VALUE && !strcmp(it->name, "src") &&
	      !it->comment && !it->is_text && it->nr_words == 1 &&
	      !strcmp(it->words[0], "c.c") && !it->words[1]);
	/* A name alone is a value without words. */
	it = it_at(t.items, 1);
	check(it->words && !it->nr_words && !it->words[0]);
	line = value_at(arbo_find(t.root, "name"), 0);
	check(line->words && !line->nr_words && !line->words[0]);
	release(&t);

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
	check(!parse_in(&t, "f", "a b${x}", 4, NULL, NULL) &&
	      same(&t, "a=[b$]\n"));
	release(&t);
	check(parse_in(&t, "g", "c \"${x}\"", 4, NULL, &msg) == ARBO_EDATA &&
	      said(&msg, "g:1: '\"' without the closing '\"'"));
	release(&t);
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
	struct tree t = TREE_INIT;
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
	check(!strcmp(it_at(t.items, 1)->name, "uart.0.baud") &&
	      !strcmp(it_at(t.items, 2)->name, "_n1_"));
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
	release(&t);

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
		release(&t);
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
	release(&t);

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
	check(!strcmp(it_at(t.items, 0)->name, "if.x") &&
	      !strcmp(it_at(t.items, 1)->name, "endif.else"));
	bazo_sbuf_setlen(&sb, 0);
	check(n && !arbo_path(n, &sb) && !strcmp(sb.buf, "if"));
	release(&t);
	bazo_sbuf_release(&sb);
}

static void blocks(void)
{
	struct tree t = TREE_INIT;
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
	check(a && a->nr_blocks == 1 && block_at(a, 0)->lineno == 1 &&
	      !block_at(a, 0)->nr_words && !block_at(a, 0)->words &&
	      !strcmp(block_at(a, 0)->file->name, "f"));
	check(b && b->nr_blocks == 1 && block_at(b, 0)->lineno == 3);
	/* The block holds its lines, and the file holds the block. */
	it = it_at(t.items, 0);
	check(t.items->nr_items == 2 && it->kind == ARBO_BLOCK &&
	      !strcmp(it->name, "a") && it->nr_items == 3 &&
	      !it->words && !it->nr_words);
	it = it_at(it, 1);
	check(it->kind == ARBO_BLOCK && !strcmp(it->name, "b.c") &&
	      it->parent == it_at(t.items, 0) && it->nr_items == 1 &&
	      it_at(it, 0)->lineno == 4);
	release(&t);
}

static void text_lines(void)
{
	struct tree t = TREE_INIT;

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
	check(it_at(t.items, 0)->is_text &&
	      !it_at(t.items, 1)->is_text &&
	      !it_at(t.items, 2)->is_text);
	check(it_at(t.items, 0)->nr_words == 1 &&
	      it_at(t.items, 1)->lineno == 3);
	release(&t);
}

static void line_ends(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;

	check(parses("a 1\r\nb {\r\n\tc 2\r\n}\r\nt\r\n| x\r\n",
		     "a=[1]\nb.c=[2]\nt=[x]\n"));
	check(parses("\xEF\xBB\xBF" "a 1\n", "a=[1]\n"));
	check(parses("a 1", "a=[1]\n"));
	/* Only a CR before a LF is removed. */
	check(parses("a 1\r", "a=[1\r]\n"));
	check(parses("a 1\rb\n", "a=[1\rb]\n"));
	/* A NUL byte is an error, also in a comment and in a text line. */
	check(parse_in(&t, "f", "a 1\nb \0 2\n", 10, NULL, &msg) ==
	      ARBO_EDATA);
	check(said(&msg, "f:2: NUL byte") && !t.items && !t.root);
	bazo_sbuf_setlen(&msg, 0);
	check(parse_in(&t, "f", "a\n| \0\n", 6, NULL, &msg) == ARBO_EDATA);
	check(said(&msg, "f:2: NUL byte"));
	bazo_sbuf_setlen(&msg, 0);
	check(parse_in(&t, "f", "# \0\n", 4, NULL, &msg) == ARBO_EDATA);
	check(said(&msg, "f:1: NUL byte"));
	release(&t);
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
	/* A `.` can stand at the start, and a `^` only before a level. */
	check(bad("a ${.}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${^}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${^^}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${..a}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${^.a}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${.a.}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a.^}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a.^.b}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a^}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${a^b}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${^a^}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${*^b}\n", "f:1: unexpected '^'" NOT_IN_NAME));
	check(bad("a ${^ a}\n", "f:1: unexpected space" NOT_IN_NAME));
	check(bad("a ${^\n", "f:1: '${' without '}'"));
	check(bad("a ${.", "f:1: '${' without '}'"));
	check(bad("if ${^}\nendif\n", "f:1: empty name level in '${}'"));
	/* A `*` is a whole level. */
	check(bad("a ${*b}\n", "f:1: " STARS));
	check(bad("a ${b*}\n", "f:1: " STARS));
	check(bad("a ${b.***.c}\n", "f:1: " STARS));
	check(bad("a ${**b}\n", "f:1: " STARS));
	check(bad("a ${*b*}\n", "f:1: " STARS));
	check(bad("if ${.^b*c.d}\nendif\n", "f:1: " STARS));
	check(bad("a ${*.}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${* }\n", "f:1: unexpected space" NOT_IN_NAME));
	check(bad("a ${*\n", "f:1: '${' without '}'"));
	/* Only a lookup has a `*` or a `^`. */
	check(bad("*.a 1\n", "f:1: unexpected '*' at the start of the line"));
	check(bad("a.* 1\n", "f:1: '.' without a name level after it"));
	check(bad("a.^b 1\n", "f:1: '.' without a name level after it"));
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

/* After an error, there are no items and no nodes. */
static void undo(void)
{
	/* The error is in line 9, after nodes, lines and conditions. */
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
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_item *items = NULL;
	struct arbo_node *root = NULL;

	check(scan("g", text, &items, &msg) == ARBO_EDATA && !items);
	check(said(&msg, "g:9: '\"' without the closing '\"'"));
	bazo_sbuf_setlen(&msg, 0);
	/* The items are right, but the nodes need a file that is not there. */
	check(!scan("g", "a.b 1\na {\n\tinclude no.arbo\n}\n", &items,
		    &msg));
	check(arbo_expand_items(items, NULL, &root, &msg) == ARBO_EDATA &&
	      !root);
	check(said(&msg, "g:3: cannot read 'no.arbo': "
		   "No such file or directory"));
	check(writes(items, "a.b 1\na {\n\tinclude no.arbo\n}\n"));
	/* Only a file has nodes. */
	check(arbo_expand_items(it_at(items, 1), NULL, &root, NULL) ==
	      ARBO_EINVAL && !root);
	arbo_free_items(items);
	bazo_sbuf_release(&msg);
}

/* The three trees have nothing in common. */
static void standalone(void)
{
	static const char text[] =
		"x 1\n"
		"if ${x} == 1\n"
		"\ta {\n"
		"\t\tb ${x} \"y z\"\n"
		"\t}\n"
		"else\n"
		"\ta.c 2\n"
		"endif\n";
	static const char want[] = "x 1\na.b 1 \"y z\"\n";
	static const char *const two[] = { "2" };
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, NULL);
	struct arbo_item *items = NULL;
	struct arbo_node *n1 = NULL;
	struct arbo_node *n2 = NULL;
	struct arbo_node *n3 = NULL;
	struct arbo_node *out = NULL;
	struct arbo_node *out2 = NULL;
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	const struct arbo_line *line;

	/* Two node trees from the same items are the same. */
	check(!scan("f", text, &items, NULL));
	check(!arbo_expand_items(items, NULL, &n1, NULL));
	check(!arbo_expand_items(items, NULL, &n2, NULL));
	show_node(n1, 1, &a);
	show_node(n2, 1, &b);
	check(n1 != n2 && !strcmp(a.buf, b.buf));
	check(writes(items, text));

	/* A change of the items does not change the nodes. */
	check(!arbo_set_words(it_at(items, 0), two, 1));
	check(!arbo_set_expr(it_at(it_at(items, 1), 0), "0"));
	check(!arbo_remove(it_at(it_at(it_at(items, 1), 0), 0)));
	check(!arbo_expand_items(items, NULL, &n3, NULL));
	bazo_sbuf_setlen(&b, 0);
	show_node(n1, 1, &b);
	check(!strcmp(a.buf, b.buf));
	arbo_free_items(items);

	/* The nodes work without the items, and without other nodes. */
	arbo_free_nodes(n1);
	bazo_sbuf_setlen(&b, 0);
	show_node(n2, 1, &b);
	check(!strcmp(a.buf, b.buf));
	check(!arbo_eval_nodes(n2, &ctx, &out) && prints(out, want));
	check(!arbo_eval_nodes(n2, &ctx, &out2) && prints(out2, want));
	bazo_sbuf_setlen(&b, 0);
	show_node(n2, 1, &b);
	check(!strcmp(a.buf, b.buf));

	/* The final tree works without the nodes, and it has the places. */
	arbo_free_nodes(n2);
	arbo_free_nodes(out2);
	check(prints(out, want) && final(out));
	line = value_at(arbo_find(out, "a.b"), 0);
	check(line->lineno == 4 && !strcmp(line->file->name, "f") &&
	      !line->branch && line->nr_words == 2 &&
	      !strcmp(line->words[1], "y z"));
	/* The nodes of the changed items. */
	arbo_free_nodes(out);
	out = NULL;
	check(!arbo_eval_nodes(n3, &ctx, &out) &&
	      prints(out, "x 2\na.c 2\n"));
	/* Only a whole tree can be evaluated. */
	out2 = NULL;
	check(arbo_eval_nodes(arbo_find(n3, "a"), &ctx, &out2) ==
	      ARBO_EINVAL && !out2);
	/* A final tree is a node tree: it can be evaluated again. */
	check(!arbo_eval_nodes(out, &ctx, &out2) &&
	      prints(out2, "x 2\na.c 2\n"));
	arbo_free_nodes(n3);
	arbo_free_nodes(out);
	arbo_free_nodes(out2);
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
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
	check(evals("if ${B}\n x 1\nendif\ny 1\nx 2\n", "x=[2]\ny=[1]\n"));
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
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	int n = -1;

	nlookups = 0;
	if (!parse(&t, text, NULL) && !arbo_eval_nodes(t.root, &ctx, &out))
		n = nlookups;
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
	return n;
}

/* Only what a kept line needs is tested and looked up. */
static void lazy(void)
{
	struct tree t = TREE_INIT;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	int i;

	/* An `if` is tested once, for all the lines in it. */
	check(count("if ${A}\na 1\nb 2\nelse\na 3\nb 4\nendif\na 5\n") == 1);
	/* Also when the most `if`s are inside each other. */
	for (i = 0; i < ARBO_MAX_DEPTH; i++)
		check(!bazo_sbuf_addstr(&text, "if ${A}\n"));
	check(!bazo_sbuf_addstr(&text, "a 1\na 2\na 3\n"));
	for (i = 0; i < ARBO_MAX_DEPTH; i++)
		check(!bazo_sbuf_addstr(&text, "endif\n"));
	check(count(text.buf) == ARBO_MAX_DEPTH);
	bazo_sbuf_release(&text);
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
	      vals.v[0].line->lineno == 5);
	check(vals.nr == 3 && vals.v[1].words.nr == 2 &&
	      !strcmp(vals.v[1].words.v[1], "16") &&
	      vals.v[1].line->lineno == 9);
	check(vals.nr == 3 && vals.v[2].line->lineno == 10);
	arbo_values_release(&vals);
	check(!vals.v && !vals.nr && !vals.alloc);
	release(&t);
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
	char block[64];
	char from[64];
	char file[16];
	size_t lineno;
	size_t depth;
	enum arbo_use use;
	int up_ok;
} seen;

/* Write the path of a node into `seen`, or "-" for no node. */
static void put_path(const struct arbo_node *node, char *path, size_t size)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	check(!(node ? arbo_path(node, &sb) : bazo_sbuf_addstr(&sb, "-")));
	check(sb.len < size);
	strcpy(path, sb.buf);
	bazo_sbuf_release(&sb);
}

/* A lookup function that keeps its context in `seen`. */
static int record(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	put_path(ctx->block, seen.block, sizeof(seen.block));
	put_path(ctx->from, seen.from, sizeof(seen.from));
	check(strlen(name) < sizeof(seen.name));
	strcpy(seen.name, ctx->name);
	strcpy(seen.file, ctx->file->name);
	seen.lineno = ctx->lineno;
	seen.depth = ctx->depth;
	seen.use = ctx->use;
	/* The context above is the one of the program. */
	seen.up_ok = ctx->up && !ctx->up->name && !ctx->up->up &&
		     !ctx->up->depth && !ctx->up->file && !ctx->up->from &&
		     !ctx->up->block && ctx->lookup == record &&
		     ctx->data == data && ctx->name == name &&
		     data == (void *)vars;
	return lookup(ctx, name, value, data);
}

/*
 * Evaluate the text. Did record() see this name, this use, this line, the
 * node with the path `block` as the one with the lookup, and the node with the
 * path `from` as the start of the search?
 */
static int sees_from(const char *text, const char *name, enum arbo_use use,
		     const char *block, const char *from, size_t lineno)
{
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct arbo_ctx ctx;
	int ok;

	arbo_ctx_init(&ctx, record, (void *)vars, NULL);
	memset(&seen, 0, sizeof(seen));
	ok = !parse(&t, text, NULL) && !arbo_eval_nodes(t.root, &ctx, &out) &&
	     !strcmp(seen.name, name) && seen.use == use &&
	     !strcmp(seen.block, block) && !strcmp(seen.from, from) &&
	     seen.lineno == lineno && !strcmp(seen.file, "f") &&
	     seen.depth == 1 && seen.up_ok;
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
	return ok;
}

/* The same for a lookup that starts in the node that has it. */
static int sees(const char *text, const char *name, enum arbo_use use,
		const char *block, size_t lineno)
{
	return sees_from(text, name, use, block, block, lineno);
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
	const struct tree *t;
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
	const struct arbo_line *line;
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
	struct tree t = TREE_INIT;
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
	release(&t);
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
	const struct tree *t = data;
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
	struct tree t = TREE_INIT;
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
	release(&t);
	bazo_sbuf_release(&msg);
}

/* One use of the rule of instances(): a scope, and the scope inside it. */
struct inst {
	const struct tree *t;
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
	struct tree t = TREE_INIT;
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
	release(&t);
	bazo_sbuf_release(&msg);
}

/*
 * Copy the node `node` into the node `parent`, and evaluate the value of
 * `name`: in the copy, when it is in `node`. Is `want` its words with one
 * space between them, or the message of the error?
 */
static int in_parent(const char *text, const char *node, const char *parent,
		     const char *name, const char *want)
{
	struct arbo_node *copy = NULL;
	size_t len = strlen(node);
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	size_t i;
	int ok;

	ok = !parse(&t, text, &msg);
	ok = ok && !arbo_copy_node(arbo_find(t.root, node),
				   arbo_find(t.root, parent), node, NULL, &copy);
	if (strncmp(name, node, len))
		copy = arbo_find(t.root, name);
	else if (name[len])
		copy = arbo_find(copy, name + len + 1);
	if (ok && arbo_eval_one(copy, &ctx, &words, NULL)) {
		ok = said(&msg, want) && !words.nr;
	} else if (ok) {
		for (i = 0; i < words.nr; i++)
			check(!bazo_sbuf_addf(&sb, "%s%s", i ? " " : "",
					      words.v[i]));
		ok = said(&msg, "") && !strcmp(sb.buf, want);
	}
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/* A copied node is evaluated in its new place. */
static void copies(void)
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
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);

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

	/* The copy stays when the node is removed. The name can be used again. */
	check(!parse(&t, "a 1\ntool {\n\tx ${a}\n\tin.y ${x} ${tool.x}\n}\nb.a 2\n",
		     &msg));
	check(!arbo_copy_node(arbo_find(t.root, "tool"), arbo_find(t.root, "b"),
			      "copy", NULL, NULL));
	arbo_remove_node(arbo_find(t.root, "tool"));
	check(!arbo_find(t.root, "tool") && t.root->nr_children == 2);
	check(arbo_eval_nodes(t.root, &ctx, &out) == ARBO_EDATA &&
	      said(&msg, "f:4: unknown name 'tool.x'") && !out);
	bazo_sbuf_setlen(&msg, 0);
	check(!arbo_set_value(t.root, "tool.x", "new", "me", 0));
	check(!arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "a=[1]\nb.a=[2]\nb.copy.x=[2]\nb.copy.in.y=[2][new]\n"
		  "tool.x=[new]\n"));
	arbo_free_nodes(out);
	arbo_remove_node(arbo_find(t.root, "b.copy.in"));
	arbo_remove_node(arbo_find(t.root, "b"));
	check(!arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "a=[1]\ntool.x=[new]\n"));
	arbo_free_nodes(out);
	release(&t);

	/* The whole tree. */
	check(!parse(&t, "a 1\ntool.x ${a}\nb.a 2\n", &msg));
	check(!arbo_copy_node(arbo_find(t.root, "tool"), arbo_find(t.root, "b"),
			      "copy", NULL, NULL));
	check(!arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "a=[1]\ntool.x=[1]\nb.a=[2]\nb.copy.x=[2]\n"));
	arbo_free_nodes(out);
	release(&t);
	bazo_sbuf_release(&msg);
}

/* The first value line of a node. */
static const struct arbo_line *line_of(const struct arbo_node *node)
{
	return BAZO_LIST_FIRST_ENTRY(&node->values, struct arbo_line, link);
}

/*
 * Copy `tool` as `new` into `p`, in the `if`s of the line `p.at`. Has the
 * final tree the values `want`, or has the error this message?
 */
static int in_if(const char *text, const char *want)
{
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	const struct arbo_node *at;
	int ok;

	ok = !parse(&t, text, &msg);
	at = arbo_find(t.root, "p.at");
	ok = ok && at &&
	     !arbo_copy_node(arbo_find(t.root, "tool"), arbo_find(t.root, "p"),
			     "new", line_of(at), NULL);
	arbo_remove_node(arbo_find(t.root, "tool"));
	if (ok && arbo_eval_nodes(t.root, &ctx, &out))
		ok = said(&msg, want) && !out;
	else
		ok = ok && has(out, want);
	arbo_free_nodes(out);
	release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/* The copy of a node is in the `if`s of a line. */
static void copy_ifs(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int i;

	/* No `if`, a true one and a false one. */
	check(in_if("tool.x 1\np.at 2\n", "p.at=[2]\np.new.x=[1]\n"));
	check(in_if("a 1\ntool.x 1\np {\nif ${a}\nat 2\nendif\n}\n",
		    "a=[1]\np.at=[2]\np.new.x=[1]\n"));
	check(in_if("a 0\ntool.x ${NOPE}\np {\nif ${a}\nat 2\nendif\n}\n",
		    "a=[0]\np\n"));
	/* The outer condition is tested first, then no other one. */
	check(in_if("a 0\nif ${.a}\ntool {\nif ${NOPE}\nx 1\nendif\n}\nendif\n"
		    "p {\nif ${a}\nif ${NOPE}\nat 2\nendif\nendif\n}\n",
		    "a=[0]\np\n"));
	/* An `if` in the node, and one around it. */
	check(in_if("a 1\nif ${.a}\ntool {\nif ${b}\nx 1\nelse\nx 2\nendif\n}\n"
		    "endif\np {\nb 0\nif ${a}\nat 2\nendif\n}\n",
		    "a=[1]\np.b=[0]\np.at=[2]\np.new.x=[2]\n"));
	check(in_if("a 1\nif ${.a} == 2\ntool.x 1\nendif\n"
		    "p {\nif ${a}\nat 2\nendif\n}\n", "a=[1]\np.at=[2]\n"));
	/* The branches of one `if`. */
	check(in_if("a 1\ntool.x 1\np {\nif ${a} == 1\nb 1\nelse\nat 2\nendif\n}\n",
		    "a=[1]\np.b=[1]\n"));
	check(in_if("tool.x 1\np {\nif ${NOPE}\nat 2\nendif\n}\n",
		    "f:3: unknown name 'NOPE'"));

	/* Not more than ARBO_MAX_DEPTH `if`s in each other. */
	check(!bazo_sbuf_addstr(&sb, "p.at 1\n"));
	for (i = 0; i < ARBO_MAX_DEPTH; i++)
		check(!bazo_sbuf_addstr(&sb, "if 1\n"));
	check(!bazo_sbuf_addstr(&sb, "tool.x 1\n"));
	for (i = 0; i < ARBO_MAX_DEPTH; i++)
		check(!bazo_sbuf_addstr(&sb, "endif\n"));
	check(!bazo_sbuf_addstr(&sb, "if 1\nq 1\nendif\n"));
	check(!parse(&t, sb.buf, &msg));
	check(!arbo_copy_node(arbo_find(t.root, "tool"), arbo_find(t.root, "p"),
			      "new", NULL, NULL));
	check(arbo_copy_node(arbo_find(t.root, "tool"), arbo_find(t.root, "p"),
			     "new2", line_of(arbo_find(t.root, "q")),
			     NULL) == ARBO_EINVAL &&
	      !arbo_find(t.root, "p.new2"));
	release(&t);
	bazo_sbuf_release(&sb);
	bazo_sbuf_release(&msg);
}

/* The copies that are not possible change nothing. */
static void bad_copies(void)
{
	static const char *const names[] = {
		"there", "", ".", "a.b", ".a", "a.", "^a", "a-b", "a b", "${a}",
	};
	struct tree t = TREE_INIT;
	struct tree t2 = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo_node *tool, *p;
	size_t i;

	check(!parse(&t, "tool.x 1\np.there 2\n", &msg));
	check(!parse(&t2, "p.y 1\n", &msg));
	tool = arbo_find(t.root, "tool");
	p = arbo_find(t.root, "p");
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		check(arbo_copy_node(tool, p, names[i], NULL, &out) ==
		      ARBO_EINVAL);
	/* The copy would be in the node itself. */
	check(arbo_copy_node(tool, tool, "a", NULL, &out) == ARBO_EINVAL);
	check(arbo_copy_node(tool, arbo_find(tool, "x"), "a", NULL, &out) ==
	      ARBO_EINVAL);
	check(arbo_copy_node(t.root, p, "a", NULL, &out) == ARBO_EINVAL);
	/* The nodes are in two trees. */
	check(arbo_copy_node(tool, arbo_find(t2.root, "p"), "a", NULL,
			     &out) == ARBO_EINVAL);
	check(!out && !arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "tool.x=[1]\np.there=[2]\n"));
	arbo_free_nodes(out);
	release(&t);
	release(&t2);
	bazo_sbuf_release(&msg);
}

/* Is a line in the `if`s of another line? */
static void in_same_if(void)
{
	static const struct {
		const char *line, *other;
		int is_in;
	} v[] = {
		{ "n", "n", 1 }, { "n", "i1", 1 }, { "i1", "n", 0 },
		{ "o1", "o1", 1 }, { "o1", "i1", 1 }, { "i1", "o1", 0 },
		{ "i1", "i2", 0 }, { "o1", "p.j", 1 }, { "p.j", "o1", 0 },
		{ "o1", "o2", 0 }, { "o2", "i1", 0 }, { "o1", "q", 0 },
		{ "n", "p.j", 1 },
	};
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	size_t i;

	check(!parse(&t, "n 1\nif 1\no1 1\nif 1\ni1 1\nelse\ni2 1\nendif\n"
		     "p {\nif 1\nj 1\nendif\n}\nelse\no2 1\nendif\n"
		     "if 1\nq 1\nendif\n", &msg));
	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++)
		check(arbo_in_same_if(line_of(arbo_find(t.root, v[i].line)),
				      line_of(arbo_find(t.root, v[i].other))) ==
		      v[i].is_in);
	release(&t);
	bazo_sbuf_release(&msg);
}

/* The lines for the tests of arbo_set_value(). */
static const char set_text[] =
	"a 1\n"
	"b ${a}\n"
	"c {\n"
	"\td 3\n"
	"\tif ${a} == 1\n"
	"\t\td 4\n"
	"\tendif\n"
	"\td.e 5\n"
	"\tf ${a} ${d.e}\n"
	"}\n";

/*
 * Give the name under the node `at` a value. Has the final tree the values
 * `want`, or has the error this message?
 */
static int sets(const char *at, const char *name, const char *text,
		size_t lineno, const char *want)
{
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	int ok;

	ok = !parse(&t, set_text, &msg) &&
	     !arbo_set_value(at ? arbo_find(t.root, at) : t.root, name, text,
			     "me", lineno);
	if (ok && arbo_eval_nodes(t.root, &ctx, &out))
		ok = said(&msg, want) && !out;
	else
		ok = ok && has(out, want);
	arbo_free_nodes(out);
	release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/* A program gives a name one value. */
static void set_value(void)
{
	static const struct {
		const char *name, *text;
	} bad[] = {
		{ "", "1" }, { ".", "1" }, { ".a", "1" }, { "a.", "1" },
		{ "a-b", "1" }, { "a b", "1" }, { " a", "1" }, { "a\nb", "1" },
		{ "# a", "1" }, { "if", "1" }, { "include", "x" },
		{ "a", "{" }, { "a", "\"1" }, { "a", "${b" }, { "a", "${}" },
		{ "a", "2\nb 3" }, { "a", "2\n" "}" }, { "a", "2\n# x" },
	};
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	size_t i;

	/* The other lines use the new value. */
	check(sets(NULL, "a", "2", 0,
		   "a=[2]\nb=[2]\nc.d=[3]\nc.d.e=[5]\nc.f=[2][5]\n"));
	/* All value lines are gone, also the one in the `if`. */
	check(sets(NULL, "c.d", "x \"y z\" \"\"", 0,
		   "a=[1]\nb=[1]\nc.d=[x][y z][]\nc.d.e=[5]\nc.f=[1][5]\n"));
	check(sets("c", "d", "9", 0,
		   "a=[1]\nb=[1]\nc.d=[9]\nc.d.e=[5]\nc.f=[1][5]\n"));
	/* No word, and text lines. */
	check(sets(NULL, "c.f", "", 0,
		   "a=[1]\nb=[1]\nc.d=[3]\nc.d=[4]\nc.d.e=[5]\nc.f=\n"));
	check(sets(NULL, "c.f", "\n| ${a}\n| b", 0,
		   "a=[1]\nb=[1]\nc.d=[3]\nc.d=[4]\nc.d.e=[5]\nc.f=[${a}\nb]\n"));
	/* A lookup starts in the node above the value. */
	check(sets(NULL, "c.f", "${^a} \"${d.e} ${.b}\"", 0,
		   "a=[1]\nb=[1]\nc.d=[3]\nc.d=[4]\nc.d.e=[5]\nc.f=[1][5 1]\n"));
	/* New names. */
	check(sets(NULL, "x.y", "${c.d.e}", 0,
		   "a=[1]\nb=[1]\nc.d=[3]\nc.d=[4]\nc.d.e=[5]\nc.f=[1][5]\n"
		   "x.y=[5]\n"));
	check(sets("c.d.e", "x", "1", 0,
		   "a=[1]\nb=[1]\nc.d=[3]\nc.d=[4]\nc.d.e=[5]\nc.d.e.x=[1]\n"
		   "c.f=[1][5]\n"));
	/* The place in a message. */
	check(sets(NULL, "b", "${no}", 7, "me:7: unknown name 'no'"));
	check(sets(NULL, "b", "${no}", 0, "me: unknown name 'no'"));

	/* A wrong name or text changes nothing. */
	check(!parse(&t, set_text, &msg));
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
		check(arbo_set_value(t.root, bad[i].name, bad[i].text, "me",
				     0) == ARBO_EINVAL);
	check(!arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "a=[1]\nb=[1]\nc.d=[3]\nc.d=[4]\nc.d.e=[5]\n"
		  "c.f=[1][5]\n"));
	arbo_free_nodes(out);
	release(&t);
	bazo_sbuf_release(&msg);
}

/* The words of a line of the node tree, as they are written. */
static void get_words(void)
{
	static const struct {
		const char *text;
		const char *words[4];
	} v[] = {
		{ "", { NULL } },
		{ "a  b", { "a", "b" } },
		{ "${x}", { "${x}" } },
		{ "${x}/${y.z}.txt ${^x} a${.x}", { "${x}/${y.z}.txt", "${^x}",
						    "a${.x}" } },
		{ "\"${x} b\" \"\" c", { "${x} b", "", "c" } },
		{ "5$ $x", { "5$", "$x" } },
		{ "\"\\${x}\" a\\b", { "\\${x}", "a\\\\b" } },
		{ "\"a \\\"b\\\"\"", { "a \\\"b\\\"" } },
		{ "\"a\\n\\tb\"", { "a\\n\\tb" } },
		{ "\n| ${x} \"a\"\n| b", { "\\${x} \\\"a\\\"\\nb" } },
	};
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	size_t i, k;

	check(!parse(&t, "", &msg));
	check(!bazo_svec_push(&words, "old"));
	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		check(!arbo_set_value(t.root, "a", v[i].text, "me", 0));
		check(!arbo_get_words(line_of(arbo_find(t.root, "a")), &words));
		for (k = 0; v[i].words[k]; k++)
			check(k + 1 < words.nr &&
			      !strcmp(words.v[k + 1], v[i].words[k]));
		check(words.nr == k + 1);
		/* The word in quotes gives the same word again. */
		while (words.nr > 1) {
			bazo_sbuf_setlen(&sb, 0);
			check(!bazo_sbuf_addf(&sb, "\"%s\"",
					      words.v[words.nr - 1]));
			check(!arbo_set_value(t.root, "b", sb.buf, "me", 0));
			check(!arbo_get_words(line_of(arbo_find(t.root, "b")),
					      &words));
			check(!strcmp(words.v[words.nr - 1],
				      words.v[words.nr - 2]));
			bazo_svec_pop(&words);
			bazo_svec_pop(&words);
		}
	}
	release(&t);
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	bazo_sbuf_release(&msg);
}

/* Without a lookup function, arbo searches the tree for a name. */
static void default_lookup(void)
{
	struct tree t = TREE_INIT;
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
	/* The value of one node, without the rest of the tree. */
	check(!parse(&t, "flags -O2\nflags -g\nrun cc ${flags}\n"
		     "bad ${nope}\n", &msg));
	check(!arbo_eval_one(arbo_find(t.root, "run"), &none, &words, NULL));
	check(words.nr == 3 && !strcmp(words.v[1], "-O2") &&
	      !strcmp(words.v[2], "-g") && said(&msg, ""));
	release(&t);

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
	release(&t);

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
	release(&t);
	bazo_sbuf_setlen(&sb, sb.len - strlen("n100 1\n"));
	check(!bazo_sbuf_addstr(&sb, "n100 ${n101}\nn101 1\n"));
	check(!parse(&t, sb.buf, &msg));
	check(arbo_eval_one(arbo_find(t.root, "n0"), &none, &words, NULL) ==
	      ARBO_EDATA);
	check(said(&msg, "f:101: more than 100 lookups need each other") &&
	      words.nr == 4);
	release(&t);
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	bazo_sbuf_release(&msg);
}

/* `.` and `^` before a name set the node where the search starts. */
static void prefixes(void)
{
	struct tree t = TREE_INIT;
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
	/* The name changes the start of the search, and not the block. */
	check(sees_from("p.q {\n x ${.A}\n}\n", "A", ARBO_TEXT, "p.q", "",
			2));
	check(sees_from("p.q {\n x ${^A}\n}\n", "A", ARBO_TEXT, "p.q", "p",
			2));
	check(sees_from("p.q {\n x ${^^A}\n}\n", "A", ARBO_TEXT, "p.q", "",
			2));
	check(sees_from("p.q {\n x ${^^^A}\n}\n", "A", ARBO_TEXT, "p.q", "-",
			2));
	check(sees_from("p.q.x ${^A}\n", "A", ARBO_TEXT, "p.q", "p", 1));
	check(sees("x ${.A}\n", "A", ARBO_TEXT, "", 1));
	check(sees_from("x ${^a.b}\n", "a.b", ARBO_TEXT, "", "-", 1));
	check(sees_from("p.q {\n x ${^a.^*.b}\n}\n", "a.^*.b", ARBO_TEXT,
			"p.q", "p", 2));
	check(sees_from("p.q {\n x ${.^a.b}\n}\n", "a.b", ARBO_TEXT, "p.q",
			"-", 2));
	check(sees_from("p {\n if ${^A}\n  x 1\n endif\n}\n", "A",
			ARBO_NUMBER, "p", "", 2));
	check(sees_from("p {\n if ${.X} == 16\n  x 1\n endif\n}\n", "X",
			ARBO_NUMBER, "p", "", 2));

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
	release(&t);
	bazo_sbuf_release(&msg);
}

/* The tree for the steps of a path. Each `dir` has the name of its block. */
#define SITES \
	"dir root\n" \
	"site {\n" \
	"\tdir site\n" \
	"\tblog {\n" \
	"\t\tdir blog\n" \
	"\t\ttags {\n" \
	"\t\t\tdir tags\n" \
	"\t\t}\n" \
	"\t}\n" \
	"\tshop {\n" \
	"\t\tdir shop\n" \
	"\t}\n" \
	"}\n" \
	"mail {\n" \
	"\tdir mail\n" \
	"\tshop {\n" \
	"\t\tdir mail_shop\n" \
	"\t}\n" \
	"}\n"

/*
 * Is `want` the value of `${path}` in the block `site.blog` of SITES, with a
 * space between its words? NULL: the name is unknown.
 */
static int leads(const char *path, const char *want)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	int err;
	int ok;

	check(!bazo_sbuf_addf(&sb, SITES "site.blog.x \"${%s}\"\n", path));
	ok = !parse(&t, sb.buf, &msg) && sound(&t);
	err = arbo_eval_one(arbo_find(t.root, "site.blog.x"), &none, &words,
			    NULL);
	if (want) {
		ok = ok && !err && words.nr == 1 && !strcmp(words.v[0], want);
	} else {
		bazo_sbuf_setlen(&sb, 0);
		check(!bazo_sbuf_addf(&sb, "f:20: unknown name '%s'", path));
		ok = ok && err == ARBO_EDATA && said(&msg, sb.buf);
	}
	if (!ok)
		printf("# %s is '%s' %s\n", path, words.nr ? words.v[0] : "",
		       msg.buf);
	release(&t);
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	bazo_sbuf_release(&msg);
	return ok;
}

/* `name.`, `*.` and `**.` go down, `^` goes up, at any place of a path. */
static void steps(void)
{
	/* One name, and names with dots. */
	check(leads("dir", "blog"));
	check(leads("^dir", "site"));
	check(leads("^^dir", "root"));
	check(leads(".dir", "root"));
	check(leads("tags.dir", "tags"));
	check(leads("shop.dir", "shop"));
	check(leads("^shop.dir", "shop"));
	check(leads("mail.dir", "mail"));
	check(leads(".mail.shop.dir", "mail_shop"));
	/* A `*` is each name at its level, in the order of the tree. */
	check(leads("*.dir", "tags"));
	check(leads("^*.dir", "blog shop"));
	check(leads("^^*.dir", "site mail"));
	check(leads(".*.dir", "site mail"));
	check(leads(".site.*.dir", "blog shop"));
	check(leads(".*.shop.dir", "shop mail_shop"));
	check(leads(".*.*.dir", "blog shop mail_shop"));
	check(leads("^*.*.dir", "tags"));
	check(leads("^blog.*.dir", "tags"));
	check(leads("shop.*", "shop"));
	check(leads(".mail.*", "mail"));
	check(leads(".mail.*.*", "mail_shop"));
	/* A `**` is the block itself and all blocks below it. */
	check(leads("**.dir", "blog tags"));
	check(leads("*.**.dir", "tags"));
	check(leads("^**.dir", "site blog tags shop"));
	check(leads(".**.dir", "root site blog tags shop mail mail_shop"));
	check(leads(".*.**.dir", "site blog tags shop mail mail_shop"));
	check(leads(".**.*.dir", "site blog tags shop mail mail_shop"));
	check(leads(".**.**.dir", "root site blog tags shop mail mail_shop"));
	check(leads(".**.shop.dir", "shop mail_shop"));
	check(leads("^**.tags.dir", "tags"));
	check(leads("tags.**.dir", "tags"));
	check(leads("shop.**", "shop"));
	/* A `^` after a dot goes back up. */
	check(leads("tags.^dir", "blog"));
	check(leads("tags.^^dir", "site"));
	check(leads("shop.^dir", "site"));
	check(leads("shop.^blog.dir", "blog"));
	check(leads("shop.^*.dir", "blog shop"));
	check(leads("shop.^**.dir", "site blog tags shop"));
	check(leads("site.blog.^^dir", "root"));
	/* So `shop.^` keeps the blocks that have a `shop`. */
	check(leads(".*.shop.^dir", "site mail"));
	check(leads(".**.shop.^dir", "site mail"));
	check(leads(".**.tags.^^shop.dir", "shop"));
	/* Three names and two of them lead to one block: it counts once. */
	check(leads("*.^dir", "blog"));
	check(leads("^**.^dir", "root site blog tags shop"));
	/* A list can be empty. Then the search ends, also below the root. */
	check(leads("*.*.dir", ""));
	check(leads("*.none", ""));
	check(leads("**.none", ""));
	check(leads(".*.^^dir", ""));
	check(leads("tags.*.shop.dir", ""));
	check(leads("dir.*", ""));
	/* The names before the first star are searched above. */
	check(leads("shop.*.dir", ""));
	check(leads("shop.**.dir", "shop"));
	check(leads("mail.*.dir", "mail_shop"));
	check(leads("mail.^*.dir", "site mail"));
	/* No such name, and no block above the root. */
	check(leads("none.dir", NULL));
	check(leads("none.^dir", NULL));
	check(leads("none.*.dir", NULL));
	check(leads("none.**.dir", NULL));
	check(leads(".shop.dir", NULL));
	check(leads(".shop.*.dir", NULL));
	check(leads("^^^dir", NULL));
	check(leads("^^^*.dir", NULL));
	check(leads(".^dir", NULL));
	check(leads(".^**.dir", NULL));
	check(leads("shop.^^^dir", NULL));
	check(leads("shop.^^^*.dir", NULL));
}

/* A lookup function that checks: an error does not change the value. */
static int all_or_none(const struct arbo_ctx *ctx, const char *name,
		       struct bazo_svec *value, void *data)
{
	size_t nr = value->nr;
	int err = arbo_lookup_default(ctx, name, value);

	*(int *)data += err == ARBO_EDATA;
	check(!err || value->nr == nr);
	return err;
}

/* The values that a `*` or a `**` collects. */
static void stars(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	static const char *const wrong[] = {
		"", "^", ".", "a.", "a..b", "a.^", "***.b", "*b.c", "b*", "**b"
	};
	int errors = 0;
	size_t i;

	/* All words of all kept lines. A name without the value is skipped. */
	check(finds("debug 0\n"
		    "site {\n"
		    "\tblog {\n"
		    "\t\tpage a b\n"
		    "\t\tpage c\n"
		    "\t\tif ${debug}\n"
		    "\t\t\tpage d\n"
		    "\t\tendif\n"
		    "\t}\n"
		    "\tif ${debug}\n"
		    "\t\twiki.page e\n"
		    "\tendif\n"
		    "\tshop {\n"
		    "\t\tpage\n"
		    "\t}\n"
		    "\ttitle x\n"
		    "\tmail.page \"f g\"\n"
		    "\tall ${*.page} end\n"
		    "\tone \"${*.page}\" x${*.page}y\n"
		    "}\n",
		    "debug=[0]\n"
		    "site.blog.page=[a][b]\n"
		    "site.blog.page=[c]\n"
		    "site.shop.page=\n"
		    "site.title=[x]\n"
		    "site.mail.page=[f g]\n"
		    "site.all=[a][b][c][f g][end]\n"
		    "site.one=[a b c f g][xa b c f gy]\n"));
	/* An empty list is a value. arbo does not look at the level above. */
	check(finds("a.page x\n"
		    "site {\n"
		    "\tblog.title y\n"
		    "\tall ${*.page} end\n"
		    "\tdeep ${**.page}\n"
		    "\tpage ${*.page}\n"
		    "\tone \"${*.page}\"\n"
		    "}\n",
		    "a.page=[x]\nsite.blog.title=[y]\nsite.all=[end]\n"
		    "site.deep=\nsite.page=\nsite.one=[]\n"));
	/* The order of the tree: a name comes before the lines after it. */
	check(finds("a {\n"
		    "\tb {\n"
		    "\t\tx 1\n"
		    "\t}\n"
		    "\tx 2\n"
		    "}\n"
		    "c.x 3\n"
		    "a.d.x 4\n"
		    "all ${**.x}\n"
		    "up ${a.**.x.^*}\n"
		    "x 5\n",
		    "a.b.x=[1]\na.x=[2]\na.d.x=[4]\nc.x=[3]\n"
		    "all=[1][2][4][3][5]\nup=[1][2][4]\nx=[5]\n"));
	/* A group can collect the values of its names for the level above. */
	check(finds("site {\n"
		    "\tblog {\n"
		    "\t\told.page a\n"
		    "\t\tnew.page b\n"
		    "\t\tpage ${*.page} c\n"
		    "\t}\n"
		    "\tshop.page d\n"
		    "\tpage ${*.page}\n"
		    "}\n"
		    "page ${*.page}\n",
		    "site.blog.old.page=[a]\n"
		    "site.blog.new.page=[b]\n"
		    "site.blog.page=[a][b][c]\n"
		    "site.shop.page=[d]\n"
		    "site.page=[a][b][c][d]\n"
		    "page=[a][b][c][d]\n"));
	/* The lookups in a found value start at the line with this value. */
	check(finds("dir x\n"
		    "a {\n\tdir y\n\tpage ${dir}/1\n}\n"
		    "b {\n\tpage ${dir}/2 ${^a.^dir}\n}\n"
		    "all ${*.page}\n",
		    "dir=[x]\na.dir=[y]\na.page=[y/1]\nb.page=[x/2][x]\n"
		    "all=[y/1][x/2][x]\n"));
	/* In a condition, and with the function of a program. */
	check(finds("a.on 1\nif ${*.on}\n\tb 1\nendif\n"
		    "if \"${*.on}\" eq \"1\"\n\tc 1\nendif\n",
		    "a.on=[1]\nb=[1]\nc=[1]\n"));
	check(misses("a.on 1\nb.on 1\nif ${*.on}\n\tc 1\nendif\n",
		     "f:3: ${*.on} is '1 1', which is not a number"));

	/* A star can find the line itself. A `*.` before the `**` helps. */
	check(misses("a 1\nb ${*}\n", "f:2: loop: * -> *"));
	check(misses("a.b 1\nb ${**.b}\n", "f:2: loop: **.b -> **.b"));
	check(finds("a.b 1\nb ${*.**.b}\n", "a.b=[1]\nb=[1]\n"));
	check(misses("a.b 1 ${nope}\nc ${*.b}\n",
		     "f:1: unknown name 'nope'"));

	/* The first name has a value, and the second one an error. */
	check(fails_with(all_or_none, &errors,
			 "x \"${*.b}\"\na.b 1\nc.b 2 ${nope}\n",
			 "f:3: unknown name 'nope'") && errors == 1);

	/* A program can ask for a path. A wrong one is an unknown name. */
	check(!parse(&t, "a 1\na.b 2\nc.b 3\n", &msg));
	check(!bazo_svec_push(&words, "old"));
	check(!arbo_lookup(&none, t.root, "*.b", ARBO_TEXT, &words));
	check(words.nr == 3 && !strcmp(words.v[1], "2") &&
	      !strcmp(words.v[2], "3") && said(&msg, ""));
	check(!arbo_lookup(&none, arbo_find(t.root, "c"), "b.^^a.b", ARBO_TEXT,
			   &words));
	check(words.nr == 4 && !strcmp(words.v[3], "2"));
	for (i = 0; i < sizeof(wrong) / sizeof(*wrong); i++) {
		bazo_sbuf_setlen(&msg, 0);
		bazo_sbuf_setlen(&sb, 0);
		check(!bazo_sbuf_addf(&sb, "unknown name '%s'", wrong[i]));
		check(arbo_lookup(&none, t.root, wrong[i], ARBO_TEXT,
				  &words) == ARBO_EDATA);
		check(said(&msg, sb.buf) && words.nr == 4);
	}
	release(&t);

	/* A long path in a deep tree needs no stack for each step. */
	bazo_sbuf_setlen(&sb, 0);
	bazo_sbuf_setlen(&msg, 0);
	for (i = 0; i < 100000; i++)
		check(!bazo_sbuf_addstr(&sb, i ? ".a" : "a"));
	check(!bazo_sbuf_addstr(&sb, " deep\nx ${"));
	for (i = 0; i < 100000; i++)
		check(!bazo_sbuf_addstr(&sb, i ? ".*" : "*"));
	check(!bazo_sbuf_addstr(&sb, "}\n"));
	check(!parse(&t, sb.buf, &msg));
	check(!arbo_eval_one(arbo_find(t.root, "x"), &none, &words, NULL));
	check(words.nr == 5 && !strcmp(words.v[4], "deep") && said(&msg, ""));
	release(&t);
	bazo_svec_release(&words);
	bazo_sbuf_release(&sb);
	bazo_sbuf_release(&msg);
}

/* A line in a false `if` is not there, for no name of a path. */
static void steps_if(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;

	/* The last name, and a name before a `^`. */
	check(finds("on 0\n"
		    "site {\n"
		    "\tblog {\n"
		    "\t\ttitle x\n"
		    "\t\tif ${on}\n"
		    "\t\t\tpage a\n"
		    "\t\tendif\n"
		    "\t}\n"
		    "\tshop {\n"
		    "\t\ttitle y\n"
		    "\t\tpage b\n"
		    "\t}\n"
		    "\tone ${*.page}\n"
		    "\ttwo ${*.page.^title}\n"
		    "\tthree ${**.page.^title}\n"
		    "}\n",
		    "on=[0]\nsite.blog.title=[x]\nsite.shop.title=[y]\n"
		    "site.shop.page=[b]\nsite.one=[b]\nsite.two=[y]\n"
		    "site.three=[y]\n"));
	/* A name before the first star: arbo takes the one above. */
	check(finds("on 0\n"
		    "shop.a.page x\n"
		    "site {\n"
		    "\tif ${on}\n"
		    "\t\tshop {\n"
		    "\t\t\tb.page y\n"
		    "\t\t}\n"
		    "\tendif\n"
		    "\tone ${shop.*.page}\n"
		    "\ttwo ${shop.a.page}\n"
		    "\tthree ${shop.^*.b}\n"
		    "}\n",
		    "on=[0]\nshop.a.page=[x]\nsite.one=[x]\nsite.two=[x]\n"
		    "site.three=\n"));
	check(misses("if 0\n\tshop.a 1\nendif\nx ${shop.*}\n",
		     "f:4: unknown name 'shop.*'"));
	check(misses("if 0\n\tshop.a 1\nendif\ny 1\nx ${shop.^y}\n",
		     "f:5: unknown name 'shop.^y'"));
	/* One line is enough: a value, a value below it, or an empty block. */
	check(finds("a {\n\tif 0\n\t\tb 1\n\telse\n\t\tb.c.d\n\tendif\n}\n"
		    "y 1\nx ${a.b.^^y} ${a.b.*} end\n",
		    "a.b.c.d=\ny=[1]\nx=[1][end]\n"));
	check(finds("if 0\n\ta 1\nendif\na {\n}\nx ${a.*} end\n",
		    "a\nx=[end]\n"));
	/* The condition can have an error, or need the value itself. */
	check(misses("if ${no}\n\ta.b 1\nendif\nx ${a.*}\n",
		     "f:1: unknown name 'no'"));
	check(misses("y 1\nx ${a.^y}\nif ${x}\n\ta 1\nendif\n",
		     "f:2: loop: a.^y -> x -> a.^y"));

	/* A path of names needs only the conditions of its last name. */
	check(!parse(&t, "if ${no}\n\ta.b 1\nendif\na.c 2\nx ${a.c}\n",
		     &msg));
	check(!arbo_eval_one(arbo_find(t.root, "x"), &none, &words, NULL));
	check(words.nr == 1 && !strcmp(words.v[0], "2") && said(&msg, ""));
	release(&t);
	bazo_svec_release(&words);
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
	/* Line 2: os. Line 4: debug. Line 5: flags. Line 7: flags, os. */
	check(nlookups == 5);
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

/* The data of kinds(). */
struct kind {
	const char *name;
	const struct arbo_node *other;	/* the root of another tree */
};

/*
 * A lookup function that knows `kind` from its data. It looks for the name
 * after `other.` in another tree, for the one after `partly.` with another
 * function, and for the one after `plain.` with other data.
 */
static int kinds(const struct arbo_ctx *ctx, const char *name,
		 struct bazo_svec *value, void *data)
{
	static struct kind plain = { "plain", NULL };
	const struct kind *kind = data;
	struct arbo_ctx copy = *ctx;

	if (!strcmp(name, "kind"))
		return bazo_svec_push(value, kind->name);
	if (!strncmp(name, "other.", 6))
		return arbo_lookup(ctx, kind->other, name + 6, ctx->use, value);
	if (!strncmp(name, "partly.", 7)) {
		copy.lookup = partly;
		return arbo_lookup(&copy, ctx->from, name + 7, ctx->use, value);
	}
	if (!strncmp(name, "plain.", 6)) {
		copy.data = &plain;
		return arbo_lookup(&copy, ctx->from, name + 6, ctx->use, value);
	}
	return arbo_lookup_default(ctx, name, value);
}

/* arbo_eval_nodes() evaluates each node only once. */
static void once(void)
{
	struct tree t = TREE_INIT;
	struct kind kind = { "first", NULL };
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct bazo_sbuf want = BAZO_SBUF_INIT;
	int i;

	/* Line 1: a, os (for a), a. Line 2: a, b. Line 3: nothing new. */
	nlookups = 0;
	check(evals_with(partly, NULL,
			 "b ${a} ${a}\n"
			 "c ${a} ${b}\n"
			 "a ${os}\n",
			 "b=[linux][linux]\n"
			 "c=[linux][linux][linux]\n"
			 "a=[linux]\n"));
	check(nlookups == 5);
	/*
	 * Each name uses the next one two times. If arbo evaluated a node
	 * for each lookup, this test would never end.
	 */
	for (i = 0; i < 90; i++) {
		check(!bazo_sbuf_addf(&text, "n%d 1\nif ${n%d} == ${n%d}\n"
				      "\tn%d\nendif\n", i, i + 1, i + 1, i));
		check(!bazo_sbuf_addf(&want, "n%d=[1]\nn%d=\n", i, i));
	}
	check(!bazo_sbuf_addstr(&text, "n90 1\n"));
	check(!bazo_sbuf_addstr(&want, "n90=[1]\n"));
	check(finds(text.buf, want.buf));
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&want);
	/*
	 * The value of a node of another tree, and the value with another
	 * function or other data, is not the value for the final tree. The
	 * first nodes of both trees have the same place in their trees.
	 */
	check(!parse(&t, "x 1\na ${kind} other\ny 2\n", NULL));
	kind.other = t.root;
	check(evals_with(kinds, &kind,
			 "b ${other.a} ${plain.a} ${partly.c} ${a} ${c}\n"
			 "a ${kind} a\n"
			 "c ${os}\n"
			 "os none\n",
			 "b=[first][other][plain][a][linux][first][a][none]\n"
			 "a=[first][a]\n"
			 "c=[none]\n"
			 "os=[none]\n"));
	release(&t);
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

/* `defined` tells if a lookup finds a value. */
static void defined(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_svec value = BAZO_SVEC_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);

	/* It is 1 or 0. The value does not matter: here also 0 and no words. */
	check(cond("defined ${A}") == 1 && cond("defined ${NOPE}") == 0);
	check(cond("defined ${B}") == 1 && cond("defined ${E}") == 1);
	check(cond("!defined ${T}") == 0 && cond("!defined ${NOPE}") == 1);
	check(cond("defined ${X} == 1") == 1 && cond("defined ${X} > 1") == 0);
	check(cond("defined ${X} eq 1") == 1 && cond("0 eq defined ${a}") == 1);
	check(cond("defined ${NOPE} && ${NOPE}") == 0);
	check(cond("defined ${X} && ${X} == 16") == 1);
	/* The written expression has one space. */
	check(formats("if defined${a}&&!defined \t ${.^b.*.c}\na 1\nendif\n",
		      "if defined ${a} && !defined ${.^b.*.c}\n\ta 1\n"
		      "endif\n"));
	/* It needs a lookup. In other places, it is a word as any other. */
	check(bad("if defined\nendif\n",
		  "f:1: 'defined' needs a '${name}' after it"));
	check(bad("if !defined a\nendif\n",
		  "f:1: 'defined' needs a '${name}' after it"));
	check(bad("if defined \"${a}\"\nendif\n",
		  "f:1: 'defined' needs a '${name}' after it"));
	check(bad("if defined (${a})\nendif\n",
		  "f:1: 'defined' needs a '${name}' after it"));
	check(bad("if defined ${a\nendif\n", "f:1: '${' without '}'"));
	check(bad("if defined_a ${a}\nendif\n", "f:1: 'defined_a' is a word "
		  "without quotes; write '${name}' for a value, or quotes "
		  "around text"));
	check(finds("defined 1\nx ${defined} defined\n",
		    "defined=[1]\nx=[1][defined]\n"));

	/* A value only when no block around has one. */
	check(finds("site {\n"
		    "\tif !defined ${^level}\n"
		    "\t\tlevel 1\n"
		    "\tendif\n"
		    "\tblog {\n"
		    "\t\tif !defined ${^level}\n"
		    "\t\t\tlevel 2\n"
		    "\t\tendif\n"
		    "\t\tx ${level}\n"
		    "\t}\n"
		    "}\n", "site.level=[1]\nsite.blog.x=[1]\n"));
	check(finds("level 3\n"
		    "site {\n"
		    "\tif !defined ${^level}\n"
		    "\t\tlevel 1\n"
		    "\tendif\n"
		    "\tx ${level}\n"
		    "}\n", "level=[3]\nsite.x=[3]\n"));
	/* Without the `^`, the condition asks for the line in its `if`. */
	check(misses("if !defined ${level}\n\tlevel 1\nendif\n",
		     "f:1: loop: level -> level"));
	/* A line in a false `if` is not there, and a block is no value. */
	check(finds("if 0\n\ta 1\nendif\nb.c 1\n"
		    "x.y\nif defined ${a} || defined ${b} || !defined ${b.c}\n"
		    "\tx.y 1\nendif\n", "b.c=[1]\nx.y=\n"));
	/* A list needs one value, also one without words. */
	check(finds("a.c\na.d 1\nif defined ${*.c} && defined ${**.d}\n"
		    "\tx 1\nendif\nif defined ${*.e} || defined ${no.*.d}\n"
		    "\tx 2\nendif\n", "a.c=\na.d=[1]\nx=[1]\n"));
	/* arbo does not evaluate the value. So `a` can need `b` here. */
	check(finds("a 1\nif defined ${b}\n\ta 2\nendif\nb ${a}\n",
		    "a=[1]\na=[2]\nb=[1][2]\n"));
	/* But it needs the conditions of the value. */
	check(misses("if ${no}\n\ta 1\nendif\nif defined ${a}\n\tx 1\n"
		     "endif\n", "f:1: unknown name 'no'"));

	/* The lookup function knows it, and can have an error. */
	check(sees("p {\n if defined ${X}\n  x 1\n endif\n}\n", "X",
		   ARBO_DEFINED, "p", 2));
	check(fails_with(self, NULL, "if defined ${P}\n\tx 1\nendif\n",
			 "f:1: loop: Q -> P -> Q"));

	/* A program asks. The words and the message do not change. */
	check(!parse(&t, "a 1 2\nb.c ${no}\n", &msg));
	check(!bazo_svec_push(&value, "old"));
	check(!arbo_lookup(&none, t.root, "a", ARBO_DEFINED, &value));
	check(!arbo_lookup(&none, t.root, "b.c", ARBO_DEFINED, &value));
	check(!arbo_lookup(&none, t.root, "*.c", ARBO_DEFINED, &value));
	check(!arbo_lookup(&ctx, t.root, "C", ARBO_DEFINED, &value));
	check(arbo_lookup(&none, t.root, "b", ARBO_DEFINED, &value) ==
	      ARBO_ENOENT);
	check(arbo_lookup(&none, t.root, "*.a", ARBO_DEFINED, &value) ==
	      ARBO_ENOENT);
	check(arbo_lookup(&none, NULL, "a", ARBO_DEFINED, &value) ==
	      ARBO_ENOENT);
	check(arbo_lookup(&ctx, t.root, "NOPE", ARBO_DEFINED, &value) ==
	      ARBO_ENOENT);
	check(value.nr == 1 && said(&msg, ""));
	release(&t);
	bazo_svec_release(&value);
	bazo_sbuf_release(&msg);
}

/* Lookups that the program asks for. */
static void asks(void)
{
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_svec value = BAZO_SVEC_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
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
	check(!parse(&t, "x 1\ny ${A}\n", &msg));
	check(arbo_lookup(&none, t.root, "A", ARBO_TEXT, &value) ==
	      ARBO_EDATA);
	check(said(&msg, "unknown name 'A'") && value.nr == 3);
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_eval_nodes(t.root, &none, &out) == ARBO_EDATA);
	check(said(&msg, "f:2: unknown name 'A'"));
	release(&t);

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
	check(arbo_eval_nodes(t.root, &ctx, &out) == ARBO_EDATA);
	check(said(&msg, "f:3: unknown name 'NOPE'"));
	release(&t);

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
	arbo_free_nodes(out);
	out = NULL;
	bazo_sbuf_release(&msg);
}

static void eval_node(void)
{
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	const struct arbo_line *line;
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
	check(vals.nr == 3 && vals.v[0].line == value_at(n, 0) &&
	      vals.v[0].words.nr == 1 && !vals.v[0].words.v[1]);
	check(vals.nr == 3 && vals.v[1].line == value_at(n, 1) &&
	      vals.v[1].words.nr == 3 && !strcmp(vals.v[1].words.v[2], "y"));
	check(vals.nr == 3 && vals.v[2].line == value_at(n, 3) &&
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
	release(&t);
	check(parse(&t, "a \"b\n", NULL) == ARBO_EDATA);
	/* A message is added at the end of the buffer. */
	check(!bazo_sbuf_addstr(&msg, " | "));
	check(parse(&t, "}\n", &msg) == ARBO_EDATA);
	check(said(&msg, "f:15: unknown name 'NOPE' | f:1: '}' without a "
		   "block"));

	bazo_svec_release(&words);
	arbo_values_release(&vals);
	release(&t);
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
	static const char text[] =
		"program.edit.version 1.10\n"
		"program.edit.summary \"A small text editor\"\n"
		"program.edit.package edit-1.10.tar.gz\n"
		"program.edit.sources main.c buffer.c\n"
		"program.edit.sources console_posix.c\n"
		"program.edit.flags -D_GNU_SOURCE\n"
		"program.edit.help\n"
		"\t| Edits text files.\n"
		"\t| Press F1 for the list of keys.\n";
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(os_lookup, "linux", &msg);
	const struct arbo_node *n;

	check(!parse_as(&t, "example.arbo", example, &msg));
	check(writes(t.items, example));
	/* One lookup of `version`, and two of `os`. */
	nlookups = 0;
	check(!arbo_eval_nodes(t.root, &ctx, &out) && nlookups == 3);
	check(has(out,
		   "program.edit.version=[1.10]\n"
		   "program.edit.summary=[A small text editor]\n"
		   "program.edit.package=[edit-1.10.tar.gz]\n"
		   "program.edit.sources=[main.c][buffer.c]\n"
		   "program.edit.sources=[console_posix.c]\n"
		   "program.edit.flags=[-D_GNU_SOURCE]\n"
		   "program.edit.help=[Edits text files.\n"
		   "Press F1 for the list of keys.]\n"));
	/* The text of the result has no conditions and no comments. */
	check(prints(out, text) && prints(arbo_find(out, "program"), text));
	/* The text of a node: its lines and the lines of the nodes in it. */
	check(prints(arbo_find(out, "program.edit.sources"),
		     "program.edit.sources main.c buffer.c\n"
		     "program.edit.sources console_posix.c\n"));
	/* Nodes with a condition have no such text. */
	check(!bazo_sbuf_addstr(&sb, "old") &&
	      arbo_write_nodes(t.root, &sb) == ARBO_EINVAL &&
	      !strcmp(sb.buf, "old"));

	/* The result does not need the first tree. */
	release(&t);
	n = arbo_find(out, "program.edit.flags");
	check(n && n->nr_values == 1 &&
	      !strcmp(value_at(n, 0)->file->name, "example.arbo") &&
	      value_at(n, 0)->lineno == 13);
	n = arbo_find(out, "program.edit");
	check(n && n->nr_blocks == 1 && block_at(n, 0)->lineno == 2 &&
	      !n->nr_values && n->nr_children == 6);
	check(final(out));
	arbo_free_nodes(out);
	out = NULL;

	/* A node without a kept line is not in the result. */
	check(!parse(&t,
		     "if 0\n"
		     "\ta.b 1\n"
		     "\tc {\n"
		     "\t}\n"
		     "endif\n"
		     "d {\n"
		     "\tif 0\n"
		     "\t\te 1\n"
		     "\tendif\n"
		     "}\n"
		     "f.g {\n"
		     "}\n"
		     "a.h 2\n", &msg));
	check(!arbo_eval_nodes(t.root, &ctx, &out) && final(out));
	check(prints(out, "a.h 2\nd {\n}\nf.g {\n}\n"));
	check(!arbo_find(out, "a.b") && !arbo_find(out, "c") &&
	      out->nr_children == 3);
	arbo_free_nodes(out);
	out = NULL;
	release(&t);

	/* A level of a name can be a keyword, but the whole name cannot. */
	check(!parse(&t,
		     "log.include 3\n"
		     "a.if.b 1\n"
		     "a.if 2 x\n"
		     "b.else {\n"
		     "}\n"
		     "c {\n"
		     "\td.endif 4\n"
		     "}\n", &msg));
	check(!arbo_eval_nodes(t.root, &ctx, &out) && final(out));
	check(prints(out, "log.include 3\na.if 2 x\na.if.b 1\nb.else {\n}\n"
			  "c.d.endif 4\n"));
	arbo_free_nodes(out);
	out = NULL;
	release(&t);

	/* An error gives no result. */
	check(!parse(&t, "more.a 1\nextra.y 2\nmore.b ${NOPE}\n", &msg));
	check(arbo_eval_nodes(t.root, &ctx, &out) == ARBO_EDATA && !out);
	check(said(&msg, "f:3: unknown name 'NOPE'"));

	release(&t);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&sb);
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
	struct tree t = TREE_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_item *f;
	const struct arbo_item *it;
	const struct arbo_item *in;

	check(!parse(&t, text, NULL));
	f = t.items;
	check(f->kind == ARBO_FILE &&
	      !strcmp(f->name, "f") && !f->parent && f->file == f &&
	      f->nr_items == 5 && !f->lineno && !f->comment);

	it = it_at(f, 0);
	check(it->kind == ARBO_COMMENT && !strcmp(it->comment, "head") &&
	      it->lineno == 1 && it->parent == f && it->file == f &&
	      !it->name && !it->nr_items);
	/* A row of empty lines is one item. */
	it = it_at(f, 1);
	check(it->kind == ARBO_BLANK && it->lineno == 2 && !it->comment);

	/* Only a comment line has a comment: `#` after a name is a word. */
	it = it_at(f, 2);
	check(it->kind == ARBO_VALUE && !strcmp(it->name, "a") &&
	      it->nr_words == 3 && !strcmp(it->words[0], "1") &&
	      !strcmp(it->words[1], "#") && !strcmp(it->words[2], "one") &&
	      !it->comment && it->lineno == 4 && !it->expr);

	it = it_at(f, 3);
	check(it->kind == ARBO_BLOCK && !strcmp(it->name, "b") &&
	      !it->comment && it->lineno == 5 &&
	      it->nr_items == 1);
	in = it_at(it, 0);
	check(in->kind == ARBO_VALUE && !strcmp(in->name, "c") &&
	      in->is_text && in->nr_words == 1 && !strcmp(in->words[0], "t") &&
	      in->parent == it && in->lineno == 6 &&
	      in->file == f);

	/* An `if` statement holds its branches, and a branch its lines. */
	it = it_at(f, 4);
	check(it->kind == ARBO_IF && it->lineno == 9 && it->nr_items == 3 &&
	      !it->expr && !it->comment &&
	      !it->name);
	in = it_at(it, 0);
	check(in->kind == ARBO_BRANCH && !strcmp(in->expr, "${A} == 1") &&
	      !in->comment && in->lineno == 9 &&
	      in->parent == it && in->nr_items == 1 &&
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
	release(&t);
	bazo_sbuf_release(&sb);
}

/* Empty lines: a row of them is one line in the text. */
static void blanks(void)
{
	struct tree t = TREE_INIT;
	struct arbo_item *f;
	struct arbo_item *it;

	/* The parser makes one item from a row of empty lines. */
	check(!parse(&t, "a 1\n\n\n\nb 2\n", NULL));
	f = t.items;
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
	release(&t);
}

/* The lists: the loops, and the functions that give one item. */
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
	struct tree t = TREE_INIT;
	const struct arbo_node *a;
	const struct arbo_node *b;
	const struct arbo_node *bc;
	const struct arbo_node *child;
	struct arbo_item *f;
	struct arbo_item *it;
	struct arbo_item *next;
	struct arbo_item *blk;
	struct arbo_item *cond;
	struct arbo_line *ln;
	size_t n;
	int err = 0;

	/* The items in a file: the first, the last and the neighbors. */
	check(!parse(&t, text, NULL));
	f = t.items;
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

	/* The value lines of a node, in the order of the lines. */
	a = arbo_find(t.root, "a");
	b = arbo_find(t.root, "b");
	bc = arbo_find(t.root, "b.c");
	check(a && b && bc && a->nr_values == 2 && bc->nr_values == 2);
	n = 0;
	ARBO_FOR_EACH_VALUE(ln, a) {
		check(!strcmp(ln->words[0], n ? "4" : "1") &&
		      ln->lineno == (n ? 7 : 2));
		n++;
	}
	check(n == 2 && !ln);
	n = 0;
	ARBO_FOR_EACH_VALUE(ln, bc) {
		check(!strcmp(ln->words[0], n ? "5" : "3") &&
		      !ln->branch == !n);
		n++;
	}
	check(n == 2 && !ln);
	/* A node without value lines. */
	n = 0;
	ARBO_FOR_EACH_VALUE(ln, b)
		n++;
	check(!n && !ln && !b->nr_values);

	/* The blocks of a node. */
	n = 0;
	ARBO_FOR_EACH_BLOCK(ln, b)
		check(ln->lineno == (n++ ? 12 : 3));
	check(n == 2 && !ln && b->nr_blocks == 2);
	n = 0;
	ARBO_FOR_EACH_BLOCK(ln, a)
		n++;
	check(!n && !ln);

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
	check(BAZO_LIST_FIRST_ENTRY(&b->blocks, struct arbo_line,
				    link)->lineno == 3);
	check(BAZO_LIST_LAST_ENTRY(&a->values, struct arbo_line,
				   link)->lineno == 7);
	check(BAZO_LIST_NEXT_ENTRY(a, &t.root->children, struct arbo_node,
				   link) == b);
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
			err = arbo_remove(it);
	}
	check(!err && blk->nr_items == 1 && writes(blk, "b {\n\tc 3\n}\n"));
	for (it = arbo_first(f); it && !err; it = next) {
		next = arbo_next(it);
		err = arbo_remove(it);
	}
	check(!err && !f->nr_items && !arbo_first(f) && !arbo_last(f) &&
	      writes(f, ""));
	check(same(&t, "") && sound(&t));
	release(&t);
}

/* The text that arbo_write() gives has one form. */
static void write(void)
{
	struct tree t = TREE_INIT;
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
	check(!arbo_set_comment(it_at(t.items, 0), "y") &&
	      !arbo_set_comment(it_at(t.items, 1), "z"));
	check(writes(t.items, "# y\n# z\n"));
	release(&t);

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
	check(!arbo_write(t.items, &sb) && !strcmp(sb.buf, "old:a 1\n"));
	release(&t);

	/* A string in quotes, for an expression. */
	bazo_sbuf_setlen(&sb, 0);
	check(!arbo_quote("", &sb) && !strcmp(sb.buf, "\"\""));
	check(!arbo_quote("a \"b\" $c ${d} \\ \n\t\r'#{}$", &sb));
	check(!strcmp(sb.buf,
		      "\"\"\"a \\\"b\\\" $c \\${d} \\\\ \\n\\t\\r'#{}$\""));
	bazo_sbuf_release(&sb);
}

/* Is `want` the first value of the node at `path`, after an evaluation? */
static int gives(struct tree *t, const struct var *user,
		 const char *path, const char *want)
{
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)user, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t i;
	size_t j;
	int ok;

	ok = !arbo_eval(arbo_find(nodes(t), path), &ctx, &vals);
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
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(os_lookup, "linux", &msg);
	struct arbo_node *out = NULL;
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct arbo_item *file = NULL;
	struct arbo_item *block = NULL;
	struct arbo_item *branch = NULL;
	struct arbo_item *inner = NULL;
	struct arbo_item *it = NULL;
	size_t i;

	check(!arbo_new_items("example.arbo", &t.items));
	file = t.items;
	check(file && file->kind == ARBO_FILE && !file->nr_items);
	check(!arbo_add_comment(file, NULL, "The text editor of the project.",
				&it));
	check(it && it->kind == ARBO_COMMENT && it->parent == file &&
	      !it->lineno);
	check(!arbo_add_block(file, NULL, "program.edit", &block));
	check(!arbo_add_value(block, NULL, "version", version, 1, NULL));
	check(!arbo_add_value(block, NULL, "summary", summary, 1, NULL));
	/* A word with a lookup is added as text. */
	check(!add_lines(block, NULL, "package edit-${version}.tar.gz\n",
			 &msg));
	check(!arbo_add_value(block, NULL, "sources", sources, 2, &it));
	check(it && it->nr_words == 2 && !strcmp(it->words[1], "buffer.c") &&
	      !it->words[2]);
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

	/* The nodes are the same as the ones of a parsed file. */
	check(gives(&t, os_linux, "program.edit.sources",
		    "[main.c][buffer.c]\n[console_posix.c]\n"));
	check(gives(&t, os_windows, "program.edit.sources",
		    "[main.c][buffer.c]\n[console_win.c]\n"));
	check(gives(&t, os_linux, "program.edit.flags", "[-D_GNU_SOURCE]\n"));
	check(gives(&t, os_windows, "program.edit.flags", ""));
	check(!arbo_eval_nodes(t.root, &ctx, &out) && final(out));
	check(arbo_find(out, "program.edit.flags") &&
	      !arbo_find(out, "program.edit.libs"));
	check(!strcmp(value_at(arbo_find(out, "program.edit.package"),
			       0)->words[0], "edit-1.10.tar.gz"));
	arbo_free_nodes(out);
	out = NULL;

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
	check(it && !strcmp(it->name, "file.0.flags"));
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
	check(arbo_eval(arbo_find(nodes(&t), "program.edit.bad"), &ctx,
			&vals) == ARBO_EDATA);
	check(said(&msg, "example.arbo: unknown name 'NOPE'") && !vals.nr);
	arbo_values_release(&vals);
	release(&t);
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
	struct tree t = TREE_INIT;
	struct arbo_item *file;
	struct arbo_item *list;
	struct arbo_item *stmt;
	struct arbo_item *note;
	struct arbo_item *it = NULL;
	struct arbo_item *br = NULL;
	const struct arbo_node *n;

	check(!parse(&t, text, NULL));
	file = t.items;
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
	n = arbo_find(nodes(&t), "list.item");
	check(n && n->nr_values == 3 && !value_at(n, 1)->lineno &&
	      !strcmp(value_at(n, 1)->words[0], "b") &&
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
	n = arbo_find(nodes(&t), "list");
	check(n && n->nr_blocks == 2 && block_at(n, 0)->lineno == 3 &&
	      !block_at(n, 1)->lineno && block_at(n, 1)->branch);

	/* Remove lines. The first branch goes only with its `if`. */
	check(arbo_remove(it_at(stmt, 0)) == ARBO_EINVAL);
	check(arbo_remove(NULL) == ARBO_EINVAL);
	check(arbo_remove(file) == ARBO_EINVAL);
	check(!arbo_remove(it_at(stmt, 1)) && stmt->nr_items == 2);
	check(!arbo_remove(it_at(file, 1)) && !arbo_find(nodes(&t), "name"));
	check(!arbo_remove(it) &&
	      arbo_find(nodes(&t), "list")->nr_blocks == 1 && sound(&t));
	check(!arbo_remove(it_at(stmt, 1)) && stmt->nr_items == 1);
	check(!arbo_remove(stmt) && !arbo_find(nodes(&t), "flag"));
	check(!arbo_remove(list) && !arbo_find(nodes(&t), "list") &&
	      !arbo_find(nodes(&t), "list.item") && sound(&t));
	check(writes(file, "# new settings\n\nnote b\n"));
	check(!arbo_remove(it_at(file, 0)) &&
	      !arbo_remove(it_at(file, 0)));
	check(writes(file, "note b\n") && nodes(&t)->nr_children == 1);
	check(!arbo_remove(it_at(file, 0)) && writes(file, "") &&
	      !nodes(&t)->nr_children && sound(&t));
	release(&t);
}

/* An item moves to another place, also in another file. */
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
	struct tree t = TREE_INIT;
	struct tree other = TREE_INIT;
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
	int i;

	check(!parse(&t, text, NULL) && !parse_as(&other, "g", "x 5\n", NULL));
	f = t.items;
	g = other.items;
	blk = it_at(f, 2);
	stmt = it_at(f, 4);
	in = it_at(blk, 1);

	/* A line goes under a new condition. */
	line = it_at(f, 1);
	check(!arbo_add_if(f, line, "${A} == 1", &br));
	check(!arbo_move(line, br, NULL) && line->parent == br && sound(&t));
	check(writes(it_at(f, 1), "if ${A} == 1\n\tx 1\nendif\n"));
	check(line->lineno == 2 && f->nr_items == 5 &&
	      value_at(arbo_find(nodes(&t), "x"), 0)->lineno == 2);
	check(gives(&t, vars, "x", "[1]\n[2]\n[4]\n"));

	/* Into a branch, before one of its lines: the values change places. */
	line = it_at(f, 3);
	check(!arbo_move(line, it_at(stmt, 1), it_at(it_at(stmt, 1), 0)));
	check(same(&t, "x=[1]\nx=[3]\nx=[2]\nx=[4]\na.b=[1]\n"
		   "a.b=[2]\n") && sound(&t));
	check(value_at(arbo_find(nodes(&t), "x"), 2)->lineno == 9 &&
	      !pos_of(line) && line->parent == it_at(stmt, 1));
	/* Out of a branch, to the start of the file. */
	line = it_at(it_at(stmt, 0), 0);
	check(!arbo_move(line, f, it_at(f, 0)) && !it_at(stmt, 0)->nr_items);
	check(same(&t, "x=[3]\nx=[1]\nx=[2]\nx=[4]\na.b=[1]\n"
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
	check(same(&t, "x=[3]\nx=[1]\nx=[2]\nx=[4]\na.b=[2]\n"
		   "a.b=[1]\n") && sound(&t));
	/* An `if` statement moves with its lines, also to another file. */
	check(!arbo_add_block(g, NULL, "a", &blk2));
	check(!arbo_move(in, blk2, NULL) && !blk->nr_items && sound(&t) &&
	      sound(&other));
	check(in->file == g && !in->lineno && it_at(in, 0)->file == g &&
	      !it_at(in, 0)->lineno && line->file == g && !line->lineno &&
	      in->parent == blk2);
	check(same(&other, "x=[5]\na.b=[2]\na.b=[1]\n") &&
	      !arbo_find(nodes(&t), "a.b"));
	check(writes(g, "x 5\na {\n\tif ${A}\n\t\tb 2\n\t\tb 1\n\tendif\n"
		     "}\n") && writes(blk, "a {\n}\n"));
	line = it_at(g, 0);
	check(!arbo_move(line, f, it_at(f, 0)) && line->file == f &&
	      !line->lineno && it_at(f, 1)->lineno == 1 && sound(&t));
	check(same(&t, "x=[5]\nx=[3]\nx=[1]\nx=[2]\nx=[4]\na\n"));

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
	check(unchanged(&t, &was) && sound(&other));
	/* And back. */
	check(!arbo_move(in, blk, NULL) && in->file == f && sound(&t) &&
	      writes(g, "a {\n}\n"));
	check(writes(blk, "a {\n\tif ${A}\n\t\tb 2\n\t\tb 1\n\tendif\n}\n"));
	release(&t);

	/* The limit of 64 `if` statements holds after a move too. */
	check(!bazo_sbuf_addstr(&deep, "x 1\nif 1\nendif\n"));
	for (i = 0; i < 63; i++)
		check(!bazo_sbuf_addstr(&deep, "if 1\n"));
	for (i = 0; i < 63; i++)
		check(!bazo_sbuf_addstr(&deep, "endif\n"));
	check(!parse(&t, deep.buf, NULL));
	f = t.items;
	for (br = it_at(f, 2); br->nr_items; br = it_at(br, 0))
		;
	check(br->kind == ARBO_BRANCH);
	/* 63 around the branch and one more is 64. */
	check(!arbo_move(it_at(f, 1), br, NULL) && sound(&t));
	check(!add_lines(f, NULL, "if 1\nif 1\nendif\nendif\n", NULL));
	check(arbo_move(it_at(f, 2), br, NULL) == ARBO_EINVAL);
	check(!arbo_move(it_at(f, 0), it_at(it_at(br, 0), 0), NULL) &&
	      f->nr_items == 2 && sound(&t));
	release(&t);
	release(&other);
	bazo_sbuf_release(&was);
	bazo_sbuf_release(&deep);
}

/* Lines of text become items at a place of a file. */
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
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct bazo_sbuf deep = BAZO_SBUF_INIT;
	struct arbo_item *f;
	struct arbo_item *blk;
	struct arbo_item *it;
	int i;

	check(!parse(&t, "a {\n b 1\n b 2\n}\nif 1\nelse\nendif\n", NULL));
	f = t.items;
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
	check(blk->nr_items == 7 && !it->lineno && it->file == f);
	check(arbo_find(nodes(&t), "a.p") && arbo_find(t.root, "a.y") &&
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
	check(!arbo_add_items(f, NULL, NULL, 0, &msg) &&
	      !add_lines(f, it_at(f, 0), "", &msg) &&
	      unchanged(&t, &was));

	/* An error leaves the items as they were. */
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
	release(&t);

	/* The limit of 64 `if` statements holds at every place. */
	for (i = 0; i < 64; i++)
		check(!bazo_sbuf_addstr(&deep, "if 1\n"));
	for (i = 0; i < 64; i++)
		check(!bazo_sbuf_addstr(&deep, "endif\n"));
	check(!parse(&t, deep.buf, NULL));
	for (it = t.items; it->nr_items; it = it_at(it, 0))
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
	release(&t);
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
	struct tree t = TREE_INIT;
	struct arbo_node *out1 = NULL;
	struct arbo_node *out2 = NULL;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, NULL) && !arbo_eval_nodes(t.root, &ctx, &out1);
	if (ok) {
		arbo_simplify(t.items);
		ok = writes(t.items, want) && sound(&t) &&
		     !arbo_eval_nodes(nodes(&t), &ctx, &out2);
	}
	if (ok) {
		dump(out1, &a);
		dump(out2, &b);
		ok = !strcmp(a.buf, b.buf);
	}
	/* A second call finds nothing. */
	if (ok)
		arbo_simplify(t.items);
	ok = ok && writes(t.items, want);
	release(&t);
	arbo_free_nodes(out1);
	out1 = NULL;
	arbo_free_nodes(out2);
	out2 = NULL;
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
	return ok;
}

static void simplify(void)
{
	struct tree t = TREE_INIT;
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
	arbo_simplify(t.items);
	check(sound(&t));
	check(same(&t, "a=[1]\na=[2]\na=[3]\na=[4]\nb.c=[1]\nb.c=[2]\n"
		   "d=[1]\n"));
	check(writes(t.items,
		     "if ${B}\n\ta 1\n\tb.c 1\n\tb {\n\t\tc 2\n\t}\nelse\n"
		     "\ta 2\n\td 1\n\ta 3\nendif\na 4\n"));
	release(&t);
	check(!parse(&t, "if ${A}\n a 1\nelse\n a 2\nendif\n"
		     "if ${A}\n a 3\nelse\n a 4\nendif\n", NULL));
	arbo_simplify(t.items);
	check(sound(&t));
	check(same(&t, "a=[1]\na=[3]\na=[2]\na=[4]\n"));
	release(&t);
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
	f = t.items;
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
	release(&t);
}

/* Each allocation of a parse fails once. Then there is no tree. */
static void nomem_parse(void)
{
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
	static const char *const files[] = {
		D "x.arbo", "x 1\nif ${A}\n\tinclude y.arbo\nendif\n",
		D "y.arbo", "y 1\n",
		D "bad.arbo", "a {\n",
		NULL
	};
	struct arbo_item *items = NULL;
	struct arbo_node *root = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int err;
	int n;

	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = scan("f", text, &items, &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !items);
	}
	check(n > 30 && n < 1000 && items && !msg.len);
	/* The nodes of these items. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_expand_items(items, NULL, &root, &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !root);
	}
	check(n > 10 && n < 1000 && !msg.len);
	check(has(root,
		  "a.b.src=?\na.b.help=[line one\nline two]\n"
		  "a.b.old.a=[2]\na.b.c.d.e\na.b.f=[3]\na.b.g=[4]\n"));
	arbo_free_nodes(root);
	arbo_free_items(items);
	items = NULL;
	root = NULL;

	/* The message of a syntax error needs memory too. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = scan("f", "h {\n i 1\n j \"x\n}\n", &items, &msg);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && !items);
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA && !items &&
	      said(&msg, "f:3: '\"' without the closing '\"'"));
	bazo_sbuf_setlen(&msg, 0);

	/* Files that are included, and one of them with an error. */
	put(files);
	check(!scan(D "f", "p {\n include x.arbo\n}\n"
		    "include y.arbo\ninclude x.arbo\n", &items, &msg));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_expand_items(items, NULL, &root, &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !root);
	}
	check(n > 30 && n < 1000 && !msg.len &&
	      has(root, "p.x=[1]\np.y=[1]\ny=[1]\ny=[1]\nx=[1]\n"));
	arbo_free_nodes(root);
	arbo_free_items(items);
	root = NULL;
	check(!scan(D "f", "a 1\ninclude bad.arbo\n", &items, &msg));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_expand_items(items, NULL, &root, &msg);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && !root);
	}
	check(n > 10 && n < 1000 && err == ARBO_EDATA && !root &&
	      said(&msg, D "bad.arbo:1: '{' without '}'\n"
		   "  included from " D "f:2"));
	arbo_free_items(items);
	drop(files);
	bazo_sbuf_release(&msg);
}

/* Each allocation of an evaluation fails once. Then there is no result. */
static void nomem_eval(void)
{
	static const char text[] =
		"old 1\n"
		"if defined ${C} && ${A} && ${X} == 16\n"
		"  a.b {\n"
		"    src x.c ${C} \"${C} ${T}\" -I${T}\n"
		"    if ${T} eq \"linux\"\n"
		"      src y.c\n"
		"    endif\n"
		"  }\n"
		"  one ${T}\n"
		"endif\n";
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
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
	const struct arbo_line *line = NULL;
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

	/* The whole tree. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_nodes(t.root, &ctx, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !out);
	}
	check(n > 20 && n < 1000 && final(out));
	check(has(out,
		  "old=[1]\n"
		  "a.b.src=[x.c][x][y][x y linux][-Ilinux]\na.b.src=[y.c]\n"
		  "one=[linux]\n"));
	/* The text of the result: the buffer keeps its bytes. */
	check(!bazo_sbuf_addstr(&path, "old:"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_write_nodes(out, &path);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !strcmp(path.buf, "old:"));
	}
	check(n > 1 && n < 1000 &&
	      !strcmp(path.buf + 4,
		      "old 1\n"
		      "a.b.src x.c x y \"x y linux\" -Ilinux\n"
		      "a.b.src y.c\n"
		      "one linux\n"));

	/* An error whose message cannot be written. */
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
	check(!parse(&t, "x ${NOPE}\n", &msg));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_nodes(t.root, &ctx, &out);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && !out);
	}
	check(n > 1 && n < 1000 && err == ARBO_EDATA);
	check(said(&msg, "f:1: unknown name 'NOPE'") && !out);

	/* The search in the tree, without a lookup function. */
	release(&t);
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
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_lookup(&none, t.root, "*.^*.flags", ARBO_TEXT,
				  &found);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && found.nr == 7);
	}
	/* 4 names lead to the root, and its value has 3 words. */
	check(n > 10 && n < 1000 && found.nr == 10 &&
	      !strcmp(found.v[9], "/usr x"));
	bazo_svec_release(&found);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_nodes(t.root, &none, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && !out);
	}
	check(n > 20 && n < 1000 && final(out));
	check(has(out,
		   "dir=[/usr]\n"
		   "flags=[-I/usr/include][-O2]\n"
		   "program.flags=[-I/usr/include][-O2][/usr x]\n"
		   "program.run=[cc][-I/usr/include][-O2][/usr x]\n"
		   "on=[1]\n"));
	/* A loop whose message cannot be written. */
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
	check(!parse(&t, "p {\n\tx ${y}\n\ty ${^p.x}\n}\n", &msg));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_nodes(t.root, &none, &out);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && !out);
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA);
	check(said(&msg, "f:2: loop: y -> p.x -> y") && !out);

	release(&t);
	arbo_free_nodes(out);
	out = NULL;
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&path);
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

/* A change of the node tree, when memory runs out. */
static void nomem_nodes(void)
{
	static const char text[] =
		"a 1\n"
		"tool {\n"
		"\tif ${a}\n"
		"\t\tx ${a} \"b c\"\n"
		"\telse\n"
		"\t\tin.y 1\n"
		"\tendif\n"
		"\tin.y 2\n"
		"}\n"
		"p {\n"
		"\tif ${a}\n"
		"\t\tat 3\n"
		"\tendif\n"
		"}\n";
	static const char was[] = "a=[1]\ntool.x=[1][b c]\ntool.in.y=[2]\n"
		"p.at=[3]\n";
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct arbo_node *copy = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	struct arbo_node *p;
	int err;
	int n;

	check(!parse(&t, text, &msg));
	p = arbo_find(t.root, "p");
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_copy_node(arbo_find(t.root, "tool"), p, "new",
				     line_of(arbo_find(p, "at")), &copy);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !copy && !arbo_child(p, "new"));
		check(!arbo_eval_nodes(t.root, &ctx, &out) && has(out, was));
		arbo_free_nodes(out);
	}
	check(n > 5 && n < 1000 && copy && copy == arbo_child(p, "new"));
	check(!arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "a=[1]\ntool.x=[1][b c]\ntool.in.y=[2]\np.at=[3]\n"
		  "p.new.x=[1][b c]\np.new.in.y=[2]\n"));
	arbo_free_nodes(out);
	arbo_remove_node(copy);

	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_set_value(p, "new.at", "${a} \"b c\"", "me", 0);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM);
		check(!arbo_eval_nodes(t.root, &ctx, &out) && has(out, was));
		arbo_free_nodes(out);
	}
	check(n > 5 && n < 1000);
	check(!arbo_eval_nodes(t.root, &ctx, &out) &&
	      has(out, "a=[1]\ntool.x=[1][b c]\ntool.in.y=[2]\np.at=[3]\n"
		  "p.new.at=[1][b c]\n"));
	arbo_free_nodes(out);

	check(!bazo_svec_push(&words, "old"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_get_words(line_of(arbo_find(p, "new.at")), &words);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && words.nr == 1);
	}
	check(n > 2 && n < 1000 && words.nr == 3 &&
	      !strcmp(words.v[1], "${a}") && !strcmp(words.v[2], "b c"));
	release(&t);
	bazo_svec_release(&words);
	bazo_sbuf_release(&msg);
}

/* The text for nomem_edit(). */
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
#define NR_CHANGES 15

/* The edit of change() that moves a line. */
#define MOVE 11

/* Do the edit number `op` on the items of `edited`. */
static int change(struct tree *t, int op)
{
	static const char *const w[] = { "x y", "${z}" };
	static const char frag[] =
		"n.m ${A} \"q\" # c\n# d\nb {\n e\n | f\n}\n"
		"if ${B} || !${A}\n g 1\nelse\n # h\nendif\n";
	struct arbo_item *f = t->items;
	struct arbo_item *blk = it_at(f, 1);
	struct arbo_item *stmt = it_at(f, 3);

	switch (op) {
	case 0:
		return arbo_add_include(blk, it_at(blk, 1), "a b", NULL);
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
	case 12:
		return arbo_set_comment(it_at(f, 0), "another comment");
	case MOVE:
		/* `c 1` goes into the `elif` branch, which has no line. */
		return arbo_move(it_at(it_at(it_at(f, 2), 0), 0),
				 it_at(stmt, 1), NULL);
	case 13:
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

/* Each allocation of an edit fails once. The items stay as they were. */
static void nomem_edit(void)
{
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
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
		check(!arbo_write(t.items, &was));
		for (n = 1; n < 1000; n++) {
			test_fail_alloc(n);
			err = change(&t, op);
			test_fail_alloc(0);
			if (!err)
				break;
			check(err == ARBO_ENOMEM && writes(t.items, was.buf) &&
			      linked(t.items));
		}
		/* The edit needs memory, but a move does not. */
		check((op == MOVE ? n == 1 : n > 1) && n < 1000 &&
		      linked(t.items) && (!op || sound(&t)));
		bazo_sbuf_setlen(&sb, 0);
		check(!arbo_write(t.items, &sb) && strcmp(sb.buf, was.buf));
		total += n;
		release(&t);
	}
	check(total > 80);

	/* A removal needs no memory. */
	check(!parse(&t, edited, NULL));
	test_fail_alloc(1);
	check(!arbo_remove(it_at(t.items, 3)) &&
	      !arbo_remove(it_at(t.items, 1)));
	test_fail_alloc(0);
	check(sound(&t));
	release(&t);

	/* The text of an item: the buffer keeps its bytes. */
	check(!parse(&t, edited, NULL));
	bazo_sbuf_release(&sb);
	check(!bazo_sbuf_addstr(&sb, "old:"));
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_write(t.items, &sb);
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
	release(&t);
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
	check(!arbo_eval_nodes(t.root, &ctx, &out));
	dump(out, &was);
	arbo_free_nodes(out);
	out = NULL;
	/*
	 * arbo_simplify() needs no memory. So the allocation that is set to
	 * fail is still the next one after the call.
	 */
	test_fail_alloc(1);
	arbo_simplify(t.items);
	mem = bazo_malloc(1);
	check(!mem);
	free(mem);
	test_fail_alloc(0);
	check(sound(&t) && !arbo_eval_nodes(nodes(&t), &ctx, &out));
	bazo_sbuf_setlen(&sb, 0);
	dump(out, &sb);
	check(!strcmp(sb.buf, was.buf));
	arbo_free_nodes(out);
	out = NULL;
	check(t.items->nr_items == 3 &&
	      it_at(it_at(t.items, 0), 0)->nr_items == 77 &&
	      it_at(t.items, 1)->nr_items == 47 &&
	      it_at(it_at(t.items, 2), 0)->nr_items == 47 &&
	      it_at(it_at(t.items, 2), 1)->nr_items == 47);
	release(&t);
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
	struct tree t = TREE_INIT;
	struct tree t2 = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;

	make("a {\n\tb 1 2\n}\n");
	check(!parse_file(&t, "test-arbo.tmp", NULL, &msg));
	check(same(&t, "a.b=[1][2]\n") && !msg.len);
	check(!strcmp(t.items->name, "test-arbo.tmp"));
	release(&t);

	/* A file that cannot be read gives the code, without a message. */
	check(parse_file(&t, "test-arbo.missing", NULL, &msg) ==
	      ARBO_ENOENT);
	check(!msg.len && !t.items);

	make("c 3\nd \"x\n");
	check(parse_file(&t, "test-arbo.tmp", NULL, &msg) == ARBO_EDATA);
	check(said(&msg, "test-arbo.tmp:2: '\"' without the closing '\"'"));
	check(!t.items && !t.root);

	/* Read a file, change it and write it. */
	make("# old\r\n\r\n\r\nprogram.edit {\r\n  #c \r\n"
	     "  sources   a.c\r\n}");
	check(!parse_file(&t, "test-arbo.tmp", NULL, &msg));
	check(!arbo_add_text(it_at(t.items, 2), NULL, "help", "x\ny",
			     NULL));
	check(!arbo_write_file(t.items, "test-arbo.tmp"));
	check(!bazo_read_file("test-arbo.tmp", &sb));
	check(!strcmp(sb.buf, "# old\n\nprogram.edit {\n\t#c\n\tsources a.c\n"
		      "\thelp\n\t\t| x\n\t\t| y\n}\n"));
	/* The file that is written gives the same tree. */
	check(!parse_file(&t2, "test-arbo.tmp", NULL, &msg) &&
	      writes(t2.items, sb.buf) &&
	      same(&t2, "program.edit.sources=[a.c]\n"
		   "program.edit.help=[x\ny]\n"));
	/* An empty file. */
	check(!arbo_remove(it_at(t.items, 2)) &&
	      !arbo_remove(it_at(t.items, 0)));
	check(!arbo_write_file(t.items, "test-arbo.tmp"));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-arbo.tmp", &sb) && !sb.len);

	/* Only a file can be written, and the directory must be there. */
	check(arbo_write_file(it_at(t2.items, 0), "test-arbo.tmp") ==
	      ARBO_EINVAL);
	check(arbo_write_file(t2.items, "test-arbo.missing/x") ==
	      ARBO_ENOENT);
	test_fail_alloc(1);
	check(arbo_write_file(t2.items, "test-arbo.tmp") == ARBO_ENOMEM);
	test_fail_alloc(0);
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_read_file("test-arbo.tmp", &sb) && !sb.len);
	remove("test-arbo.tmp");
	release(&t);
	release(&t2);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&sb);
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
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf was = BAZO_SBUF_INIT;
	struct arbo_item *blk;
	struct arbo_node *root = NULL;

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
	check(bad_as(D "f", "\ninclude open.arbo\n",
		     D "open.arbo:2: '{' without '}'\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "include if.arbo\n",
		     D "if.arbo:1: 'if' without 'endif'\n"
		     "  included from " D "f:1"));
	check(bad_as(D "f", "a {\ninclude close.arbo\n}\n",
		     D "close.arbo:1: '}' without a block\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "if 1\ninclude else.arbo\nendif\n",
		     D "else.arbo:1: 'else' without 'if'\n"
		     "  included from " D "f:2"));
	check(bad_as(D "f", "if 1\ninclude endif.arbo\nendif\n",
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

	/* A new line: the file is read when the nodes are made. */
	check(!parse_as(&t, D "f", "b 1\na {\n\tc 1\n\tc 2\n}\n", &msg));
	blk = it_at(t.items, 1);
	show(&t, &was);
	check(!add_lines(blk, it_at(blk, 1), "include deep.arbo\n", &msg));
	check(arbo_expand_items(t.items, NULL, &root, &msg) == ARBO_EDATA &&
	      !root);
	check(said(&msg, D "sub/bad.arbo:2: '\"' without the closing '\"'\n"
		   "  included from " D "deep.arbo:3\n"
		   "  included from " D "f"));
	check(arbo_expand_items(t.items, NULL, &root, NULL) == ARBO_EDATA &&
	      !root);
	check(!arbo_remove(it_at(blk, 1)) && unchanged(&t, &was));
	release(&t);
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
	struct tree t = TREE_INIT;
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
	check(!parse_file(&t, D "n0", NULL, &msg) &&
	      same(&t, "x=[401]\n") && sound(&t));
	release(&t);
	/* The message has all the `include` lines. */
	check(!bazo_write_file(path.buf, "include\n", 8));
	check(parse_file(&t, D "n0", NULL, &msg) == ARBO_EDATA && !t.items);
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
	release(&t);
	bazo_sbuf_release(&msg);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&text);
}

/* Is `want` the text of the lines in a node of a text? */
static int picks(const char *text, const char *node, const char *want)
{
	struct tree t = TREE_INIT;
	int ok;

	ok = !scan_node(text, node, &t.items, NULL) && writes(t.items, want) &&
	     nodes(&t) && sound(&t);
	release(&t);
	return ok;
}

/* A program reads only the lines in one node of a file. */
static void one_node(void)
{
	static const char text[] =
		"port 1\n"
		"a {\n"
		"\tx 1\n"
		"\t# in a\n"
		"\tif ${x}\n"
		"\t\ty 2\n"
		"\tendif\n"
		"}\n"
		"# not in a\n"
		"a 3\n"
		"if ${port}\n"
		"\tport 4\n"
		"\ta.x 5\n"
		"elif ${x}\n"
		"\tport 6\n"
		"else\n"
		"\ta {\n"
		"\t\tb.c {\n"
		"\t\t\td 7\n"
		"\t\t}\n"
		"\t}\n"
		"endif\n"
		"\n"
		"a.b {\n"
		"\tc.d 8\n"
		"\te 9\n"
		"}\n"
		"if 1\n"
		"\tab.x 10\n"
		"endif\n"
		"a.b.c.d 11\n";
	static const char *const none[] = { "port", "b", "a.b.e", "a.x", "a.",
					    ".a", "", "a.b.c.d.e", NULL };
	static const char *const files[] = {
		D "f.arbo", "a {\n\tinclude x.arbo\n\ty ${x} ${.x}\n}\n"
			    "b {\n\tinclude none.arbo\n}\n"
			    "x 2\n",
		D "x.arbo", "x 1\na.x 3\n",
		NULL
	};
	struct tree t = TREE_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct arbo_node *out = NULL;
	size_t i;

	check(picks(text, NULL, text));
	check(picks(text, "a", "x 1\n# in a\nif ${x}\n\ty 2\nendif\n"
			       "if ${port}\n\tx 5\nelif ${x}\nelse\n"
			       "\tb.c {\n\t\td 7\n\t}\nendif\n"
			       "b {\n\tc.d 8\n\te 9\n}\nb.c.d 11\n"));
	check(picks(text, "a.b", "if ${port}\nelif ${x}\nelse\n"
				 "\tc {\n\t\td 7\n\t}\nendif\n"
				 "c.d 8\ne 9\nc.d 11\n"));
	check(picks(text, "a.b.c", "if ${port}\nelif ${x}\nelse\n"
				   "\td 7\nendif\nd 8\nd 11\n"));
	check(picks(text, "ab", "if 1\n\tx 10\nendif\n"));
	for (i = 0; none[i]; i++)
		check(picks(text, none[i], ""));

	/* The lines keep their numbers, and other names are not known. */
	check(!scan_node("x 1\na.b {\n\ty 1\n\tz ${x}\n}\n", "a", &t.items,
			 &msg));
	check(it_at(t.items, 0)->nr_levels == 1 &&
	      it_at(it_at(t.items, 0), 1)->lineno == 4 &&
	      arbo_eval_nodes(nodes(&t), &ctx, &out) == ARBO_EDATA && !out &&
	      said(&msg, "f:4: unknown name 'x'"));
	release(&t);

	/* The syntax of all lines is checked. */
	bazo_sbuf_setlen(&msg, 0);
	check(scan_node("a {\n\tx 1\n}\nb {\n", "a", &t.items, &msg) ==
	      ARBO_EDATA && !t.items && said(&msg, "f:4: '{' without '}'"));

	/* Only the files in the node are read. They have all their lines. */
	put(files);
	bazo_sbuf_setlen(&msg, 0);
	check(!arbo_parse_file(D "f.arbo", "a", &t.items, &msg) &&
	      !arbo_eval_nodes(nodes(&t), &ctx, &out) &&
	      prints(out, "x 1\na.x 3\ny 1 1\n") && said(&msg, ""));
	arbo_free_nodes(out);
	release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
}

/*
 * Parse the text as a file next to the files of the test, and evaluate it.
 * Is `want` the text of the result, or the message of the error?
 */
static int becomes(const char *text, const char *want)
{
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	int ok;

	ok = !parse_as(&t, D "f", text, &msg) && sound(&t);
	if (ok && !arbo_eval_nodes(t.root, &ctx, &out))
		ok = prints(out, want) && final(out);
	else
		ok = said(&msg, want);
	release(&t);
	arbo_free_nodes(out);
	out = NULL;
	bazo_sbuf_release(&msg);
	return ok;
}

/* An `include` is one item. The lines of its file are only in the nodes. */
static void include(void)
{
	static const char text[] =
		"port 1\n"
		"site {\n"
		"\tinclude parts/site.arbo\n"
		"\tlast 1\n"
		"}\n"
		"include \"parts/a b.arbo\"\n";
	static const char *const files[] = {
		D "main.arbo", text,
		D "parts/site.arbo", "name x\nblog {\n\tinclude blog.arbo\n}\n",
		D "parts/blog.arbo", "port 3",
		D "parts/a b.arbo", "port 4\n",
		D "dirs/more/x.arbo", "x 1\ninclude y.arbo\n",
		D "dirs/more/y.arbo", "y 1\n",
		D "dirs/y.arbo", "y 2\n",
		NULL
	};
	static const char *const dirs[] = { D "none", D "dirs", D "dirs/more",
					    NULL };
	struct tree t = TREE_INIT;
	struct arbo_item *f = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const struct arbo_item *it;
	const struct arbo_line *line;

	/* For the items, no other file is read. */
	put(files);
	check(arbo_parse_file(D "none.arbo", NULL, &f, &msg) == ARBO_ENOENT &&
	      !f && !msg.len);
	check(!arbo_parse_file(D "main.arbo", NULL, &f, &msg) &&
	      said(&msg, ""));
	it = it_at(it_at(f, 1), 0);
	check(it->kind == ARBO_INCLUDE && it->nr_words == 1 &&
	      !strcmp(it->words[0], "parts/site.arbo") && it->lineno == 3 &&
	      !it->nr_items && !it->name);
	check(writes(f, text));

	t.items = f;
	check(same(&t, "port=[1]\nport=[4]\nsite.name=[x]\n"
		   "site.blog.port=[3]\nsite.last=[1]\n") && sound(&t));
	/* Each line has its file, and each file the line that includes it. */
	line = value_at(arbo_find(t.root, "site.blog.port"), 0);
	check(line->lineno == 1 &&
	      !strcmp(line->file->name, D "parts/blog.arbo") &&
	      line->file->lineno == 3 &&
	      !strcmp(line->file->from->name, D "parts/site.arbo") &&
	      line->file->from->lineno == 3 &&
	      !strcmp(line->file->from->from->name, D "main.arbo") &&
	      !line->file->from->from->from);
	line = value_at(arbo_find(t.root, "port"), 0);
	check(line->lineno == 1 && !line->file->from);
	/* The items did not change. */
	check(writes(f, text));
	release(&t);

	/* A program adds an `include`. The file does not have to be there. */
	check(!arbo_new_items(D "f", &t.items));
	check(!arbo_add_include(t.items, NULL, "no \"such\" ${file}", &f) &&
	      f->kind == ARBO_INCLUDE && !f->lineno &&
	      writes(t.items, "include \"no \\\"such\\\" \\${file}\"\n"));
	check(arbo_expand_items(t.items, NULL, &t.root, &msg) == ARBO_EDATA &&
	      said(&msg, D "f: cannot read 'no \"such\" ${file}': "
			 "No such file or directory") && !t.root);
	check(arbo_add_include(t.items, NULL, "", NULL) == ARBO_EINVAL &&
	      arbo_add_include(f, NULL, "x", NULL) == ARBO_EINVAL &&
	      arbo_add_include(NULL, NULL, "x", NULL) == ARBO_EINVAL);
	check(!arbo_add_include(t.items, f, "parts/blog.arbo", NULL) &&
	      !arbo_remove(f) && same(&t, "port=[3]\n") && sound(&t));
	release(&t);

	/* The directory of the file with the line is before the others. */
	bazo_sbuf_setlen(&msg, 0);
	check(!parse_in(&t, D "f", "include x.arbo\n", 15, dirs, &msg) &&
	      has(t.root, "x=[1]\ny=[1]\n"));
	line = value_at(arbo_find(t.root, "y"), 0);
	check(!strcmp(line->file->name, D "dirs/more/y.arbo"));
	release(&t);
	check(!parse_in(&t, D "f", "include y.arbo\n", 15, dirs, &msg) &&
	      has(t.root, "y=[2]\n"));
	release(&t);
	drop(files);
	bazo_sbuf_release(&msg);
}

/*
 * An `include` stands for the lines of its file, with one rule: a block has
 * a file only once in the same `if`.
 */
static void include_once(void)
{
	static const char *const files[] = {
		D "log.arbo", "log {\n\tname log\n}\nlist log\n",
		D "nvs.arbo", "include log.arbo\nlist nvs\n",
		D "wifi.arbo", "include log.arbo\ninclude nvs.arbo\n"
			       "list wifi\n",
		D "leaf.arbo", "leaf ${v}\n",
		D "two.arbo", "include leaf.arbo\ninclude leaf.arbo\n",
		D "nvs_if.arbo", "if ${A}\n\tinclude leaf.arbo\nendif\n",
		D "wifi_if.arbo", "if ${B}\n\tinclude leaf.arbo\nendif\n",
		D "deep.arbo", "v 7\ninclude nvs_if.arbo\n",
		NULL
	};
	struct tree t = TREE_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	int i;

	put(files);
	/* One block, no `if`: the second include adds nothing. */
	check(becomes("include nvs.arbo\ninclude wifi.arbo\n"
		      "include log.arbo\n",
		      "log.name log\nlist log\nlist nvs\nlist wifi\n"));
	check(becomes("include log.arbo\ninclude ./log.arbo\n"
		      "include \"log.arbo\"\n",
		      "log.name log\nlist log\n"));
	/* Another block has the file for itself, with its own values. */
	check(becomes("v 1\ninclude leaf.arbo\n"
		      "a {\n\tv 2\n\tinclude leaf.arbo\n"
		      "\tb {\n\t\tv 3\n\t\tinclude leaf.arbo\n\t}\n}\n",
		      "v 1\nleaf 1\na.v 2\na.leaf 2\na.b.v 3\na.b.leaf 3\n"));
	/* Two blocks with one name are one node. */
	check(becomes("v 1\na {\n\tinclude leaf.arbo\n}\n"
		      "a {\n\tinclude leaf.arbo\n}\n"
		      "b.c {\n\tinclude leaf.arbo\n}\n"
		      "b {\n\tc {\n\t\tinclude leaf.arbo\n\t}\n}\n",
		      "v 1\na.leaf 1\nb.c.leaf 1\n"));

	/* In an `if`, every line of the file counts only when it is true. */
	check(becomes("v 1\nX 1\nif ${X}\n\tinclude leaf.arbo\nendif\n",
		      "v 1\nX 1\nleaf 1\n"));
	check(becomes("v 1\nX 0\nif ${X}\n\tinclude leaf.arbo\nendif\n",
		      "v 1\nX 0\n"));
	check(becomes("v 1\nA 1\nB 0\nif ${B}\n\tinclude nvs_if.arbo\nendif\n",
		      "v 1\nA 1\nB 0\n"));
	/* The same `if`: the second one adds nothing. */
	check(becomes("v 1\nif ${v}\n\tinclude leaf.arbo\n\tx 1\n"
		      "\tinclude leaf.arbo\nendif\n", "v 1\nleaf 1\nx 1\n"));
	check(becomes("v 1\nif ${v}\n\tinclude two.arbo\n"
		      "\tinclude leaf.arbo\nendif\n", "v 1\nleaf 1\n"));

	/* With and without an `if`, the lines are there two times. */
	check(becomes("v 1\nif ${v}\n\tinclude leaf.arbo\nendif\n"
		      "include leaf.arbo\n", "v 1\nleaf 1\nleaf 1\n"));
	check(becomes("v 1\ninclude leaf.arbo\nif ${v}\n"
		      "\tinclude leaf.arbo\nendif\n", "v 1\nleaf 1\nleaf 1\n"));
	check(becomes("v 0\nif ${v}\n\tinclude leaf.arbo\nendif\n"
		      "include leaf.arbo\n", "v 0\nleaf 0\n"));
	/* Under two `if`s: once for each one that is true. */
	check(becomes("v 1\nA 1\nB 1\ninclude nvs_if.arbo\n"
		      "include wifi_if.arbo\n",
		      "v 1\nA 1\nB 1\nleaf 1\nleaf 1\n"));
	check(becomes("v 1\nA 0\nB 1\ninclude nvs_if.arbo\n"
		      "include wifi_if.arbo\n", "v 1\nA 0\nB 1\nleaf 1\n"));
	check(becomes("v 1\nA 0\nB 0\ninclude nvs_if.arbo\n"
		      "include wifi_if.arbo\n", "v 1\nA 0\nB 0\n"));
	/* Also when the two expressions are the same text. */
	check(becomes("v 1\nif ${v}\n\tinclude leaf.arbo\nendif\n"
		      "if ${v}\n\tinclude leaf.arbo\nendif\n",
		      "v 1\nleaf 1\nleaf 1\n"));
	/* An `if` in an `if`, and two branches. */
	check(becomes("v 1\nif ${v}\n\tinclude leaf.arbo\n\tif ${v}\n"
		      "\t\tinclude leaf.arbo\n\tendif\nendif\n",
		      "v 1\nleaf 1\nleaf 1\n"));
	check(becomes("v 0\nif ${v}\n\tinclude leaf.arbo\nelif ${v} == 0\n"
		      "\tinclude leaf.arbo\nelse\n\tinclude leaf.arbo\nendif\n",
		      "v 0\nleaf 0\n"));
	/* The `if` around a block counts too. */
	check(becomes("v 1\nif ${v}\n\ta {\n\t\tinclude leaf.arbo\n\t}\n"
		      "\ta {\n\t\tinclude leaf.arbo\n\t}\nendif\n"
		      "a {\n\tinclude leaf.arbo\n}\n",
		      "v 1\na.leaf 1\na.leaf 1\n"));

	/* The names of a condition are searched from the block of the file. */
	check(becomes("A 0\nv 1\np {\n\tA 1\n\tinclude deep.arbo\n}\n",
		      "A 0\nv 1\np.A 1\np.v 7\np.leaf 7\n"));

	/* 60 levels with two files each: each file is there once. */
	drop(files);
	check(!bazo_mkdirs(D));
	for (i = 0; i < 120; i++) {
		bazo_sbuf_setlen(&path, 0);
		bazo_sbuf_setlen(&text, 0);
		check(!bazo_sbuf_addf(&path, D "n%d", i));
		if (i < 118)
			check(!bazo_sbuf_addf(&text, "include n%d\n"
					      "include n%d\n",
					      i / 2 * 2 + 2, i / 2 * 2 + 3));
		check(!bazo_sbuf_addf(&text, "x %d\n", i) &&
		      !bazo_write_file(path.buf, text.buf, text.len));
	}
	check(!parse_as(&t, D "f", "include n0\ninclude n1\n", NULL) &&
	      arbo_find(t.root, "x")->nr_values == 120);
	release(&t);
	for (i = 0; i < 120; i++) {
		bazo_sbuf_setlen(&path, 0);
		check(!bazo_sbuf_addf(&path, D "n%d", i) &&
		      !bazo_remove(path.buf));
	}
	check(!bazo_remove(D));
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&text);
}

/*
 * In one block, an `include` of a file that the line is in adds nothing. And
 * a block is not in itself.
 */
static void include_loop(void)
{
	static const char *const files[] = {
		D "self.arbo", "x 1\ninclude self.arbo\nx 2\n",
		D "a.arbo", "include b.arbo\nx a\n",
		D "b.arbo", "include a.arbo\nx b\n",
		D "c.arbo", "if ${Y}\n\tinclude d.arbo\nendif\nx c\n",
		D "d.arbo", "include c.arbo\nx d\n",
		D "own.arbo", "p {\n\tinclude own.arbo\n\tif 1\n"
			      "\t\tinclude own.arbo\n\tendif\n}\n",
		D "p.arbo", "p {\n\tinclude q.arbo\n}\n",
		D "q.arbo", "q {\n\tinclude p.arbo\n\ty 1\n}\n",
		D "log.arbo", "include mail.arbo\nlog {\n"
			      "\tfile ${dir}/log.txt\n}\n",
		D "mail.arbo", "port 25\nif 1\n\tmail {\n\t\tdir /mail\n"
			       "\t\tinclude log.arbo\n\t\tuses ${log.file}\n"
			       "\t}\nendif\n",
		D "set.arbo", "if ${LOG}\n\tinclude on.arbo\nendif\n",
		D "on.arbo", "LOG 1\n",
		NULL
	};

	put(files);
	check(becomes("include self.arbo\n", "x 1\nx 2\n"));
	check(becomes("include a.arbo\n", "x b\nx a\n"));
	check(becomes("include b.arbo\n", "x a\nx b\n"));
	check(becomes("include a.arbo\ninclude b.arbo\n", "x b\nx a\n"));
	check(becomes("Y 1\ninclude c.arbo\n", "Y 1\nx d\nx c\n"));
	check(becomes("Y 0\ninclude c.arbo\n", "Y 0\nx c\n"));
	/* The first file too, which is not read again. */
	check(becomes("x 1\ninclude f\ninclude ../" D "f\n",
		      D "f:2: cannot read 'f': No such file or directory"));
	check(!bazo_write_file(D "f", "x 0\n", 4));
	check(becomes("x 1\ninclude f\ninclude ../" D "f\n", "x 1\n"));
	check(!bazo_remove(D "f"));
	/* Also in a block. */
	check(becomes("include own.arbo\n", "p {\n}\n"));
	check(becomes("include p.arbo\n", "p.q.y 1\n"));
	check(becomes("include q.arbo\n", "q.p {\n}\nq.y 1\n"));
	/* Another block has the file for itself, also inside of the file. */
	check(becomes("dir /srv\ninclude log.arbo\n",
		      "dir /srv\nport 25\nmail.dir /mail\nmail.port 25\n"
		      "mail.log.file /mail/log.txt\n"
		      "mail.uses /mail/log.txt\nlog.file /srv/log.txt\n"));
	/* The first file is there with the lines of the program. */
	check(!bazo_write_file(D "f", "x 0\n", 4));
	check(becomes("x 1\na.b {\n\tinclude f\n\ty 1\n}\nz 1\n",
		      "x 1\na.b.x 1\na.b.z 1\na.b.y 1\nz 1\n"));
	check(!bazo_remove(D "f"));
	/* A file cannot give its own condition a value. */
	check(becomes("include set.arbo\n",
		      D "set.arbo:1: loop: LOG -> LOG\n"
		      "  included from " D "f:1"));
	drop(files);
}

/* An evaluation of the lines of several files. */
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
		D "a.arbo", "cc gcc\n",
		D "b.arbo", "# clang\ncc clang\n",
		D "cond.arbo", "x 1\nif 0\nelif ${nope}\n\tx 2\nendif\n",
		NULL
	};
	struct tree t = TREE_INIT;
	struct arbo_node *out = NULL;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, &msg);
	struct bazo_svec words = BAZO_SVEC_INIT;
	const struct arbo_line *line;

	put(files);
	check(!parse_file(&t, D "main.arbo", NULL, &msg) && sound(&t));
	check(!arbo_eval_nodes(t.root, &ctx, &out) && said(&msg, ""));
	/* A lookup starts at the block around the `include` line. */
	check(final(out) &&
	      prints(out,
		     "base /srv\ndebug 1\nsite.blog.dir /srv/x\n"
		     "site.blog.log.level 3\nsite.blog.log.mode on\n"
		     "site.shop.base /mnt\nsite.shop.dir /mnt/x\n"
		     "site.shop.log.level 3\nsite.shop.log.mode on\n"
		     "site.shop.last 1\nmode on\nend 1\n"));
	/* The lines keep their places, also without the first tree. */
	release(&t);
	line = value_at(arbo_find(out, "site.shop.log.mode"), 0);
	check(line->lineno == 1 && !strcmp(line->file->name, D "on.arbo") &&
	      line->file->lineno == 7 &&
	      !strcmp(line->file->from->name, D "site.arbo") &&
	      line->file->from->lineno == 8 &&
	      !strcmp(line->file->from->from->name, D "main.arbo") &&
	      !line->file->from->from->from);
	arbo_free_nodes(out);

	/* A message has the `include` lines too. */
	check(becomes("\ninclude off.arbo\n",
		      D "off.arbo:2: unknown name 'nope'\n"
		      "  included from " D "f:2"));
	/* The place is the one of the condition. */
	check(becomes("p {\n\tinclude cond.arbo\n}\n",
		      D "cond.arbo:3: unknown name 'nope'\n"
		      "  included from " D "f:2"));
	/* Two places: the `include` lines are for the first one. */
	check(!parse_as(&t, D "f", "include a.arbo\ninclude b.arbo\n", &msg));
	check(arbo_eval_one(arbo_find(t.root, "cc"), &ctx, &words, NULL) ==
	      ARBO_EDATA && !words.nr);
	check(said(&msg, D "b.arbo:2: second value of 'cc'; the first one is "
		   "at " D "a.arbo:1\n"
		   "  included from " D "f:2"));
	release(&t);
	drop(files);
	bazo_svec_release(&words);
	bazo_sbuf_release(&msg);
}

/* The limit of 64 `if` statements holds through the files. */
static void include_ifs(void)
{
	static const char *const files[] = {
		D "one.arbo", "if 1\n\tx 1\nendif\n",
		D "two.arbo", "if 1\nif 1\nendif\nendif\n",
		NULL
	};
	struct bazo_sbuf open = BAZO_SBUF_INIT;
	struct bazo_sbuf close = BAZO_SBUF_INIT;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	int i;

	put(files);
	for (i = 0; i < ARBO_MAX_DEPTH - 1; i++)
		check(!bazo_sbuf_addstr(&open, "if 1\n") &&
		      !bazo_sbuf_addstr(&close, "endif\n"));
	/* 63 around the line, and one or two in the file. */
	check(!bazo_sbuf_addf(&text, "%sinclude one.arbo\n%s", open.buf,
			      close.buf));
	check(becomes(text.buf, "x 1\n"));
	bazo_sbuf_setlen(&text, 0);
	check(!bazo_sbuf_addf(&text, "%sinclude two.arbo\n%s", open.buf,
			      close.buf));
	check(bad_as(D "f", text.buf,
		     D "two.arbo:2: more than 64 'if' statements inside each "
		     "other\n  included from " D "f:64"));
	drop(files);
	bazo_sbuf_release(&open);
	bazo_sbuf_release(&close);
	bazo_sbuf_release(&text);
}

/* A change of the items: the nodes are made again. */
static void include_edit(void)
{
	static const char *const files[] = {
		D "main.arbo", "a {\n\tinclude x.arbo\n}\n"
			       "b {\n\tinclude x.arbo\n}\n",
		D "x.arbo", "v 1\n",
		D "y.arbo", "v 2\n",
		NULL
	};
	struct tree t = TREE_INIT;
	struct arbo_item *x = NULL;
	struct arbo_item *f;
	struct arbo_item *inc;
	struct arbo_item *br;

	put(files);
	check(!parse_file(&t, D "main.arbo", NULL, NULL));
	check(same(&t, "a.v=[1]\nb.v=[1]\n"));
	/* An included file is changed on its own. */
	check(!arbo_parse_file(D "x.arbo", NULL, &x, NULL) &&
	      !add_lines(x, NULL, "w 3\n", NULL) &&
	      !arbo_write_file(x, x->name));
	arbo_free_items(x);
	check(same(&t, "a.v=[1]\na.w=[3]\nb.v=[1]\nb.w=[3]\n"));
	/* An include comes, gets a condition, goes to a block, and goes. */
	f = t.items;
	check(!arbo_add_include(f, NULL, "y.arbo", &inc) && sound(&t));
	check(same(&t, "a.v=[1]\na.w=[3]\nb.v=[1]\nb.w=[3]\nv=[2]\n"));
	check(!arbo_add_if(f, inc, "0", &br) && !arbo_move(inc, br, NULL));
	check(gives(&t, NULL, "v", "") && sound(&t));
	check(!arbo_move(inc, it_at(f, 0), NULL) && sound(&t));
	check(same(&t, "a.v=[1]\na.v=[2]\na.w=[3]\nb.v=[1]\nb.w=[3]\n"));
	check(!arbo_remove(inc) && !arbo_remove(it_at(it_at(f, 1), 0)));
	check(same(&t, "a.v=[1]\na.w=[3]\nb\n"));
	release(&t);
	drop(files);
}

/* A file that is included in a block, for expand(). */
struct known {
	const char *file;
	unsigned long branch;
	struct bazo_sbuf block;
};

/* A file or a block around a line, for expand(). */
struct around {
	const char *file;	/* NULL: the first file */
	const char *block;	/* of a file: the block that gets its lines */
	size_t lineno;		/* of a block: its line in the file */
};

/* What expand() works with. */
struct expand {
	struct known known[4000];
	size_t nr_known;
	struct around files[32];
	size_t nr_files;
	struct around blocks[32];
	size_t nr_blocks;
	unsigned long nr_branches;
	struct bazo_sbuf text;
};

/*
 * Write the lines in `parent` with the lines of each included file in the
 * place of its `include` line. This is the rule of the README, written as
 * simply as possible: a block is its path, and a branch its number.
 */
static void expand(struct expand *e, const struct arbo_item *parent,
		   const char *block, unsigned long branch)
{
	const struct arbo_item *it;
	const struct arbo_item *br;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct arbo_item *file = NULL;
	struct around *a;
	struct around *end;
	struct known *k;
	const char *from = e->nr_files ? e->files[e->nr_files - 1].file : NULL;
	const char *name;

	ARBO_FOR_EACH_ITEM(it, parent) {
		if (it->kind == ARBO_BLOCK) {
			end = e->blocks + e->nr_blocks;
			for (a = e->blocks; a < end; a++)
				if (from && a->file == from &&
				    a->lineno == it->lineno)
					break;
			if (a < end)
				continue;
			check(e->nr_blocks < 32);
			a->file = from;
			a->lineno = it->lineno;
			e->nr_blocks++;
			bazo_sbuf_setlen(&path, 0);
			check(!bazo_sbuf_addf(&path, "%s.%s", block, it->name));
			check(!bazo_sbuf_addf(&e->text, "%s {\n", it->name));
			expand(e, it, path.buf, branch);
			check(!bazo_sbuf_addstr(&e->text, "}\n"));
			e->nr_blocks--;
		} else if (it->kind == ARBO_IF) {
			ARBO_FOR_EACH_ITEM(br, it) {
				check(!bazo_sbuf_addf(&e->text, "%s %s\n",
					br == arbo_first(it) ? "if" :
					br->expr ? "elif" : "else",
					br->expr ? br->expr : ""));
				expand(e, br, block, ++e->nr_branches);
			}
			check(!bazo_sbuf_addstr(&e->text, "endif\n"));
		} else if (it->kind != ARBO_INCLUDE) {
			check(!arbo_write(it, &e->text));
		} else {
			name = it->words[0];
			end = e->files + e->nr_files;
			for (a = e->files; a < end; a++)
				if (!strcmp(a->file, name) &&
				    !strcmp(a->block, block))
					break;
			if (a < end)
				continue;
			for (k = e->known; k < e->known + e->nr_known; k++)
				if (!strcmp(k->file, name) &&
				    k->branch == branch &&
				    !strcmp(k->block.buf, block))
					break;
			if (k < e->known + e->nr_known)
				continue;
			check(e->nr_known < 4000 && e->nr_files < 32);
			e->nr_known++;
			bazo_sbuf_init(&k->block);
			check(!bazo_sbuf_addstr(&k->block, block));
			k->branch = branch;
			bazo_sbuf_setlen(&path, 0);
			check(!bazo_sbuf_addf(&path, D "%s", name) &&
			      !arbo_parse_file(path.buf, NULL, &file, NULL));
			/* A string that stays when `it` is freed. */
			k->file = name[0] == 'a' ? "a.arbo" :
				  name[0] == 'b' ? "b.arbo" :
				  name[0] == 'c' ? "c.arbo" : "d.arbo";
			a->file = k->file;
			a->block = block;
			e->nr_files++;
			expand(e, file, block, branch);
			e->nr_files--;
			arbo_free_items(file);
		}
	}
	bazo_sbuf_release(&path);
}

/* A number from 0 to n - 1. */
static unsigned rnd(unsigned long *seed, unsigned n)
{
	*seed = (*seed * 1103515245ul + 12345ul) & 0x7ffffffful;
	return (unsigned)(*seed >> 8) % n;
}

/* Collect the items that can hold a new line. */
static void holders(struct arbo_item *it, struct arbo_item **v, size_t *n)
{
	struct arbo_item *x;

	if (it->kind != ARBO_IF && *n < 64)
		v[(*n)++] = it;
	ARBO_FOR_EACH_ITEM(x, it)
		if (x->kind == ARBO_BLOCK || x->kind == ARBO_IF ||
		    x->kind == ARBO_BRANCH)
			holders(x, v, n);
}

/* A name is 1 or 0. This depends on the node where its search starts. */
static int by_place(const struct arbo_ctx *ctx, const char *name,
		    struct bazo_svec *value, void *data)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	unsigned long n = *(unsigned long *)data;
	size_t i;
	int err;

	err = arbo_path(ctx->from, &sb);
	if (!err)
		err = bazo_sbuf_addstr(&sb, name);
	for (i = 0; i < sb.len; i++)
		n = n * 31 + (unsigned char)sb.buf[i];
	bazo_sbuf_release(&sb);
	return err ? err : bazo_svec_push(value, n % 3 ? "1" : "0");
}

/* Do two trees give the same: the same final tree, or both an error? */
static int agree(const struct arbo_node *a, const struct arbo_node *b,
		 const struct arbo_ctx *ctx, int *good)
{
	struct arbo_node *o1 = NULL;
	struct arbo_node *o2 = NULL;
	struct bazo_sbuf s1 = BAZO_SBUF_INIT;
	struct bazo_sbuf s2 = BAZO_SBUF_INIT;
	int err = arbo_eval_nodes(a, ctx, &o1);
	int ok = err == arbo_eval_nodes(b, ctx, &o2);

	if (ok && !err) {
		(*good)++;
		ok = !arbo_write_nodes(o1, &s1) &&
		     !arbo_write_nodes(o2, &s2) && !strcmp(s1.buf, s2.buf);
	}
	arbo_free_nodes(o1);
	arbo_free_nodes(o2);
	bazo_sbuf_release(&s1);
	bazo_sbuf_release(&s2);
	return ok;
}

/*
 * Random changes of a file. It gives the same nodes and the same values as
 * a text without `include`, where expand() has put the lines in place.
 */
static void include_random(void)
{
	static const char *const files[] = {
		D "a.arbo", "v a\nif ${Y}\n\tinclude b.arbo\nendif\n"
			    "p {\n\tinclude d.arbo\n}\n",
		D "b.arbo", "v b\np {\n\tinclude c.arbo\n\tY 1\n}\n",
		D "c.arbo", "v c${X}\ninclude a.arbo\ninclude d.arbo\n",
		D "d.arbo", "if ${X}\n\tinclude c.arbo\n\tinclude b.arbo\n"
			    "else\n\tv d\nendif\n",
		NULL
	};
	static const char *const texts[] = {
		"v 1\n", "X 0\n", "X 1\n", "Y 0\n", "Y 1\n",
		"if ${X}\n\tv 2\nelse\nendif\n", "if ${Y}\nendif\n",
		"p {\n}\n", "q {\n\tv 3\n}\n", "include a.arbo\n",
		"include b.arbo\n", "include c.arbo\n", "include d.arbo\n"
	};
	const char *env = getenv("ARBO_SEED");
	unsigned long seed = env ? strtoul(env, NULL, 10) : 1;
	struct expand *e = calloc(1, sizeof(*e));
	struct tree t = TREE_INIT;
	struct tree t2 = TREE_INIT;
	struct bazo_sbuf a = BAZO_SBUF_INIT;
	struct bazo_sbuf b = BAZO_SBUF_INIT;
	struct arbo_ctx search = ARBO_CTX_INIT(NULL, NULL, NULL);
	struct arbo_ctx place = ARBO_CTX_INIT(by_place, &seed, NULL);
	struct arbo_item *v[64];
	struct arbo_item *to;
	struct arbo_item *x;
	size_t n;
	int round;
	int good = 0;
	int all = 0;
	int i;

	check(e != NULL);
	if (!e)
		return;
	put(files);
	for (round = 0; round < 150; round++) {
		check(!parse_as(&t, D "f", "X 1\nY 0\n", NULL));
		for (i = 0; i < 20; i++) {
			n = 0;
			holders(t.items, v, &n);
			to = v[rnd(&seed, (unsigned)n)];
			x = to->nr_items ?
			    it_at(to, rnd(&seed, (unsigned)to->nr_items)) :
			    NULL;
			if (rnd(&seed, 3))
				check(!add_lines(to, x, texts[rnd(&seed, 13)],
						 NULL));
			else if (x && (rnd(&seed, 2) ||
				       arbo_move(x, v[rnd(&seed, (unsigned)n)],
						 NULL)))
				check(!arbo_remove(x));
		}
		check(sound(&t));
		expand(e, t.items, "", 0);
		check(!parse_as(&t2, "f", e->text.buf, NULL));
		bazo_sbuf_setlen(&a, 0);
		bazo_sbuf_setlen(&b, 0);
		dump(t.root, &a);
		dump(t2.root, &b);
		check(!strcmp(a.buf, b.buf));
		for (i = 0; i < 4; i++) {
			check(agree(t.root, t2.root, &place, &all));
			rnd(&seed, 2);
		}
		check(agree(t.root, t2.root, &search, &good));
		release(&t);
		release(&t2);
		while (e->nr_known)
			bazo_sbuf_release(&e->known[--e->nr_known].block);
		e->nr_branches = 0;
		bazo_sbuf_setlen(&e->text, 0);
	}
	/* With the search of arbo, most of the texts have a loop. */
	check(all == 600 && good > 2 && good < 140);
	drop(files);
	bazo_sbuf_release(&e->text);
	free(e);
	bazo_sbuf_release(&a);
	bazo_sbuf_release(&b);
}

/*
 * The model of a tree for lookups: its nodes in the order of the tree. So a
 * node comes after the one above it. A set of nodes is a flag for each one.
 */
struct model {
	const struct arbo_node *node[256];
	size_t up[256];		/* the node above; the root has itself */
	int there[256];		/* has a kept line in it or below it */
	size_t nr;
};

static void model_add(struct model *m, const struct arbo_node *node, size_t up)
{
	const struct arbo_node *child;
	const struct arbo_line *line;
	size_t i = m->nr++;

	check(i < 256);
	m->node[i] = node;
	m->up[i] = up;
	m->there[i] = 0;
	ARBO_FOR_EACH_VALUE(line, node)
		m->there[i] |= !line->branch;
	ARBO_FOR_EACH_BLOCK(line, node)
		m->there[i] |= !line->branch;
	ARBO_FOR_EACH_CHILD(child, node)
		model_add(m, child, i);
	m->there[up] |= m->there[i];
}

/*
 * Do the steps from one node. Add the kept values to sb. Is there a value?
 * After a star, there always is one.
 */
static int model_steps(const struct model *m, size_t from, const char *path,
		       struct bazo_sbuf *sb)
{
	const struct arbo_line *line;
	int in[256] = { 0 };
	int to[256];
	int found = 0;
	int deep;
	int some;
	size_t i;

	in[from] = 1;
	for (; *path; path++) {
		deep = !strncmp(path, "**", 2);
		path += deep;
		some = 0;
		for (i = 0; i < m->nr; i++)
			some |= in[i];
		found |= some && *path == '*';
		for (i = 0; i < m->nr; i++)
			to[i] = deep && in[i];
		for (i = 1; i < m->nr; i++) {
			if (*path == '^')
				to[m->up[i]] |= in[i];
			else if (deep)
				to[i] |= m->there[i] && to[m->up[i]];
			else
				to[i] = m->there[i] && in[m->up[i]] &&
					(*path == '*' ||
					 *path == *m->node[i]->name);
		}
		memcpy(in, to, sizeof(in));
		if (path[1] == '.')
			path++;
	}
	for (i = 0; i < m->nr; i++) {
		ARBO_FOR_EACH_VALUE(line, m->node[i]) {
			if (!in[i] || line->branch)
				continue;	/* a line in `if 0` */
			found = 1;
			check(!bazo_sbuf_addf(sb, " %s", line->words[0]));
		}
	}
	return found;
}

/* The model for `${path}` in a node. Is there a value? */
static int model(const struct model *m, size_t from, const char *path,
		 struct bazo_sbuf *sb)
{
	for (; !model_steps(m, from, path, sb); from = m->up[from])
		if (!from)
			return 0;
	return 1;
}

/* Lines and blocks with names of 1 to 4 levels, some of them in `if 0`. */
static void random_lines(unsigned long *seed, struct bazo_sbuf *sb)
{
	int off;
	int i;
	int j;

	bazo_sbuf_setlen(sb, 0);
	for (i = 0; i < 14; i++) {
		off = !rnd(seed, 3);
		check(!bazo_sbuf_addstr(sb, off ? "if 0\n" : ""));
		for (j = (int)rnd(seed, 4); j >= 0; j--)
			check(!bazo_sbuf_addf(sb, "%c%s", "abc"[rnd(seed, 3)],
					      j ? "." : ""));
		if (rnd(seed, 6))
			check(!bazo_sbuf_addf(sb, " %d\n", i));
		else
			check(!bazo_sbuf_addstr(sb, " {\n}\n"));
		check(!bazo_sbuf_addstr(sb, off ? "endif\n" : ""));
	}
}

/* A path with 1 to 5 levels. */
static void random_path(unsigned long *seed, struct bazo_sbuf *sb)
{
	static const char *const levels[] = { "*", "**", "a", "b", "c" };
	int j;

	bazo_sbuf_setlen(sb, 0);
	for (j = (int)rnd(seed, 5); j >= 0; j--) {
		while (!rnd(seed, 3))
			check(!bazo_sbuf_addch(sb, '^'));
		check(!bazo_sbuf_addf(sb, "%s%s", levels[rnd(seed, 5)],
				      j ? "." : ""));
	}
}

/* Random paths in random trees give the same as the model. */
static void steps_random(void)
{
	const char *env = getenv("ARBO_SEED");
	unsigned long seed = env ? strtoul(env, NULL, 10) : 1;
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf want = BAZO_SBUF_INIT;
	struct bazo_sbuf got = BAZO_SBUF_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
	struct arbo_ctx none = ARBO_CTX_INIT(NULL, NULL, NULL);
	static struct model m;
	struct tree t = TREE_INIT;
	size_t from;
	size_t j;
	int known = 0;
	int filled = 0;
	int round;
	int err;
	int ok;
	int i;

	for (round = 0; round < 200; round++) {
		random_lines(&seed, &text);
		check(!parse(&t, text.buf, NULL));
		m.nr = 0;
		model_add(&m, t.root, 0);
		for (i = 0; i < 50; i++) {
			/* A lookup is in a kept line, or in the root. */
			do
				from = rnd(&seed, (unsigned)m.nr);
			while (from && !m.there[from]);
			random_path(&seed, &path);
			bazo_sbuf_setlen(&want, 0);
			bazo_sbuf_setlen(&got, 0);
			ok = model(&m, from, path.buf, &want);
			known += ok;
			filled += want.len > 0;
			err = arbo_lookup(&none, m.node[from], path.buf,
					  ARBO_TEXT, &words);
			for (j = 0; j < words.nr; j++)
				check(!bazo_sbuf_addf(&got, " %s", words.v[j]));
			while (words.nr)
				bazo_svec_pop(&words);
			ok = err == (ok ? 0 : ARBO_EDATA) &&
			     !strcmp(got.buf, want.buf);
			check(ok);
			if (!ok)
				printf("# ${%s} is '%s' and not '%s' in:\n%s",
				       path.buf, got.buf, want.buf, text.buf);
			/* Each value has a word here. */
			err = arbo_lookup(&none, m.node[from], path.buf,
					  ARBO_DEFINED, &words);
			check(err == (want.len ? 0 : ARBO_ENOENT));
			check(!words.nr);
		}
		release(&t);
	}
	/* Many paths have words, many an empty list, and many no value. */
	check(filled > 2000 && known > filled + 2000 && known < 8000);
	bazo_svec_release(&words);
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&want);
	bazo_sbuf_release(&got);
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
	test("arbo/standalone", standalone);
	test("arbo/conditions", conditions);
	test("arbo/lazy", lazy);
	test("arbo/expressions", expressions);
	test("arbo/lookups", lookups);
	test("arbo/context", context);
	test("arbo/config", config);
	test("arbo/scopes", scopes);
	test("arbo/default_lookup", default_lookup);
	test("arbo/prefixes", prefixes);
	test("arbo/steps", steps);
	test("arbo/stars", stars);
	test("arbo/steps_if", steps_if);
	test("arbo/steps_random", steps_random);
	test("arbo/own_lookup", own_lookup);
	test("arbo/once", once);
	test("arbo/instances", instances);
	test("arbo/copies", copies);
	test("arbo/copy_ifs", copy_ifs);
	test("arbo/bad_copies", bad_copies);
	test("arbo/in_same_if", in_same_if);
	test("arbo/set_value", set_value);
	test("arbo/get_words", get_words);
	test("arbo/defined", defined);
	test("arbo/asks", asks);
	test("arbo/eval_node", eval_node);
	test("arbo/eval_tree", eval_tree);
	test("arbo/items", items);
	test("arbo/lists", lists);
	test("arbo/write", write);
	test("arbo/blanks", blanks);
	test("arbo/build", build);
	test("arbo/edit", edit);
	test("arbo/move", move);
	test("arbo/fragments", fragments);
	test("arbo/simplify", simplify);
	test("arbo/simplify_rows", simplify_rows);
	test("arbo/nomem_parse", nomem_parse);
	test("arbo/nomem_eval", nomem_eval);
	test("arbo/nomem_nodes", nomem_nodes);
	test("arbo/nomem_edit", nomem_edit);
	test("arbo/file", file);
	test("arbo/one_node", one_node);
	test("arbo/include_errors", include_errors);
	test("arbo/include_depth", include_depth);
	test("arbo/include", include);
	test("arbo/include_once", include_once);
	test("arbo/include_eval", include_eval);
	test("arbo/include_ifs", include_ifs);
	test("arbo/include_loop", include_loop);
	test("arbo/include_edit", include_edit);
	test("arbo/include_random", include_random);
}
