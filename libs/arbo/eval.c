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
	const struct arbo_file *file;
	size_t lineno;
};

/* What one evaluation knows about an `if`. */
struct memo {
	const struct arbo_branch *first;	/* its first branch */
	size_t nr_tested;			/* number of tested branches */
	const struct arbo_branch *taken;	/* the true one, or NULL */
};

/*
 * One evaluation. memo[d] is for the last `if` that was tested at depth d.
 * The lines of one node have the order of the document, so an `if` that is
 * not around a line is never around a later line of the node. So each `if`
 * is tested only once for a node.
 */
struct state {
	const struct arbo_ctx *ctx;
	struct memo memo[ARBO_MAX_DEPTH];
	size_t nr;
};

/* The value lines that a node has in the final tree. */
struct lines {
	struct bazo_list own;	/* the lines, until the node has its place */
	struct bazo_list *list;	/* where the lines are, NULL: not made yet */
	size_t nr;
};

/*
 * What one arbo_eval_nodes() works with. It makes the lines of each node
 * only once: when a lookup needs them, or when the node gets its place in
 * the final tree.
 */
struct arbo_final {
	struct state e;
	const struct arbo_node *root;	/* of the node tree */
	struct arbo_tree *t;		/* the final tree */
	struct lines *lines;		/* by the number of the node */
	struct arbo_piece *pieces;	/* memory for the words of one line */
	size_t alloc;
};

static void start(struct state *e, const struct arbo_ctx *ctx)
{
	e->ctx = ctx;
	e->nr = 0;
}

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
	const struct arbo_file *file = pl ? pl->file : NULL;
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
 * Give the value of a name, which is written at a place as `written`:
 * ask the lookup function of the context, or search the tree when the
 * context has none. The words of the value are added to `value`. An unknown
 * name is an error, but with ARBO_DEFINED the result is only ARBO_ENOENT.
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
		from = from ? from->parent : NULL;

	/*
	 * The same name from the same node, asked with the same function and
	 * data: the value of the name needs itself. A lookup was asked with
	 * the function and the data of the context above it.
	 */
	for (c = ctx; c; c = c->up)
		if (c->name && c->up && c->from == from &&
		    c->up->lookup == ctx->lookup && c->up->data == ctx->data &&
		    !strcmp(c->name, name))
			return loop(ctx, c, pl, name);
	if (ctx->depth >= ARBO_MAX_LOOKUPS)
		return error(ctx, pl, "more than %d lookups need each other",
			     ARBO_MAX_LOOKUPS);

	next = *ctx;
	next.up = ctx;
	next.name = name;
	next.use = use;
	next.block = pl->from;
	next.from = from;
	next.file = pl->file;
	next.lineno = pl->lineno;
	next.depth = ctx->depth + 1;
	if (ctx->lookup)
		err = ctx->lookup(&next, name, value, ctx->data);
	else
		err = arbo_lookup_default(&next, name, value);
	if (err == ARBO_ENOENT && use != ARBO_DEFINED)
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
	if (err || use == ARBO_DEFINED)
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
 * `defined` or of an expression in parentheses.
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

/* `defined ${name}`: 1 when the lookup finds a value, and 0 when not. */
static int defined(const struct arbo_ctx *ctx, const struct place *pl,
		   const struct arbo_expr *x, int64_t *out)
{
	struct bazo_svec value = BAZO_SVEC_INIT;
	int err = lookup(ctx, pl, x->pieces[0].s, ARBO_DEFINED, &value);

	bazo_svec_release(&value);
	*out = !err;
	return err == ARBO_ENOENT ? 0 : err;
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
	case ARBO_OP_DEFINED:
		return defined(ctx, pl, x, out);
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
 * Is `branch` the branch of its `if` that counts? The branches before it
 * are tested first, each only once.
 */
static int is_taken(struct state *e, const struct arbo_branch *branch,
		    int *out)
{
	const struct arbo_branch *first = branch - branch->nr;
	size_t d = branch->depth - 1;
	struct memo *m = &e->memo[d];
	const struct arbo_branch *b;
	struct place pl;
	int64_t n;
	int err;

	if (d >= e->nr || m->first != first) {
		m->first = first;
		m->nr_tested = 0;
		m->taken = NULL;
		e->nr = d + 1;
	}
	while (!m->taken && m->nr_tested <= branch->nr) {
		b = first + m->nr_tested;
		n = 1;	/* `else` */
		if (b->expr) {
			pl.from = b->node;
			pl.file = b->file;
			pl.lineno = b->lineno;
			err = number(e->ctx, &pl, b->expr, &n);
			if (err)
				return err;
		}
		m->nr_tested++;
		if (n)
			m->taken = b;
	}
	*out = m->taken == branch;
	return 0;
}

/*
 * Does a line count: is it in the branch that counts, in every `if` around
 * it? The outer ones are tested first, up to the first one that drops the
 * line.
 */
static int is_kept(struct state *e, const struct arbo_line *line, int *out)
{
	const struct arbo_branch *branches[ARBO_MAX_DEPTH];
	const struct arbo_branch *b;
	size_t nr = 0;
	int err = 0;

	for (b = line->branch; b; b = b->up)
		branches[nr++] = b;
	*out = 1;
	while (!err && *out && nr--)
		err = is_taken(e, branches[nr], out);
	return err;
}

/*
 * Add the words of a value line of a node to `words`, after the lookups. A
 * name is searched from the node above the node of the line. So a line with
 * a path, `a.b.c ${x}`, gives the same as the line `c ${x}` in the block
 * `a.b`.
 */
static int add_words(const struct arbo_ctx *ctx, const struct arbo_line *line,
		     const struct arbo_node *node, struct bazo_svec *words)
{
	struct place pl = { node->parent, line->file, line->lineno };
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
	const struct arbo_line *line;
	size_t nr = out->nr;
	struct state e;
	int keep;
	int err = 0;

	if (!node)
		return 0;
	start(&e, ctx);
	ARBO_FOR_EACH_VALUE(line, node) {
		err = is_kept(&e, line, &keep);
		if (err)
			break;
		if (!keep)
			continue;
		err = BAZO_ALLOC_GROW(out->v, out->nr + 1, out->alloc);
		if (err)
			break;
		bazo_svec_init(&out->v[out->nr].words);
		out->v[out->nr].line = line;
		out->nr++;
		err = add_words(ctx, line, node, &out->v[out->nr - 1].words);
		if (err)
			break;
	}
	if (err)
		cut_values(out, nr);
	return err;
}

/* Report a second value of a node that can have only one. */
static int second(const struct arbo_ctx *ctx, const struct arbo_node *node,
		  const struct arbo_line *first, const struct arbo_line *line)
{
	struct place pl = { node->parent, line->file, line->lineno };
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf where = BAZO_SBUF_INIT;
	int err;

	err = arbo_path(node, &path);
	if (!err)
		err = arbo_put_place(&where, first->file->name, first->lineno);
	if (!err)
		err = error(ctx, &pl, "second value of '%s'; the first one is "
			    "at %s", path.buf, where.buf);
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&where);
	return err;
}

int arbo_eval_one(const struct arbo_node *node,
		  const struct arbo_ctx *ctx, struct bazo_svec *words,
		  const struct arbo_line **out)
{
	const struct arbo_line *first = NULL;
	const struct arbo_line *line;
	size_t nr = words->nr;
	struct state e;
	int keep = 0;
	int err = 0;

	if (node) {
		start(&e, ctx);
		ARBO_FOR_EACH_VALUE(line, node) {
			err = is_kept(&e, line, &keep);
			if (!err && keep && first)
				err = second(ctx, node, first, line);
			else if (!err && keep)
				err = add_words(ctx, line, node, words);
			if (err)
				break;
			if (keep)
				first = line;
		}
	}
	if (err)
		cut_words(words, nr);
	else if (out)
		*out = first;
	return err;
}

/* Add a line of the node tree to the final tree, with these words. */
static int add_line(struct arbo_final *f, struct lines *l,
		    const struct arbo_line *line,
		    const struct bazo_svec *words)
{
	struct arbo_line *copy;
	size_t i;

	if (BAZO_ALLOC_GROW(f->pieces, words->nr, f->alloc))
		return ARBO_ENOMEM;
	for (i = 0; i < words->nr; i++) {
		f->pieces[i].s = words->v[i];
		f->pieces[i].len = strlen(words->v[i]);
		f->pieces[i].flags = ARBO_PIECE_WORD;
	}
	copy = arbo_tree_line(f->t, &l->own, &l->nr,
			      f->t->files[line->file->nr], line->lineno);
	if (!copy || arbo_tree_words(f->t, copy, f->pieces, words->nr))
		return ARBO_ENOMEM;
	copy->is_text = line->is_text;
	return 0;
}

/*
 * Give the value lines that a node has in the final tree. The first call
 * makes them. *out is NULL when there is no final tree, for a node of
 * another tree, and in a context with another lookup function or data,
 * because it can give other values.
 */
static int final_lines(struct state *e, const struct arbo_node *node,
		       struct lines **out)
{
	struct arbo_final *f = e->ctx->final;
	struct bazo_svec words = BAZO_SVEC_INIT;
	const struct arbo_node *root = node;
	const struct arbo_line *line;
	struct lines *l;
	int keep;
	int err = 0;

	*out = NULL;
	if (!f || e->ctx->lookup != f->e.ctx->lookup ||
	    e->ctx->data != f->e.ctx->data)
		return 0;
	while (root->parent)
		root = root->parent;
	if (root != f->root)
		return 0;
	*out = l = &f->lines[node->nr];
	if (l->list)
		return 0;
	bazo_list_init(&l->own);
	l->nr = 0;
	ARBO_FOR_EACH_VALUE(line, node) {
		cut_words(&words, 0);
		err = is_kept(e, line, &keep);
		if (!err && keep)
			err = add_words(e->ctx, line, node, &words);
		if (!err && keep)
			err = add_line(f, l, line, &words);
		if (err)
			break;
	}
	if (!err)
		l->list = &l->own;
	bazo_svec_release(&words);
	return err;
}

/* Has a node a kept value line? This does not evaluate its value. */
static int has_value(const struct arbo_ctx *ctx, const struct arbo_node *node,
		     int *out)
{
	const struct arbo_line *line;
	struct state e;
	int err = 0;

	start(&e, ctx);
	*out = 0;
	ARBO_FOR_EACH_VALUE(line, node) {
		err = is_kept(&e, line, out);
		if (err || *out)
			break;
	}
	return err;
}

/*
 * Add the words of all kept value lines of a node to `words`. *any tells
 * if a line was kept. With ARBO_DEFINED, this is all that is needed.
 */
static int node_words(const struct arbo_node *node,
		      const struct arbo_ctx *ctx, struct bazo_svec *words,
		      int *any)
{
	const struct arbo_line *line;
	struct lines *l;
	struct state e;
	size_t i;
	int keep;
	int err;

	if (ctx->use == ARBO_DEFINED)
		return has_value(ctx, node, any);
	start(&e, ctx);
	*any = 0;
	err = final_lines(&e, node, &l);
	if (err)
		return err;
	if (l) {
		*any = l->nr > 0;
		BAZO_LIST_FOR_EACH_ENTRY(line, l->list, struct arbo_line, link)
			for (i = 0; !err && i < line->nr_words; i++)
				err = bazo_svec_push(words, line->words[i]);
		return err;
	}
	ARBO_FOR_EACH_VALUE(line, node) {
		err = is_kept(&e, line, &keep);
		if (!err && keep) {
			*any = 1;
			err = add_words(ctx, line, node, words);
		}
		if (err)
			break;
	}
	return err;
}

/*
 * The next node of the tree below `top`, or NULL at the end. The nodes below
 * `node` come first. They are left out when `in` is 0.
 */
static const struct arbo_node *next_node(const struct arbo_node *top,
					 const struct arbo_node *node, int in)
{
	const struct arbo_node *next = NULL;

	if (in)
		next = BAZO_LIST_FIRST_ENTRY(&node->children, struct arbo_node,
					     link);
	while (!next && node != top) {
		next = BAZO_LIST_NEXT_ENTRY(node, &node->parent->children,
					    struct arbo_node, link);
		node = node->parent;
	}
	return next;
}

/* Is a node in the final tree? It needs a kept line in it or below it. */
static int is_there(const struct arbo_ctx *ctx, const struct arbo_node *top,
		    int *out)
{
	const struct arbo_node *node;
	const struct arbo_line *line;
	struct state e;
	int err = 0;

	start(&e, ctx);
	*out = 0;
	for (node = top; node; node = next_node(top, node, 1)) {
		ARBO_FOR_EACH_BLOCK(line, node)
			if (!err && !*out)
				err = is_kept(&e, line, out);
		ARBO_FOR_EACH_VALUE(line, node)
			if (!err && !*out)
				err = is_kept(&e, line, out);
		if (err || *out)
			break;
	}
	return err;
}

/* The length of a step: a `^`, or a name, `*` or `**` up to its `.`. */
static size_t step_len(const char *step)
{
	return *step == '^' ? 1 : strcspn(step, ".");
}

/* The step after this one, or NULL. The last step has no `.` after it. */
static const char *next_step(const char *step)
{
	const char *end = step + step_len(step);

	if (*step == '^')
		return end;
	return *end ? end + 1 : NULL;
}

/* 1 for the step `*`, 2 for `**`, and 0 for the other steps. */
static size_t nr_stars(const char *step)
{
	size_t nr = *step == '*' ? strspn(step, "*") : 0;

	return nr && nr <= 2 && nr == step_len(step) ? nr : 0;
}

/*
 * Do the steps of a path up to its first star. They lead to one node, or to
 * none: then *out is NULL. *path gets the steps from the star on, or NULL.
 *
 * A node in a false `if` is not there. arbo has to look at this only before
 * a `^` or a star. At the end of the path, the lines of the node tell it.
 */
static int find_node(const struct arbo_ctx *ctx, const struct arbo_node *node,
		     const char **path, const struct arbo_node **out)
{
	const char *step = *path;
	int down = 0;		/* did the last step go down? */
	int there = 1;
	int err = 0;

	while (node && step) {
		if (down && (*step == '^' || nr_stars(step)))
			err = is_there(ctx, node, &there);
		if (err || !there)
			node = NULL;
		if (!node || nr_stars(step))
			break;
		down = *step != '^';
		node = down ? arbo_tree_child(node, step, step_len(step)) :
		       node->parent;
		step = next_step(step);
	}
	*path = step;
	*out = node;
	return err;
}

/* The nodes where the steps of a path lead to. */
struct ends {
	const struct arbo_node **nodes;
	size_t nr;
	size_t alloc;
	size_t *seen;		/* the last step that led to each node, or NULL */
	size_t step;		/* the number of this step */
};

/* Add a node, only once for each step. */
static int add_end(struct ends *to, const struct arbo_node *node)
{
	int err;

	if (to->seen && to->seen[node->nr] == to->step)
		return 0;
	err = BAZO_ALLOC_GROW(to->nodes, to->nr + 1, to->alloc);
	if (err)
		return err;
	to->nodes[to->nr++] = node;
	if (to->seen)
		to->seen[node->nr] = to->step;
	return 0;
}

/* Do one step from a node, and add the nodes where it leads to. */
static int add_step(struct ends *to, const struct arbo_node *top,
		    const char *step)
{
	const struct arbo_node *node;
	size_t stars = nr_stars(step);
	int in = 1;
	int err = 0;

	if (stars == 1) {
		ARBO_FOR_EACH_CHILD(node, top)
			if (!err)
				err = add_end(to, node);
		return err;
	}
	if (!stars) {
		node = *step == '^' ? top->parent :
		       arbo_tree_child(top, step, step_len(step));
		return node ? add_end(to, node) : 0;
	}
	for (node = top; node && !err; node = next_node(top, node, in)) {
		/* With a node, `**` has added all nodes below it. */
		in = to->seen[node->nr] != to->step;
		err = add_end(to, node);
	}
	return err;
}

/* Put the nodes in the order of the tree. All of them are below `top`. */
static void sort_ends(struct ends *to, const struct arbo_node *top)
{
	const struct arbo_node *node = top;
	size_t i = 0;

	while (i < to->nr) {
		if (to->seen[node->nr] == to->step)
			to->nodes[i++] = node;
		node = next_node(top, node, 1);
	}
}

/*
 * Do the steps of a path from its first star on, and add the words of all
 * nodes where they lead to. *any tells if one of them has a value.
 */
static int list_words(const struct arbo_ctx *ctx, const struct arbo_node *top,
		      const char *step, struct bazo_svec *words, int *any)
{
	const struct arbo_node *root = top;
	struct ends to = { NULL, 0, 0, NULL, 0 };
	size_t nr;
	size_t i;
	int down = 0;		/* did the last step go down? */
	int there;
	int has;
	int err;

	*any = 0;
	while (root->parent)
		root = root->parent;
	err = add_end(&to, top);
	for (; !err && step; step = next_step(step)) {
		/* From here on, several ways can lead to one node. */
		if (!to.seen && (*step == '^' || nr_stars(step) == 2)) {
			nr = ((const struct arbo_tree *)root)->nr_nodes + 1;
			to.seen = bazo_calloc(nr, sizeof(*to.seen));
			if (!to.seen)
				err = ARBO_ENOMEM;
		}
		if (*step == '^' && top->parent)
			top = top->parent;
		to.step++;
		nr = to.nr;
		for (i = 0; !err && i < nr; i++) {
			there = 1;
			if (down && *step == '^')
				err = is_there(ctx, to.nodes[i], &there);
			if (!err && there)
				err = add_step(&to, to.nodes[i], step);
		}
		to.nr -= nr;
		memmove(to.nodes, to.nodes + nr, to.nr * sizeof(*to.nodes));
		down = *step != '^';
	}
	if (!err && to.seen)
		sort_ends(&to, top);
	for (i = 0; !err && i < to.nr; i++) {
		err = node_words(to.nodes[i], ctx, words, &has);
		*any |= has;
	}
	free(to.nodes);
	free(to.seen);
	return err;
}

int arbo_lookup_default(const struct arbo_ctx *ctx, const char *name,
			struct bazo_svec *value)
{
	const struct arbo_node *from;
	const struct arbo_node *node;
	const char *path;
	size_t nr = value->nr;
	int found = 0;
	int err = 0;

	/* The same steps from `from`, then from each node above it. */
	for (from = ctx->from; from && !found && !err; from = from->parent) {
		path = name;
		err = find_node(ctx, from, &path, &node);
		if (err || !node)
			continue;
		if (path) {
			/* A list can be empty. So the search ends here. */
			err = list_words(ctx, node, path, value, &found);
			if (ctx->use != ARBO_DEFINED)
				found = 1;
			break;
		}
		err = node_words(node, ctx, value, &found);
	}
	if (err)
		cut_words(value, nr);
	else if (!found)
		err = ARBO_ENOENT;
	return err;
}

/* Copy the files. Each one is after the file with its `include` line. */
static int copy_files(struct arbo_final *f, const struct arbo_tree *from)
{
	const struct arbo_file *file;
	const char *name;
	size_t i;

	for (i = 0; i < from->nr_files; i++) {
		file = from->files[i];
		name = arbo_tree_str(f->t, file->name);
		if (!name || !arbo_tree_file(f->t, name, !file->from ? NULL :
					     f->t->files[file->from->nr],
					     file->lineno))
			return ARBO_ENOMEM;
	}
	return 0;
}

/* Move the value lines of a node to its place in the final tree. */
static int copy_values(struct arbo_final *f, const struct arbo_node *node,
		       struct arbo_node *to)
{
	struct lines *l;
	int err = final_lines(&f->e, node, &l);

	if (err)
		return err;
	bazo_list_splice_tail(&l->own, &to->values);
	to->nr_values = l->nr;
	l->list = &to->values;
	return 0;
}

/* Add the kept blocks of a node to the node of the final tree. */
static int copy_blocks(struct arbo_final *f, const struct arbo_node *node,
		       struct arbo_node *to)
{
	const struct arbo_line *line;
	int keep;
	int err;

	ARBO_FOR_EACH_BLOCK(line, node) {
		err = is_kept(&f->e, line, &keep);
		if (err)
			return err;
		if (keep && !arbo_tree_line(f->t, &to->blocks, &to->nr_blocks,
					    f->t->files[line->file->nr],
					    line->lineno))
			return ARBO_ENOMEM;
	}
	return 0;
}

/* The end of a node. It goes away when it has no line and no node in it. */
static struct arbo_node *leave(struct arbo_node *node)
{
	struct arbo_node *parent = node->parent;

	if (!node->nr_values && !node->nr_blocks && !node->nr_children)
		arbo_tree_drop(node);
	return parent;
}

/* Add the kept lines of all nodes to the final tree. */
static int copy_nodes(struct arbo_final *f, const struct arbo_node *root)
{
	struct arbo_node *to = &f->t->root;	/* the node for `node` */
	const struct arbo_node *node = root;
	const struct arbo_node *x;
	int err;

	for (;;) {
		x = BAZO_LIST_FIRST_ENTRY(&node->children, struct arbo_node,
					  link);
		while (!x) {
			if (node == root)
				return 0;
			to = leave(to);
			x = BAZO_LIST_NEXT_ENTRY(node, &node->parent->children,
						 struct arbo_node, link);
			node = node->parent;
		}
		node = x;
		to = arbo_tree_node(f->t, to, node->name);
		if (!to)
			return ARBO_ENOMEM;
		if ((err = copy_values(f, node, to)) ||
		    (err = copy_blocks(f, node, to)))
			return err;
	}
}

int arbo_eval_nodes(const struct arbo_node *root, const struct arbo_ctx *ctx,
		    struct arbo_node **out)
{
	const struct arbo_tree *tree = (const struct arbo_tree *)root;
	struct arbo_final f = { 0 };
	struct arbo_ctx own = *ctx;
	int err = ARBO_ENOMEM;

	if (root->parent)
		return ARBO_EINVAL;
	own.final = &f;
	start(&f.e, &own);
	f.root = root;
	f.t = arbo_tree_new();
	f.lines = bazo_calloc(tree->nr_nodes + 1, sizeof(*f.lines));
	if (f.t && f.lines)
		err = copy_files(&f, tree);
	if (!err)
		err = copy_nodes(&f, root);
	free(f.lines);
	free(f.pieces);
	if (!err)
		*out = &f.t->root;
	else if (f.t)
		arbo_free_nodes(&f.t->root);
	return err;
}
