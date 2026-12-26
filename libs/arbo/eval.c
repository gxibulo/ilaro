#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/compiler/compiler.h"
#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"

/*
 * Where a lookup or an expression is written: the node where the search
 * for a name starts, and the line.
 */
struct place {
	const struct arbo_node *from;
	const struct arbo_item *file;
	size_t lineno;
};

/* What one evaluation knows about an `if`. */
struct memo {
	const struct arbo_item *stmt;
	const struct arbo_item *next;	/* the first branch not tested yet */
	const struct arbo_item *taken;	/* the branch that counts, or NULL */
};

/*
 * One evaluation. memo[d] is for the `if` at depth d around the line that
 * was tested last. The lines come in the order of the document, so an
 * `if` that is not around a line is never around a later line. So each
 * `if` is tested only once.
 */
struct state {
	const struct arbo_ctx *ctx;
	struct memo memo[ARBO_MAX_DEPTH];
	size_t nr;
};

void arbo_ctx_init(struct arbo_ctx *ctx, arbo_lookup_fn *lookup,
		   void *data, struct bazo_sbuf *msg)
{
	memset(ctx, 0, sizeof(*ctx));
	ctx->lookup = lookup;
	ctx->data = data;
	ctx->msg = msg;
}

void arbo_values_init(struct arbo_values *vals)
{
	vals->v = NULL;
	vals->nr = 0;
	vals->alloc = 0;
}

/* Free the values after the first nr ones. */
static void cut_values(struct arbo_values *vals, size_t nr)
{
	while (vals->nr > nr)
		bazo_svec_release(&vals->v[--vals->nr].words);
}

void arbo_values_release(struct arbo_values *vals)
{
	cut_values(vals, 0);
	free(vals->v);
	arbo_values_init(vals);
}

static void cut_words(struct bazo_svec *words, size_t nr)
{
	while (words->nr > nr)
		bazo_svec_pop(words);
}

/*
 * Write the message of an error at a place. Without a place, the message
 * gets the place of the nearest lookup in the context.
 */
static int verror(const struct arbo_ctx *ctx, const struct place *pl,
		  const char *fmt, va_list ap)
{
	const struct arbo_item *file = pl ? pl->file : NULL;
	size_t lineno = pl ? pl->lineno : 0;
	const struct arbo_ctx *c;

	for (c = ctx; c && !file; c = c->up) {
		file = c->file;
		lineno = c->lineno;
	}
	return arbo_verror(ctx->msg, file, lineno, fmt, ap);
}

static int error(const struct arbo_ctx *ctx, const struct place *pl,
		 const char *fmt, ...) BAZO_PRINTF(3, 4);

static int error(const struct arbo_ctx *ctx, const struct place *pl,
		 const char *fmt, ...)
{
	va_list ap;
	int err;

	va_start(ap, fmt);
	err = verror(ctx, pl, fmt, ap);
	va_end(ap);
	return err;
}

int arbo_error(const struct arbo_ctx *ctx, const char *fmt, ...)
{
	va_list ap;
	int err;

	va_start(ap, fmt);
	err = verror(ctx, NULL, fmt, ap);
	va_end(ap);
	return err;
}

/*
 * Report a loop: the context `first` already looks up `name`. The message
 * has the names from `first` to `ctx`, and `name` again.
 */
static int loop(const struct arbo_ctx *ctx,
		const struct arbo_ctx *first, const struct place *pl,
		const char *name)
{
	const char *names[ARBO_MAX_LOOKUPS];
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_ctx *c;
	size_t nr = 0;
	int err = 0;

	for (c = ctx; c != first->up; c = c->up)
		names[nr++] = c->name;
	while (!err && nr) {
		err = bazo_sbuf_addstr(&sb, names[--nr]);
		if (!err)
			err = bazo_sbuf_addstr(&sb, " -> ");
	}
	if (!err)
		err = error(ctx, pl, "loop: %s%s", sb.buf, name);
	bazo_sbuf_release(&sb);
	return err;
}

/*
 * The node where a search goes on after a node. The context can have
 * another node above one of the nodes.
 */
static const struct arbo_node *above(const struct arbo_ctx *ctx,
				     const struct arbo_node *node)
{
	return node == ctx->node ? ctx->parent : node->parent;
}

/*
 * Give the value of a name, which is written at a place as `written`:
 * ask the lookup function of the context, or search the tree when the
 * context has none. The words of the value are added to `value`.
 */
static int lookup(const struct arbo_ctx *ctx, const struct place *pl,
		  const char *written, enum arbo_use use,
		  struct bazo_svec *value)
{
	const struct arbo_node *from = pl->from;
	const char *name = written;
	const struct arbo_ctx *c;
	struct arbo_ctx next;
	int err;

	/* `.` starts the search at the root, and each `^` one node higher. */
	if (*name == '.') {
		while (from && from->parent)
			from = from->parent;
		name++;
	}
	for (; *name == '^'; name++)
		from = from ? above(ctx, from) : NULL;

	/*
	 * The same name from the same node, asked with the same function,
	 * data and place: the value of the name needs itself. A lookup was
	 * asked with the function, the data and the place of the context
	 * above it.
	 */
	for (c = ctx; c; c = c->up)
		if (c->name && c->up && c->from == from &&
		    c->up->lookup == ctx->lookup && c->up->data == ctx->data &&
		    c->up->node == ctx->node && c->up->parent == ctx->parent &&
		    !strcmp(c->name, name))
			return loop(ctx, c, pl, name);
	if (ctx->depth >= ARBO_MAX_LOOKUPS)
		return error(ctx, pl, "more than %d lookups need each other",
			     ARBO_MAX_LOOKUPS);

	next = *ctx;
	next.up = ctx;
	next.name = name;
	next.use = use;
	next.from = from;
	next.file = pl->file;
	next.lineno = pl->lineno;
	next.depth = ctx->depth + 1;
	if (ctx->lookup)
		err = ctx->lookup(&next, name, value, ctx->data);
	else
		err = arbo_lookup_default(&next, name, value);
	if (err == ARBO_ENOENT)
		return error(ctx, pl, "unknown name '%s'", written);
	return err;
}

int arbo_lookup(const struct arbo_ctx *ctx, const struct arbo_node *from,
		const char *name, enum arbo_use use, struct bazo_svec *value)
{
	struct place pl = { from, NULL, 0 };
	size_t nr = value->nr;
	int err;

	err = lookup(ctx, &pl, name, use, value);
	if (err)
		cut_words(value, nr);
	return err;
}

/*
 * Add the text of the pieces to sb. A lookup gives the words of its
 * value, joined with one space.
 */
static int join(const struct arbo_ctx *ctx, const struct place *pl,
		const struct arbo_piece *pieces, size_t nr,
		enum arbo_use use, struct bazo_sbuf *sb)
{
	struct bazo_svec value = BAZO_SVEC_INIT;
	size_t i;
	size_t j;
	int err = 0;

	for (i = 0; !err && i < nr; i++) {
		if (!(pieces[i].flags & ARBO_PIECE_LOOKUP)) {
			err = bazo_sbuf_add(sb, pieces[i].s, pieces[i].len);
			continue;
		}
		err = lookup(ctx, pl, pieces[i].s, use, &value);
		for (j = 0; !err && j < value.nr; j++) {
			if (j)
				err = bazo_sbuf_addch(sb, ' ');
			if (!err)
				err = bazo_sbuf_addstr(sb, value.v[j]);
		}
		cut_words(&value, 0);
	}
	bazo_svec_release(&value);
	return err;
}

/*
 * Convert text to a number.
 *
 * number ::= '-'? ('0' [xX] [0-9A-Fa-f]+ | [0-9]+)
 *
 * Return 0, 1 when the text is not a number, or 2 when the number does
 * not fit in 64 bits with a sign.
 */
static int to_number(const char *s, int64_t *out)
{
	uint64_t limit = (uint64_t)INT64_MAX;
	uint64_t n = 0;
	unsigned base = 10;
	unsigned digit;
	int neg = 0;
	int range = 0;

	if (*s == '-') {
		neg = 1;
		limit++;
		s++;
	}
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		base = 16;
		s += 2;
	}
	if (!*s)
		return 1;
	for (; *s; s++) {
		if (*s >= '0' && *s <= '9')
			digit = (unsigned)(*s - '0');
		else if (base == 16 && *s >= 'a' && *s <= 'f')
			digit = (unsigned)(*s - 'a') + 10;
		else if (base == 16 && *s >= 'A' && *s <= 'F')
			digit = (unsigned)(*s - 'A') + 10;
		else
			return 1;
		if (n > (limit - digit) / base)
			range = 1;
		else
			n = n * base + digit;
	}
	if (range)
		return 2;
	if (!neg)
		*out = (int64_t)n;
	else if (n)
		*out = -(int64_t)(n - 1) - 1;	/* also right for -2^63 */
	else
		*out = 0;
	return 0;
}

/*
 * The text for a message: at most 40 bytes of s, cut between two UTF-8
 * characters.
 */
static int shown(const char *s)
{
	size_t len = strlen(s);

	if (len <= 40)
		return (int)len;
	for (len = 40; len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80; len--)
		;
	return (int)len;
}

static int number(const struct arbo_ctx *ctx, const struct place *pl,
		  const struct arbo_expr *x, int64_t *out);

/*
 * The text of one side of `eq` or `ne`: an operand, or the `1` or `0` of
 * an expression in parentheses.
 */
static int text(const struct arbo_ctx *ctx, const struct place *pl,
		const struct arbo_expr *x, struct bazo_sbuf *sb)
{
	int64_t n;
	int err;

	if (x->op == ARBO_OP_OPERAND)
		return join(ctx, pl, x->pieces, x->nr_pieces, ARBO_TEXT, sb);
	err = number(ctx, pl, x, &n);
	if (err)
		return err;
	return bazo_sbuf_addch(sb, n ? '1' : '0');
}

/* The number of an operand. Text that is not a number is an error. */
static int operand(const struct arbo_ctx *ctx, const struct place *pl,
		   const struct arbo_expr *x, int64_t *out)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const char *dots;
	int err;

	/* Only `${name}` alone tells the program that arbo needs a number. */
	err = join(ctx, pl, x->pieces, x->nr_pieces,
		   x->lone ? ARBO_NUMBER : ARBO_TEXT, &sb);
	if (err) {
		bazo_sbuf_release(&sb);
		return err;
	}
	dots = sb.len > 40 ? "..." : "";
	switch (to_number(sb.buf, out)) {
	case 0:
		break;
	case 1:
		if (x->lone)
			err = error(ctx, pl, "${%s} is '%.*s%s', which is not "
				    "a number", x->pieces[0].s, shown(sb.buf),
				    sb.buf, dots);
		else
			err = error(ctx, pl, "'%.*s%s' is not a number",
				    shown(sb.buf), sb.buf, dots);
		break;
	default:
		err = error(ctx, pl, "the number %.*s%s does not fit in 64 "
			    "bits", shown(sb.buf), sb.buf, dots);
		break;
	}
	bazo_sbuf_release(&sb);
	return err;
}

/*
 * The number of an expression: the number of an operand, or the `1` or
 * `0` of an operator.
 */
static int number(const struct arbo_ctx *ctx, const struct place *pl,
		  const struct arbo_expr *x, int64_t *out)
{
	struct bazo_sbuf left = BAZO_SBUF_INIT;
	struct bazo_sbuf right = BAZO_SBUF_INIT;
	const struct arbo_expr *arg;
	int64_t a = 0;
	int64_t b = 0;
	int err = 0;

	switch (x->op) {
	case ARBO_OP_OPERAND:
		return operand(ctx, pl, x, out);
	case ARBO_OP_NOT:
		err = number(ctx, pl, x->first, &a);
		*out = !a;
		return err;
	case ARBO_OP_AND:
	case ARBO_OP_OR:
		/* `&&` ends at the first 0, `||` at the first other number. */
		for (arg = x->first; arg; arg = arg->next) {
			err = number(ctx, pl, arg, &a);
			if (err)
				return err;
			if ((a != 0) == (x->op == ARBO_OP_OR))
				break;
		}
		*out = arg ? x->op == ARBO_OP_OR : x->op == ARBO_OP_AND;
		return 0;
	case ARBO_OP_TEXT_EQ:
	case ARBO_OP_TEXT_NE:
		if (!(err = text(ctx, pl, x->first, &left)) &&
		    !(err = text(ctx, pl, x->first->next, &right)))
			*out = (left.len == right.len &&
				!memcmp(left.buf, right.buf, left.len)) ==
			       (x->op == ARBO_OP_TEXT_EQ);
		bazo_sbuf_release(&left);
		bazo_sbuf_release(&right);
		return err;
	default:
		break;
	}

	if ((err = number(ctx, pl, x->first, &a)) ||
	    (err = number(ctx, pl, x->first->next, &b)))
		return err;
	switch (x->op) {
	case ARBO_OP_EQ:
		*out = a == b;
		break;
	case ARBO_OP_NE:
		*out = a != b;
		break;
	case ARBO_OP_LT:
		*out = a < b;
		break;
	case ARBO_OP_GT:
		*out = a > b;
		break;
	case ARBO_OP_LE:
		*out = a <= b;
		break;
	default:
		*out = a >= b;
		break;
	}
	return 0;
}

/*
 * Is `branch` the branch of the `if` in m that counts? The branches before
 * it are tested first, each only once.
 */
static int test(struct state *e, struct memo *m,
		const struct arbo_item *branch, int *out)
{
	const struct arbo_item *b;
	struct place pl;
	int64_t n;
	int err;

	while (!m->taken && m->next && m->next->key <= branch->key) {
		b = m->next;
		n = 1;	/* `else` */
		if (b->cond) {
			/* A condition names no node: its block counts. */
			pl.from = b->block;
			pl.file = b->file;
			pl.lineno = b->lineno;
			err = number(e->ctx, &pl, b->cond, &n);
			if (err)
				return err;
		}
		if (n)
			m->taken = b;
		m->next = arbo_next(b);
	}
	*out = m->taken == branch;
	return 0;
}

/*
 * Is the line in a branch that counts, in every `if` around it? An `if`
 * around an `include` is also around the lines of its file. The `if`
 * statements are tested from the outer one to the inner one, up to the
 * first one that drops the line.
 */
static int kept(struct state *e, const struct arbo_item *item, int *out)
{
	const struct arbo_item *branches[ARBO_MAX_DEPTH];
	const struct arbo_item *it;
	size_t nr = 0;
	size_t d;
	int err;

	*out = 1;
	/* The branches around the line, the inner one first. */
	for (it = item->parent; it; it = it->parent) {
		if (it->kind != ARBO_BRANCH)
			continue;
		if (nr >= ARBO_MAX_DEPTH)
			BAZO_BUG("more than %d 'if' statements inside each "
				 "other", ARBO_MAX_DEPTH);
		branches[nr++] = it;
	}
	for (d = 0; d < nr; d++) {
		it = branches[nr - 1 - d];
		if (d >= e->nr || e->memo[d].stmt != it->parent) {
			e->memo[d].stmt = it->parent;
			e->memo[d].next = arbo_first(it->parent);
			e->memo[d].taken = NULL;
			e->nr = d + 1;
		}
		err = test(e, &e->memo[d], it, out);
		if (err || !*out)
			return err;
	}
	return 0;
}

/*
 * Add the words of a value line to `words`, after the lookups. A name is
 * searched from the node above the node of the line. So a line with a
 * path, `a.b.c ${x}`, gives the same as the line `c ${x}` in the block
 * `a.b`.
 */
static int add_words(const struct arbo_ctx *ctx, const struct arbo_item *line,
		     struct bazo_svec *words)
{
	struct place pl = { above(ctx, line->node), line->file, line->lineno };
	const struct arbo_piece *pc = line->pieces;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t i;
	size_t n;
	int err = 0;

	for (i = 0; !err && line->words && i < line->nr_words; i++)
		err = bazo_svec_push(words, line->words[i]);
	for (i = 0; !err && !line->words && i < line->nr_pieces; i += n) {
		/* The n pieces of one word. */
		for (n = 1; i + n < line->nr_pieces &&
			    !(pc[i + n].flags & ARBO_PIECE_WORD); n++)
			;
		if (pc[i].flags & ARBO_PIECE_LONE) {
			/* All the words of the value. */
			err = lookup(ctx, &pl, pc[i].s, ARBO_TEXT, words);
			continue;
		}
		bazo_sbuf_setlen(&sb, 0);
		err = join(ctx, &pl, pc + i, n, ARBO_TEXT, &sb);
		if (!err)
			err = bazo_svec_push(words, sb.buf);
	}
	bazo_sbuf_release(&sb);
	return err;
}

int arbo_eval(const struct arbo_node *node, const struct arbo_ctx *ctx,
	      struct arbo_values *out)
{
	const struct arbo_item *line;
	size_t nr = out->nr;
	struct state e;
	int keep;
	int err = 0;

	e.ctx = ctx;
	e.nr = 0;
	if (!node)
		return 0;
	ARBO_FOR_EACH_VALUE(line, node) {
		err = kept(&e, line, &keep);
		if (err)
			break;
		if (!keep)
			continue;
		err = BAZO_ALLOC_GROW(out->v, out->nr + 1, out->alloc);
		if (err)
			break;
		bazo_svec_init(&out->v[out->nr].words);
		out->v[out->nr].item = line;
		out->nr++;
		err = add_words(ctx, line, &out->v[out->nr - 1].words);
		if (err)
			break;
	}
	if (err)
		cut_values(out, nr);
	return err;
}

int arbo_eval_one(const struct arbo_node *node,
		  const struct arbo_ctx *ctx, struct bazo_svec *words,
		  const struct arbo_item **item)
{
	const struct arbo_item *first = NULL;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf where = BAZO_SBUF_INIT;
	const struct arbo_item *line;
	size_t nr = words->nr;
	struct place pl;
	struct state e;
	int keep;
	int err = 0;

	e.ctx = ctx;
	e.nr = 0;
	if (!node) {
		if (item)
			*item = NULL;
		return 0;
	}
	ARBO_FOR_EACH_VALUE(line, node) {
		err = kept(&e, line, &keep);
		if (err)
			break;
		if (!keep)
			continue;
		if (first) {
			pl.from = node->parent;
			pl.file = line->file;
			pl.lineno = line->lineno;
			if (!(err = arbo_path(node, &path)) &&
			    !(err = arbo_put_place(&where, first->file,
						   first->lineno)))
				err = error(ctx, &pl, "second value of '%s'; "
					    "the first one is at %s",
					    path.buf, where.buf);
			break;
		}
		first = line;
		err = add_words(ctx, line, words);
		if (err)
			break;
	}
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&where);
	if (err)
		cut_words(words, nr);
	else if (item)
		*item = first;
	return err;
}

/*
 * Add the words of all kept value lines of a node to `words`. *any tells
 * if a line was kept.
 */
static int node_words(const struct arbo_node *node,
		      const struct arbo_ctx *ctx, struct bazo_svec *words,
		      int *any)
{
	const struct arbo_item *line;
	struct state e;
	int keep;
	int err = 0;

	e.ctx = ctx;
	e.nr = 0;
	*any = 0;
	ARBO_FOR_EACH_VALUE(line, node) {
		err = kept(&e, line, &keep);
		if (err)
			break;
		if (!keep)
			continue;
		*any = 1;
		err = add_words(ctx, line, words);
		if (err)
			break;
	}
	return err;
}

int arbo_lookup_default(const struct arbo_ctx *ctx, const char *name,
			struct bazo_svec *value)
{
	const struct arbo_node *from;
	const struct arbo_node *node;
	size_t nr = value->nr;
	int found = 0;
	int err = 0;

	/* The node under `from`, then under each node above it. */
	for (from = ctx->from; from && !found && !err;
	     from = above(ctx, from)) {
		node = arbo_find(from, name);
		if (node)
			err = node_words(node, ctx, value, &found);
	}
	if (err)
		cut_words(value, nr);
	else if (!found)
		err = ARBO_ENOENT;
	return err;
}

/* Memory that arbo_eval_tree() uses again for each line. */
struct scratch {
	struct bazo_svec words;
	struct arbo_piece *pieces;
	size_t alloc;
};

/*
 * Add a kept value line or block of a tree to `dst`, which is a file or a
 * block of the other tree. A value gets its words, after the lookups.
 */
static int copy_line(const struct arbo_ctx *ctx, const struct arbo_item *line,
		     struct arbo_item *dst, struct scratch *tmp,
		     struct arbo_item **out)
{
	const struct arbo_node *n;
	struct arbo_item *it;
	size_t nr = 0;
	size_t i;
	int err;

	/* The levels of the name: the nodes from the block to the line. */
	for (n = line->node; n != line->block; n = n->parent)
		nr++;
	err = BAZO_ALLOC_GROW(tmp->pieces, nr, tmp->alloc);
	if (err)
		return err;
	i = nr;
	for (n = line->node; n != line->block; n = n->parent) {
		i--;
		tmp->pieces[i].s = n->name;
		tmp->pieces[i].len = strlen(n->name);
		tmp->pieces[i].flags = 0;
	}
	err = arbo_item_add(dst, NULL, line->kind, tmp->pieces, nr, &it);
	if (err)
		return err;
	it->lineno = line->lineno;
	*out = it;
	if (line->kind != ARBO_VALUE)
		return 0;

	cut_words(&tmp->words, 0);
	err = add_words(ctx, line, &tmp->words);
	if (!err)
		err = BAZO_ALLOC_GROW(tmp->pieces, tmp->words.nr, tmp->alloc);
	if (err)
		return err;
	for (i = 0; i < tmp->words.nr; i++) {
		tmp->pieces[i].s = tmp->words.v[i];
		tmp->pieces[i].len = strlen(tmp->words.v[i]);
		tmp->pieces[i].flags = ARBO_PIECE_WORD;
	}
	it->is_text = line->is_text;
	return arbo_item_set_pieces(it, tmp->pieces, tmp->words.nr);
}

/*
 * Copy a kept item to the end of `dst`: a value line with its words, or a
 * block or an include without items. *out is the item that gets the items
 * of `it`.
 */
static int copy_item(const struct arbo_ctx *ctx, const struct arbo_item *it,
		     struct arbo_item *dst, struct scratch *tmp,
		     struct arbo_item **out)
{
	struct arbo_item *inc;
	int err;

	if (it->kind != ARBO_INCLUDE)
		return copy_line(ctx, it, dst, tmp, out);
	/* Without a path: the lines of the file are written in its place. */
	err = arbo_include_add(dst, NULL, NULL, arbo_first(it)->name, &inc);
	if (err)
		return err;
	inc->lineno = it->lineno;
	*out = arbo_first(inc);
	return 0;
}

/*
 * Does the item count, with the items in it? An include without a file
 * does not: it has no lines.
 */
static int counts(struct state *e, const struct arbo_item *it, int *out)
{
	*out = 1;
	if (it->kind == ARBO_VALUE || it->kind == ARBO_BLOCK)
		return kept(e, it, out);
	if (it->kind == ARBO_INCLUDE) {
		*out = arbo_first(it) != NULL;
		return *out ? kept(e, it, out) : 0;
	}
	return 0;
}

/* The item in the new tree that gets the items after `it`. */
static struct arbo_item *leave(const struct arbo_item *it,
			       struct arbo_item *dst)
{
	if (it->kind == ARBO_BLOCK)
		return dst->parent;
	/* `dst` is the file in the include. */
	return it->kind == ARBO_INCLUDE ? dst->parent->parent : dst;
}

/* Add a file to `out`, with the kept value lines and blocks of `file`. */
static int eval_file(struct state *e, const struct arbo_item *file,
		     struct arbo *out, struct scratch *tmp)
{
	const struct arbo_item *it = file;
	const struct arbo_item *x;
	struct arbo_item *copy = NULL;
	struct arbo_item *dst;	/* gets the lines that are in `it` */
	int in;
	int err;

	err = arbo_file_add(out, file->name, &dst);
	if (err)
		return err;
	for (;;) {
		err = counts(e, it, &in);
		if (err)
			return err;
		if (in && (it->kind == ARBO_VALUE || it->kind == ARBO_BLOCK ||
			   it->kind == ARBO_INCLUDE)) {
			err = copy_item(e->ctx, it, dst, tmp, &copy);
			if (err)
				return err;
			if (it->kind != ARBO_VALUE)
				dst = copy;
		}
		x = in ? arbo_first(it) : NULL;
		if (x) {
			it = x;
			continue;
		}
		/* The item ends, and so does each item that it is last in. */
		if (in)
			dst = leave(it, dst);
		while (it != file && !(x = arbo_next(it))) {
			it = it->parent;
			dst = leave(it, dst);
		}
		if (it == file)
			return 0;
		it = x;
	}
}

int arbo_eval_tree(const struct arbo *t,
		   const struct arbo_ctx *ctx, struct arbo *out)
{
	struct scratch tmp = { BAZO_SVEC_INIT, NULL, 0 };
	size_t nr_files = out->nr_files;
	const struct arbo_item *file;
	struct state e;
	int err = 0;

	e.ctx = ctx;
	e.nr = 0;
	ARBO_FOR_EACH_FILE(file, t) {
		err = eval_file(&e, file, out, &tmp);
		if (err)
			break;
	}
	/* On an error, the new files go away, the last one first. */
	while (err && out->nr_files > nr_files)
		arbo_file_remove(out, arbo_last_file(out));
	bazo_svec_release(&tmp.words);
	free(tmp.pieces);
	return err;
}
