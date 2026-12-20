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

#define NONE ((size_t)-1)

/* An open block or an open `if`. */
struct frame {
	struct arbo_if *stmt;	/* the `if`, or NULL for a block */
	struct arbo_node *block;	/* the block around this frame */
	size_t lineno;			/* the line that opened it */
	int has_else;
};

/* A node of an expression, before the expression gets its memory. */
struct enode {
	enum arbo_op op;
	int lone;
	size_t piece;		/* an operand: its first piece */
	size_t nr_pieces;
	size_t first;		/* an operator: its first operand, or NONE */
	size_t next;		/* the next operand of the same operator */
};

struct parser {
	struct arbo *t;
	const char *file;
	size_t lineno;
	struct bazo_sbuf *msg;

	struct arbo_node *block;	/* the block of the next line */
	struct arbo_if *cond;	/* the `if` around the next line */
	size_t branch;			/* the branch of cond */
	struct frame *frames;
	size_t nr_frames;
	size_t alloc_frames;

	/*
	 * The parts of the line that is parsed now. reserve() makes room for
	 * the whole line, so adding a part cannot fail, and buf does not move.
	 */
	char *buf;			/* the bytes of all pieces */
	size_t len;
	size_t alloc_buf;
	struct arbo_piece *pieces;
	size_t nr_pieces;
	size_t alloc_pieces;
	struct enode *nodes;
	size_t nr_nodes;
	size_t alloc_nodes;

	/* A value line without words. Text lines can follow it. */
	struct arbo_node *pending;
	size_t pending_lineno;
	struct bazo_sbuf text;
	int has_text;
};

static int is_space(char c)
{
	return c == ' ' || c == '\t';
}

static int is_digit(char c)
{
	return c >= '0' && c <= '9';
}

static int is_alnum(char c)
{
	return is_digit(c) || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static int is_hex(char c)
{
	return is_digit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

/* A character of a name level without quotes. */
static int is_plain(char c)
{
	return is_alnum(c) || c == '_' || c == '-';
}

static const char *skip(const char *s, const char *end)
{
	while (s < end && is_space(*s))
		s++;
	return s;
}

/*
 * Is the rest of the line empty, or a comment? A comment needs a space or
 * a tab before its '#'.
 */
static int tail(const char *s, const char *end)
{
	const char *q = skip(s, end);

	return q == end || (*q == '#' && q > s);
}

/* The text for a byte in a message. buf has 12 bytes. */
static const char *show(char c, char *buf)
{
	static const char hex[] = "0123456789abcdef";
	unsigned char u = (unsigned char)c;

	if (c == ' ')
		return "a space";
	if (c == '\t')
		return "a tab";
	if (c == '\'')
		return "\"'\"";
	if (u > 0x20 && u < 0x7f) {
		buf[0] = '\'';
		buf[1] = c;
		buf[2] = '\'';
		buf[3] = '\0';
	} else {
		memcpy(buf, "byte 0x", 7);
		buf[7] = hex[u >> 4];
		buf[8] = hex[u & 15];
		buf[9] = '\0';
	}
	return buf;
}

static int error(struct parser *p, const char *fmt, ...) BAZO_PRINTF(2, 3);

/* Write "file:line: message" for the line that is parsed now. */
static int error(struct parser *p, const char *fmt, ...)
{
	va_list ap;
	int err;

	va_start(ap, fmt);
	err = arbo_verror(p->msg, p->file, p->lineno, fmt, ap);
	va_end(ap);
	return err;
}

/* Make room for the parts of a line of n bytes, and drop the old parts. */
static int reserve(struct parser *p, size_t n)
{
	int err;

	if (n > SIZE_MAX / 2 - 1)
		return ARBO_ENOMEM;
	/* Each piece has at least one byte of the line, and a 0 byte. */
	if ((err = BAZO_ALLOC_GROW(p->buf, 2 * n + 2, p->alloc_buf)) ||
	    (err = BAZO_ALLOC_GROW(p->pieces, n + 1, p->alloc_pieces)))
		return err;
	p->len = 0;
	p->nr_pieces = 0;
	p->nr_nodes = 0;
	return 0;
}

/* Start a piece after the 0 byte of the piece before it. */
static void new_piece(struct parser *p, unsigned flags)
{
	struct arbo_piece *pc;

	if (p->nr_pieces)
		p->len++;
	if (p->nr_pieces >= p->alloc_pieces || p->len >= p->alloc_buf)
		BAZO_BUG("no room for a piece");
	pc = &p->pieces[p->nr_pieces++];
	pc->s = p->buf + p->len;
	pc->len = 0;
	pc->flags = flags;
	p->buf[p->len] = '\0';
}

/* Add bytes to the last piece. */
static void add_bytes(struct parser *p, const char *s, size_t n)
{
	if (n >= p->alloc_buf - p->len)
		BAZO_BUG("no room for %" PRIuMAX " bytes", (uintmax_t)n);
	memcpy(p->buf + p->len, s, n);
	p->len += n;
	p->buf[p->len] = '\0';
	p->pieces[p->nr_pieces - 1].len += n;
}

/*
 * Add text to the word whose first piece has the number `first`. Text
 * after text is one piece.
 */
static void add_text(struct parser *p, size_t first, const char *s, size_t n)
{
	if (p->nr_pieces == first)
		new_piece(p, ARBO_PIECE_WORD);
	else if (p->pieces[p->nr_pieces - 1].flags & ARBO_PIECE_LOOKUP)
		new_piece(p, 0);
	add_bytes(p, s, n);
}

/*
 * Parse `\` and the character after it. *sp points to the `\` and moves
 * after the character, and *c gets the character.
 */
static int escape(struct parser *p, const char **sp, const char *end, char *c)
{
	const char *s = *sp + 1;

	if (s == end)
		return error(p, "'\\' at the end of the line");
	if (is_alnum(*s))
		return error(p, "'\\%c' has no meaning; '\\' stands only "
			     "before a character that is not a letter or a "
			     "digit", *s);
	*c = *s;
	*sp = s + 1;
	return 0;
}

/*
 * Parse `${name}` and add it to the word whose first piece has the number
 * `first`. *sp points to the `$` and moves after the `}`.
 */
static int lookup(struct parser *p, size_t first, const char **sp,
		  const char *end)
{
	const char *s = *sp + 1;
	const char *name;
	const char *level;
	char tmp[12];

	if (s == end || *s != '{')
		return error(p, "'$' needs '{' after it; write '\\$' for a "
			     "dollar sign");
	name = ++s;
	for (;;) {
		level = s;
		while (s < end && is_plain(*s))
			s++;
		if (s == end)
			return error(p, "'${' without '}'");
		if (s == level && (*s == '}' || *s == '.'))
			return error(p, "empty name level in '${}'");
		if (*s == '}')
			break;
		if (*s != '.')
			return error(p, "unexpected %s in '${}'; the name has "
				     "only letters, digits, '_', '-' and '.'",
				     show(*s, tmp));
		s++;
	}
	new_piece(p, ARBO_PIECE_LOOKUP |
		     (p->nr_pieces == first ? ARBO_PIECE_WORD : 0));
	add_bytes(p, name, (size_t)(s - name));
	*sp = s + 1;
	return 0;
}

/*
 * Parse a string in quotes and add it to the word whose first piece has
 * the number `first`. *sp points to the first quote and moves after the
 * last one.
 */
static int quoted(struct parser *p, size_t first, const char **sp,
		  const char *end)
{
	const char *s = *sp + 1;
	const char *q;
	char c;
	int err;

	for (;;) {
		q = s;
		while (q < end && *q != '"' && *q != '\\' && *q != '$')
			q++;
		if (q > s)
			add_text(p, first, s, (size_t)(q - s));
		s = q;
		if (s == end)
			return error(p, "'\"' without the closing '\"'");
		if (*s == '"')
			break;
		if (*s == '$') {
			err = lookup(p, first, &s, end);
		} else {
			err = escape(p, &s, end, &c);
			if (!err)
				add_text(p, first, &c, 1);
		}
		if (err)
			return err;
	}
	*sp = s + 1;
	return 0;
}

/*
 * Parse a word of a value line. *sp points to its first character and
 * moves to the space or the tab after it, or to the end of the line.
 */
static int word(struct parser *p, const char **sp, const char *end)
{
	size_t first = p->nr_pieces;
	const char *s = *sp;
	int quotes = 0;
	int err = 0;
	char c;

	while (!err && s < end && !is_space(*s)) {
		switch (*s) {
		case '"':
			quotes = 1;
			err = quoted(p, first, &s, end);
			break;
		case '\\':
			err = escape(p, &s, end, &c);
			if (!err)
				add_text(p, first, &c, 1);
			break;
		case '$':
			err = lookup(p, first, &s, end);
			break;
		case '\'':
			err = error(p, "\"'\" is not a quote; write '\"' for "
				    "quotes, or \"\\'\" for the character");
			break;
		case '{':
		case '}':
			err = error(p, "'%c' in a word needs quotes", *s);
			break;
		default:
			add_text(p, first, s, 1);
			s++;
		}
	}
	if (err)
		return err;
	if (p->nr_pieces == first)
		add_text(p, first, "", 0);	/* the word is `""` */
	else if (p->nr_pieces == first + 1 && !quotes &&
		 (p->pieces[first].flags & ARBO_PIECE_LOOKUP))
		p->pieces[first].flags |= ARBO_PIECE_LONE;
	*sp = s;
	return 0;
}

/*
 * Parse the name at the start of a line: each level becomes a piece. *sp
 * moves after the name. *plain is 1 when the name is one level without
 * quotes, so it can be a keyword.
 */
static int parse_name(struct parser *p, const char **sp, const char *end,
		      int *plain)
{
	const char *s = *sp;
	const char *q;
	char tmp[12];
	char c;
	int err;

	*plain = 1;
	for (;;) {
		new_piece(p, 0);
		if (s < end && *s == '"') {
			*plain = 0;
			s++;
			while (s < end && *s != '"') {
				if (*s == '$')
					return error(p, "'$' in a name needs "
						     "'\\' before it");
				c = *s;
				if (c != '\\')
					s++;
				else if ((err = escape(p, &s, end, &c)))
					return err;
				add_bytes(p, &c, 1);
			}
			if (s == end)
				return error(p, "'\"' without the closing "
					     "'\"'");
			s++;
			if (!p->pieces[p->nr_pieces - 1].len)
				return error(p, "empty name level");
		} else {
			q = s;
			while (q < end && is_plain(*q))
				q++;
			if (q == s && p->nr_pieces > 1)
				return error(p, "'.' without a name level "
					     "after it");
			if (q == s)
				return error(p, "unexpected %s at the start of "
					     "the line", show(*s, tmp));
			add_bytes(p, s, (size_t)(q - s));
			s = q;
		}
		if (s == end || *s != '.')
			break;
		s++;
		*plain = 0;
	}
	*sp = s;
	return 0;
}

/* Find or make the node of the name in the pieces, and drop the pieces. */
static int resolve(struct parser *p, struct arbo_node **out)
{
	struct arbo_node *node = p->block;
	size_t i;
	int err;

	for (i = 0; i < p->nr_pieces; i++) {
		err = arbo_get_child(p->t, node, p->pieces[i].s, &node);
		if (err)
			return err;
	}
	p->len = 0;
	p->nr_pieces = 0;
	*out = node;
	return 0;
}

/* Add a line of the node, at the place where the parser is now. */
static int add_line(struct parser *p, struct arbo_node *node,
		    size_t lineno, int is_block,
		    const struct arbo_piece *pieces, size_t nr)
{
	struct arbo_line line;

	memset(&line, 0, sizeof(line));
	line.file = p->file;
	line.lineno = lineno;
	line.node = node;
	line.block = p->block;
	line.is_block = is_block;
	line.cond = p->cond;
	line.branch = p->branch;
	return arbo_add_line(p->t, &line, pieces, nr);
}

/* Add the value line without words that waits for its text lines. */
static int flush(struct parser *p)
{
	struct arbo_node *node = p->pending;
	struct arbo_piece piece;

	if (!node)
		return 0;
	p->pending = NULL;
	if (!p->has_text)
		return add_line(p, node, p->pending_lineno, 0, NULL, 0);
	/* The text lines are one word. */
	piece.s = p->text.buf;
	piece.len = p->text.len;
	piece.flags = ARBO_PIECE_WORD;
	return add_line(p, node, p->pending_lineno, 0, &piece, 1);
}

/* A text line: s points after the `|`. */
static int text_line(struct parser *p, const char *s, const char *end)
{
	int err;

	if (!p->pending)
		return error(p, "a text line follows only a value line "
			     "without words, or another text line");
	if (s < end && *s == ' ')
		s++;
	if (p->has_text && (err = bazo_sbuf_addch(&p->text, '\n')))
		return err;
	p->has_text = 1;
	return bazo_sbuf_add(&p->text, s, (size_t)(end - s));
}

/* Remember an open block, or an open `if` when stmt is not NULL. */
static int push(struct parser *p, struct arbo_if *stmt)
{
	struct frame *f;
	int err;

	err = BAZO_ALLOC_GROW(p->frames, p->nr_frames + 1, p->alloc_frames);
	if (err)
		return err;
	f = &p->frames[p->nr_frames++];
	f->stmt = stmt;
	f->block = p->block;
	f->lineno = p->lineno;
	f->has_else = 0;
	return 0;
}

/* A block line `name {` of the node. */
static int open_block(struct parser *p, struct arbo_node *node)
{
	int err;

	if ((err = add_line(p, node, p->lineno, 1, NULL, 0)) ||
	    (err = push(p, NULL)))
		return err;
	p->block = node;
	return 0;
}

/* A `}` line: s points after the `}`. */
static int close_block(struct parser *p, const char *s, const char *end)
{
	struct frame *f;
	size_t i;

	if (!tail(s, end))
		return error(p, "only a comment can follow '}'");
	for (i = p->nr_frames; i > 0 && p->frames[i - 1].stmt; i--)
		;
	if (!i)
		return error(p, "'}' without a block");
	f = &p->frames[p->nr_frames - 1];
	if (f->stmt)
		return error(p, "'}' before the 'endif' of the 'if' of line %"
			     PRIuMAX, (uintmax_t)f->lineno);
	p->block = f->block;
	p->nr_frames--;
	return 0;
}

/* Add a node to the expression that is parsed now. */
static size_t new_node(struct parser *p, enum arbo_op op)
{
	struct enode *n;

	if (p->nr_nodes >= p->alloc_nodes)
		BAZO_BUG("no room for a node");
	n = &p->nodes[p->nr_nodes];
	n->op = op;
	n->lone = 0;
	n->piece = 0;
	n->nr_pieces = 0;
	n->first = NONE;
	n->next = NONE;
	return p->nr_nodes++;
}

/* The comparison operator at s, or 0. *n gets its length. */
static enum arbo_op cmpop(const char *s, const char *end, size_t *n)
{
	size_t left = (size_t)(end - s);

	*n = 2;
	if (left >= 2 && s[1] == '=') {
		if (s[0] == '=')
			return ARBO_OP_EQ;
		if (s[0] == '!')
			return ARBO_OP_NE;
		if (s[0] == '<')
			return ARBO_OP_LE;
		if (s[0] == '>')
			return ARBO_OP_GE;
	}
	if (left >= 2 && s[0] == 'e' && s[1] == 'q')
		return ARBO_OP_TEXT_EQ;
	if (left >= 2 && s[0] == 'n' && s[1] == 'e')
		return ARBO_OP_TEXT_NE;
	*n = 1;
	if (left >= 1 && s[0] == '<')
		return ARBO_OP_LT;
	if (left >= 1 && s[0] == '>')
		return ARBO_OP_GT;
	return ARBO_OP_OPERAND;
}

/*
 * number ::= '-'? ('0' [xX] [0-9A-Fa-f]+ | [0-9]+)
 *
 * Return the end of the number at s, or s when there is no number.
 */
static const char *number(const char *s, const char *end)
{
	const char *q = s;

	if (q < end && *q == '-')
		q++;
	if (end - q >= 3 && q[0] == '0' && (q[1] == 'x' || q[1] == 'X') &&
	    is_hex(q[2])) {
		for (q += 3; q < end && is_hex(*q); q++)
			;
		return q;
	}
	if (q == end || !is_digit(*q))
		return s;
	while (q < end && is_digit(*q))
		q++;
	return q;
}

static int chain(struct parser *p, const char **sp, const char *end,
		 unsigned depth, enum arbo_op op, size_t *out);

/*
 * primary ::= lookup | string | number | '(' expr S* ')'
 *
 * depth is the number of `(` and `!` around the primary.
 */
static int primary(struct parser *p, const char **sp, const char *end,
		   unsigned depth, size_t *out)
{
	size_t first = p->nr_pieces;
	const char *s = *sp;
	const char *q;
	char tmp[12];
	size_t node;
	int lone = 0;
	int err = 0;

	if (s < end && *s == '(') {
		if (depth >= ARBO_MAX_DEPTH)
			return error(p, "more than %d '(' and '!' inside each "
				     "other", ARBO_MAX_DEPTH);
		s = skip(s + 1, end);
		err = chain(p, &s, end, depth + 1, ARBO_OP_OR, out);
		if (err)
			return err;
		s = skip(s, end);
		if (s == end || *s != ')')
			return error(p, "'(' without ')'");
		*sp = s + 1;
		return 0;
	}

	if (s < end && *s == '$') {
		lone = 1;
		err = lookup(p, first, &s, end);
	} else if (s < end && *s == '"') {
		err = quoted(p, first, &s, end);
		if (!err && p->nr_pieces == first)
			add_text(p, first, "", 0);
	} else {
		q = number(s, end);
		if (q == s) {
			while (q < end && is_plain(*q))
				q++;
			if (q > s)
				return error(p, "'%.*s' is a word without "
					     "quotes; write '${name}' for a "
					     "value, or quotes around text",
					     q - s > 40 ? 40 : (int)(q - s), s);
			if (s == end)
				return error(p, "the condition ends before a "
					     "value");
			return error(p, "unexpected %s; a value is '${name}', "
				     "a string in quotes, a number or '('",
				     show(*s, tmp));
		}
		add_text(p, first, s, (size_t)(q - s));
		s = q;
	}
	if (err)
		return err;
	node = new_node(p, ARBO_OP_OPERAND);
	p->nodes[node].lone = lone;
	p->nodes[node].piece = first;
	p->nodes[node].nr_pieces = p->nr_pieces - first;
	*sp = s;
	*out = node;
	return 0;
}

/*
 * term    ::= not | compare
 * not     ::= '!' S* (not | primary)
 * compare ::= primary (S* cmpop S* primary)?
 */
static int term(struct parser *p, const char **sp, const char *end,
		unsigned depth, size_t *out)
{
	const char *s = *sp;
	enum arbo_op op;
	size_t node;
	size_t a;
	size_t b;
	size_t n;
	int err;

	if (s < end && *s == '!') {
		if (depth >= ARBO_MAX_DEPTH)
			return error(p, "more than %d '(' and '!' inside each "
				     "other", ARBO_MAX_DEPTH);
		s = skip(s + 1, end);
		if (s < end && *s == '!')
			err = term(p, &s, end, depth + 1, &a);
		else
			err = primary(p, &s, end, depth + 1, &a);
		if (err)
			return err;
		if (cmpop(skip(s, end), end, &n))
			return error(p, "'!' before a comparison needs "
				     "parentheses: write '!(a == b)' or "
				     "'(!a) == b'");
		node = new_node(p, ARBO_OP_NOT);
		p->nodes[node].first = a;
		*sp = s;
		*out = node;
		return 0;
	}

	err = primary(p, &s, end, depth, &a);
	if (err)
		return err;
	op = cmpop(skip(s, end), end, &n);
	if (op) {
		s = skip(skip(s, end) + n, end);
		err = primary(p, &s, end, depth, &b);
		if (err)
			return err;
		if (cmpop(skip(s, end), end, &n))
			return error(p, "a comparison cannot be compared "
				     "again without parentheses");
		node = new_node(p, op);
		p->nodes[node].first = a;
		p->nodes[a].next = b;
		a = node;
	}
	*sp = s;
	*out = a;
	return 0;
}

/*
 * or  ::= and (S* '||' S* and)*
 * and ::= term (S* '&&' S* term)*
 *
 * op is ARBO_OP_OR or ARBO_OP_AND. A row of the same operator is one
 * node with all the operands.
 */
static int chain(struct parser *p, const char **sp, const char *end,
		 unsigned depth, enum arbo_op op, size_t *out)
{
	char c = op == ARBO_OP_OR ? '|' : '&';
	size_t last = NONE;
	const char *q;
	size_t node;
	size_t next;
	size_t top;
	int err;

	if (op == ARBO_OP_OR)
		err = chain(p, sp, end, depth, ARBO_OP_AND, &node);
	else
		err = term(p, sp, end, depth, &node);
	if (err)
		return err;
	for (;;) {
		q = skip(*sp, end);
		if (end - q < 2 || q[0] != c || q[1] != c)
			break;
		*sp = skip(q + 2, end);
		if (op == ARBO_OP_OR)
			err = chain(p, sp, end, depth, ARBO_OP_AND, &next);
		else
			err = term(p, sp, end, depth, &next);
		if (err)
			return err;
		if (last == NONE) {
			top = new_node(p, op);
			p->nodes[top].first = node;
			last = node;
			node = top;
		}
		p->nodes[last].next = next;
		last = next;
	}
	*out = node;
	return 0;
}

/*
 * Parse the expression of an `if` or `elif` line: s points after the
 * keyword. *root gets the number of its top node.
 */
static int condition(struct parser *p, const char *s, const char *end,
		     size_t *root)
{
	char tmp[12];
	int err;

	/* Each node has at least one byte of the line. */
	err = BAZO_ALLOC_GROW(p->nodes, (size_t)(end - s) + 1, p->alloc_nodes);
	if (err)
		return err;
	p->len = 0;
	p->nr_pieces = 0;
	p->nr_nodes = 0;
	s = skip(s, end);
	err = chain(p, &s, end, 0, ARBO_OP_OR, root);
	if (err || tail(s, end))
		return err;
	s = skip(s, end);
	if (*s == '=')
		return error(p, "'=' is not an operator; write '==' for "
			     "numbers, or 'eq' for text");
	if (*s == ')')
		return error(p, "')' without '('");
	if (*s == '#')
		return error(p, "a comment needs a space before '#'");
	return error(p, "unexpected %s in the condition", show(*s, tmp));
}

/*
 * Add a branch to an `if`, with the expression that was parsed last. root
 * is the number of its top node, or NONE for `else`.
 */
static int add_branch(struct parser *p, struct arbo_if *stmt, size_t root)
{
	struct arbo_branch *b;
	struct arbo_piece *pieces;
	struct arbo_expr *nodes;
	const struct enode *n;
	size_t len = p->len + 1;	/* with the 0 byte of the last piece */
	size_t nr = p->nr_nodes > p->nr_pieces ? p->nr_nodes : p->nr_pieces;
	char *text;
	size_t i;
	int err;

	err = BAZO_ALLOC_GROW(stmt->branches, stmt->nr + 1, stmt->alloc);
	if (err)
		return err;
	b = &stmt->branches[stmt->nr];
	b->expr = NULL;
	b->mem = NULL;
	b->lineno = p->lineno;
	if (root != NONE) {
		/* One memory block: the nodes, the pieces and the text. */
		if (nr > (SIZE_MAX - len) / (sizeof(*nodes) + sizeof(*pieces)))
			return ARBO_ENOMEM;
		nodes = bazo_malloc(p->nr_nodes * sizeof(*nodes) +
				    p->nr_pieces * sizeof(*pieces) + len);
		if (!nodes)
			return ARBO_ENOMEM;
		pieces = (struct arbo_piece *)(nodes + p->nr_nodes);
		text = (char *)(pieces + p->nr_pieces);
		memcpy(text, p->buf, len);
		for (i = 0; i < p->nr_pieces; i++) {
			pieces[i] = p->pieces[i];
			pieces[i].s = text + (p->pieces[i].s - p->buf);
		}
		for (i = 0; i < p->nr_nodes; i++) {
			n = &p->nodes[i];
			nodes[i].op = n->op;
			nodes[i].lone = n->lone;
			nodes[i].pieces = pieces + n->piece;
			nodes[i].nr_pieces = n->nr_pieces;
			nodes[i].first = n->first == NONE ? NULL :
					 &nodes[n->first];
			nodes[i].next = n->next == NONE ? NULL :
					&nodes[n->next];
		}
		b->expr = &nodes[root];
		b->mem = nodes;
	}
	stmt->nr++;
	return 0;
}

/* An `if` line: s points after the keyword. */
static int open_if(struct parser *p, const char *s, const char *end)
{
	struct arbo_if *stmt;
	size_t root;
	int err;

	if (p->cond && p->cond->depth + 1 >= ARBO_MAX_DEPTH)
		return error(p, "more than %d 'if' statements inside each "
			     "other", ARBO_MAX_DEPTH);
	if ((err = condition(p, s, end, &root)) ||
	    (err = arbo_add_if(p->t, &stmt)))
		return err;
	stmt->up = p->cond;
	stmt->up_branch = p->branch;
	stmt->depth = p->cond ? p->cond->depth + 1 : 0;
	stmt->block = p->block;
	stmt->file = p->file;
	if ((err = add_branch(p, stmt, root)) || (err = push(p, stmt)))
		return err;
	p->cond = stmt;
	p->branch = 0;
	return 0;
}

/*
 * Find the open `if` of an `elif`, `else` or `endif` line. The line and
 * its `if` are in the same block. On an error, *out is NULL.
 */
static int if_frame(struct parser *p, const char *keyword, struct frame **out)
{
	struct frame *f;
	size_t i;

	*out = NULL;
	for (i = p->nr_frames; i > 0 && !p->frames[i - 1].stmt; i--)
		;
	if (!i)
		return error(p, "'%s' without 'if'", keyword);
	f = &p->frames[p->nr_frames - 1];
	if (!f->stmt)
		return error(p, "'%s' before the '}' of the block of line %"
			     PRIuMAX, keyword, (uintmax_t)f->lineno);
	*out = f;
	return 0;
}

/* An `elif` or `else` line: s points after the keyword. */
static int next_branch(struct parser *p, const char *s, const char *end,
		       int is_elif)
{
	const char *keyword = is_elif ? "elif" : "else";
	size_t root = NONE;
	struct frame *f;
	const char *q;
	int err;

	err = if_frame(p, keyword, &f);
	if (err)
		return err;
	if (f->has_else)
		return error(p, "'%s' after 'else'", keyword);
	if (is_elif) {
		err = condition(p, s, end, &root);
		if (err)
			return err;
	} else if (!tail(s, end)) {
		q = skip(s, end);
		if (end - q >= 2 && q[0] == 'i' && q[1] == 'f' &&
		    (end - q == 2 || !is_plain(q[2])))
			return error(p, "'else if' is not a keyword; write "
				     "'elif'");
		return error(p, "only a comment can follow 'else'");
	}
	err = add_branch(p, f->stmt, root);
	if (err)
		return err;
	f->has_else = !is_elif;
	p->branch = f->stmt->nr - 1;
	return 0;
}

/* An `endif` line: s points after the keyword. */
static int close_if(struct parser *p, const char *s, const char *end)
{
	struct frame *f;
	int err;

	if (!tail(s, end))
		return error(p, "only a comment can follow 'endif'");
	err = if_frame(p, "endif", &f);
	if (err)
		return err;
	p->cond = f->stmt->up;
	p->branch = f->stmt->up_branch;
	p->nr_frames--;
	return 0;
}

/* Parse one line of len bytes, without its line end. */
static int parse_line(struct parser *p, const char *s, size_t len)
{
	const char *end = s + len;
	struct arbo_node *node;
	const char *keyword;
	const char *q;
	char tmp[12];
	int plain;
	int err;

	if (memchr(s, '\0', len))
		return error(p, "NUL byte");
	s = skip(s, end);
	if (s < end && *s == '|')
		return text_line(p, s + 1, end);
	/* Every other line ends the text of a value line. */
	err = flush(p);
	if (err || s == end || *s == '#')
		return err;
	if (*s == '}')
		return close_block(p, s + 1, end);

	if ((err = reserve(p, (size_t)(end - s))) ||
	    (err = parse_name(p, &s, end, &plain)))
		return err;
	if (plain) {
		keyword = p->pieces[0].s;
		if (!strcmp(keyword, "if"))
			return open_if(p, s, end);
		if (!strcmp(keyword, "elif"))
			return next_branch(p, s, end, 1);
		if (!strcmp(keyword, "else"))
			return next_branch(p, s, end, 0);
		if (!strcmp(keyword, "endif"))
			return close_if(p, s, end);
		if (!strcmp(keyword, "elseif") || !strcmp(keyword, "elsif"))
			return error(p, "'%s' is not a keyword; write 'elif'",
				     keyword);
	}
	err = resolve(p, &node);
	if (err)
		return err;

	q = skip(s, end);
	if (q < end && *q == '{') {
		if (!tail(q + 1, end))
			return error(p, "only a comment can follow '{'");
		return open_block(p, node);
	}
	for (;;) {
		q = skip(s, end);
		if (q == end || (*q == '#' && q > s))
			break;
		if (q == s)
			return error(p, "unexpected %s after the name; a "
				     "space, a tab or '{' follows a name",
				     show(*s, tmp));
		s = q;
		err = word(p, &s, end);
		if (err)
			return err;
	}
	if (p->nr_pieces)
		return add_line(p, node, p->lineno, 0, p->pieces, p->nr_pieces);
	/* No words: the line is added when its text lines end. */
	p->pending = node;
	p->pending_lineno = p->lineno;
	p->has_text = 0;
	bazo_sbuf_setlen(&p->text, 0);
	return 0;
}

/* The end of the file: every block and every `if` must be closed. */
static int finish(struct parser *p)
{
	struct frame *f;
	int err;

	err = flush(p);
	if (err || !p->nr_frames)
		return err;
	f = &p->frames[p->nr_frames - 1];
	p->lineno = f->lineno;
	return error(p, f->stmt ? "'if' without 'endif'" : "'{' without '}'");
}

int arbo_parse(struct arbo *t, const char *file, const char *buf,
	       size_t len, struct bazo_sbuf *msg)
{
	struct arbo_mark mark;
	const char *s = buf;
	const char *nl;
	struct parser p;
	size_t used;
	size_t n;
	int err;

	err = arbo_start(t, &mark);
	if (err)
		return err;
	memset(&p, 0, sizeof(p));
	bazo_sbuf_init(&p.text);
	p.t = t;
	p.msg = msg;
	p.block = t->root;

	err = arbo_add_file(t, file, &p.file);
	/* A UTF-8 byte order mark at the start is skipped. */
	if (!err && len >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3)) {
		s += 3;
		len -= 3;
	}
	/* len is the number of bytes that are left at s. */
	while (!err && len) {
		nl = memchr(s, '\n', len);
		n = nl ? (size_t)(nl - s) : len;
		used = nl ? n + 1 : n;
		/* A CR before the LF is part of the line end. */
		if (nl && n && s[n - 1] == '\r')
			n--;
		p.lineno++;
		err = parse_line(&p, s, n);
		s += used;
		len -= used;
	}
	if (!err)
		err = finish(&p);
	if (err)
		arbo_undo(t, &mark);

	free(p.frames);
	free(p.buf);
	free(p.pieces);
	free(p.nodes);
	bazo_sbuf_release(&p.text);
	return err;
}
