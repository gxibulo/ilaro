#include <inttypes.h>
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

#define NONE ((size_t)-1)

/* Where a lookup or an expression is written. */
struct place {
	const struct arbo_node *block;
	const char *file;
	size_t lineno;
};

/* What one evaluation knows about an `if`. */
struct memo {
	const struct arbo_if *stmt;
	size_t tested;	/* number of branches whose expression was tested */
	size_t taken;	/* the branch that counts, or NONE: not found yet */
};

/*
 * One evaluation. memo[d] is for the `if` at depth d around the line that
 * was tested last. The lines come in the order of parsing, so an `if`
 * that is not around a line is never around a later line. So each `if` is
 * tested only once.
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
	const char *file = pl ? pl->file : NULL;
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
 * Report a loop: the context `from` already looks up `name`. The message
 * has the names from `from` to `ctx`, and `name` again.
 */
static int loop(const struct arbo_ctx *ctx,
		const struct arbo_ctx *from, const struct place *pl,
		const char *name)
{
	const char *names[ARBO_MAX_LOOKUPS];
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_ctx *c;
	size_t nr = 0;
	int err = 0;

	for (c = ctx; c != from->up; c = c->up)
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
 * Ask the program for the value of a name, which is written at a place.
 * The words of the value are added to `value`.
 */
static int lookup(const struct arbo_ctx *ctx, const struct place *pl,
		  const char *name, enum arbo_use use, struct bazo_svec *value)
{
	const struct arbo_ctx *c;
	struct arbo_ctx next;
	int err;

	/*
	 * The same name from the same block, asked with the same function and
	 * data: the value of the name needs itself. A lookup was asked with
	 * the function and the data of the context above it.
	 */
	for (c = ctx; c; c = c->up)
		if (c->name && c->up && c->block == pl->block &&
		    c->up->lookup == ctx->lookup && c->up->data == ctx->data &&
		    !strcmp(c->name, name))
			return loop(ctx, c, pl, name);
	if (ctx->depth >= ARBO_MAX_LOOKUPS)
		return error(ctx, pl, "more than %d lookups need each other",
			     ARBO_MAX_LOOKUPS);
	if (!ctx->lookup)
		return error(ctx, pl, "unknown name '%s'", name);

	next = *ctx;
	next.up = ctx;
	next.name = name;
	next.use = use;
	next.block = pl->block;
	next.file = pl->file;
	next.lineno = pl->lineno;
	next.depth = ctx->depth + 1;
	err = ctx->lookup(&next, name, value, ctx->data);
	if (err == ARBO_ENOENT)
		return error(ctx, pl, "unknown name '%s'", name);
	return err;
}

int arbo_lookup(const struct arbo_ctx *ctx, const char *name,
		enum arbo_use use, struct bazo_svec *value)
{
	struct place pl = { NULL, NULL, 0 };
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
static int test(struct state *e, struct memo *m, size_t branch, int *out)
{
	const struct arbo_branch *b;
	struct place pl;
	int64_t n;
	int err;

	while (m->taken == NONE && m->tested <= branch) {
		b = &m->stmt->branches[m->tested];
		n = 1;	/* `else` */
		if (b->expr) {
			pl.block = m->stmt->block;
			pl.file = m->stmt->file;
			pl.lineno = b->lineno;
			err = number(e->ctx, &pl, b->expr, &n);
			if (err)
				return err;
		}
		if (n)
			m->taken = m->tested;
		m->tested++;
	}
	*out = m->taken == branch;
	return 0;
}

/*
 * Is the line in a branch that counts, in every `if` around it? The `if`
 * statements are tested from the outer one to the inner one, up to the
 * first one that drops the line.
 */
static int kept(struct state *e, const struct arbo_line *line, int *out)
{
	const struct arbo_if *stmt;
	size_t depth;
	size_t branch;
	size_t d;
	size_t i;
	int err;

	*out = 1;
	if (!line->cond)
		return 0;
	depth = line->cond->depth;
	for (d = 0; d <= depth; d++) {
		/* The `if` at depth d around the line, and the branch. */
		stmt = line->cond;
		branch = line->branch;
		for (i = depth; i > d; i--) {
			branch = stmt->up_branch;
			stmt = stmt->up;
		}
		if (d >= e->nr || e->memo[d].stmt != stmt) {
			e->memo[d].stmt = stmt;
			e->memo[d].tested = 0;
			e->memo[d].taken = NONE;
			e->nr = d + 1;
		}
		err = test(e, &e->memo[d], branch, out);
		if (err || !*out)
			return err;
	}
	return 0;
}

/* Add the words of a value line to `words`, after the lookups. */
static int add_words(const struct arbo_ctx *ctx, const struct arbo_line *line,
		     struct bazo_svec *words)
{
	struct place pl = { line->block, line->file, line->lineno };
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
	size_t i;
	int keep;
	int err = 0;

	e.ctx = ctx;
	e.nr = 0;
	for (i = 0; !err && node && i < node->nr_values; i++) {
		line = node->values[i];
		err = kept(&e, line, &keep);
		if (err || !keep)
			continue;
		err = BAZO_ALLOC_GROW(out->v, out->nr + 1, out->alloc);
		if (err)
			break;
		bazo_svec_init(&out->v[out->nr].words);
		out->v[out->nr].line = line;
		out->nr++;
		err = add_words(ctx, line, &out->v[out->nr - 1].words);
	}
	if (err)
		cut_values(out, nr);
	return err;
}

int arbo_eval_one(const struct arbo_node *node,
		  const struct arbo_ctx *ctx, struct bazo_svec *words,
		  const struct arbo_line **line)
{
	const struct arbo_line *first = NULL;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	const struct arbo_line *l;
	size_t nr = words->nr;
	struct place pl;
	struct state e;
	size_t i;
	int keep;
	int err = 0;

	e.ctx = ctx;
	e.nr = 0;
	for (i = 0; !err && node && i < node->nr_values; i++) {
		l = node->values[i];
		err = kept(&e, l, &keep);
		if (err || !keep)
			continue;
		if (!first) {
			first = l;
			err = add_words(ctx, l, words);
			continue;
		}
		pl.block = l->block;
		pl.file = l->file;
		pl.lineno = l->lineno;
		err = arbo_path(node, &path);
		if (!err)
			err = error(ctx, &pl, "second value of '%s'; the first "
				    "one is at %s:%" PRIuMAX, path.buf,
				    first->file, (uintmax_t)first->lineno);
	}
	bazo_sbuf_release(&path);
	if (err)
		cut_words(words, nr);
	else if (line)
		*line = first;
	return err;
}

/*
 * Find or make the node of `out` for the node `src` of the other tree.
 * map has the node of `out` for each node of the other tree, or NULL.
 * `path` is memory for the nodes that `out` does not have yet.
 */
static int map_node(struct arbo *out, struct arbo_node **map,
		    const struct arbo_node *src,
		    const struct arbo_node ***path, size_t *alloc,
		    struct arbo_node **res)
{
	const struct arbo_node *n;
	size_t nr = 0;
	int err;

	for (n = src; !map[n->id]; n = n->parent) {
		err = BAZO_ALLOC_GROW(*path, nr + 1, *alloc);
		if (err)
			return err;
		(*path)[nr++] = n;
	}
	while (nr) {
		n = (*path)[--nr];
		err = arbo_get_child(out, map[n->parent->id], n->name,
				     &map[n->id]);
		if (err)
			return err;
	}
	*res = map[src->id];
	return 0;
}

int arbo_eval_tree(const struct arbo *t,
		   const struct arbo_ctx *ctx, struct arbo *out)
{
	const struct arbo_node **path = NULL;
	struct arbo_piece *pieces = NULL;
	struct bazo_svec words = BAZO_SVEC_INIT;
	struct arbo_node **map = NULL;
	const struct arbo_line *line;
	const char *file = NULL;
	struct arbo_mark mark;
	struct arbo_line tmpl;
	size_t alloc_pieces = 0;
	size_t alloc_path = 0;
	struct state e;
	size_t i;
	size_t j;
	int keep;
	int err;

	err = arbo_start(out, &mark);
	if (err)
		return err;
	if (t->nr_nodes) {
		map = bazo_calloc(t->nr_nodes, sizeof(*map));
		if (!map)
			return ARBO_ENOMEM;
		map[0] = out->root;
	}
	memset(&tmpl, 0, sizeof(tmpl));
	e.ctx = ctx;
	e.nr = 0;
	for (i = 0; !err && i < t->nr_lines; i++) {
		line = t->lines[i];
		err = kept(&e, line, &keep);
		if (err || !keep)
			continue;
		/* Each file name is added once: its lines are in a row. */
		if (!tmpl.file || line->file != file)
			err = arbo_add_file(out, line->file, &tmpl.file);
		file = line->file;
		tmpl.lineno = line->lineno;
		tmpl.is_block = line->is_block;
		cut_words(&words, 0);
		if (!err)
			err = map_node(out, map, line->node, &path,
				       &alloc_path, &tmpl.node);
		if (!err)
			err = map_node(out, map, line->block, &path,
				       &alloc_path, &tmpl.block);
		if (!err)
			err = add_words(ctx, line, &words);
		if (!err)
			err = BAZO_ALLOC_GROW(pieces, words.nr, alloc_pieces);
		for (j = 0; !err && j < words.nr; j++) {
			pieces[j].s = words.v[j];
			pieces[j].len = strlen(words.v[j]);
			pieces[j].flags = ARBO_PIECE_WORD;
		}
		if (!err)
			err = arbo_add_line(out, &tmpl, pieces, words.nr);
	}
	if (err)
		arbo_undo(out, &mark);
	bazo_svec_release(&words);
	free(pieces);
	free(path);
	free(map);
	return err;
}
