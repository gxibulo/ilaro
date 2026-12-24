#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/alloc/alloc.h"
#include "bazo/compiler/compiler.h"
#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"

#define NONE ((size_t)-1)

/* A node of an expression, before the expression gets its memory. */
struct enode {
	enum arbo_op op;
	int lone;
	size_t piece;		/* an operand: its first piece */
	size_t nr_pieces;
	size_t first;		/* an operator: its first operand, or NONE */
	size_t next;		/* the next operand of the same operator */
};

struct parser;

/* What the parsers of one call share. */
struct call {
	const char *const *dirs;	/* where `include` searches */
	struct bazo_sbuf *msg;
	struct parser *top;		/* of the file that is read now */
	/* The ids of the files around the next line. Empty before an `include`. */
	struct bazo_svec ids;
};

struct parser {
	struct call *call;
	struct parser *up;		/* of the file with the `include` */
	struct bazo_sbuf input;		/* the text of an `include` */
	const char *s;			/* the text that is left */
	size_t left;			/* number of bytes at s */
	const struct arbo_item *file;	/* the file of the text */
	int whole;			/* the text is the whole file */
	size_t lineno;
	struct bazo_sbuf *msg;

	struct arbo_item *base;		/* gets the items of the text */
	struct arbo_item *before;	/* the item of base after them */
	size_t added;			/* number of items that base got */
	struct arbo_item *cur;		/* holds the next line */
	size_t depth;			/* number of `if`s around cur */
	/* The lines that opened the blocks and `if`s from base to cur. */
	size_t *opened;
	size_t nr_opened;
	size_t alloc_opened;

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
	char *expr;			/* the expression, as arbo writes it */
	size_t expr_len;
	size_t alloc_expr;

	/* A value line without words. Text lines can follow it. */
	struct arbo_item *pending;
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

/* A character of a name level. */
static int is_plain(char c)
{
	return is_alnum(c) || c == '_';
}

/* Is the word a keyword, or reserved as one? */
static int is_keyword(const char *word)
{
	static const char *const words[] = {
		"if", "elif", "else", "endif", "include", "elseif", "elsif"
	};
	size_t i;

	for (i = 0; i < sizeof(words) / sizeof(words[0]); i++)
		if (!strcmp(word, words[i]))
			return 1;
	return 0;
}

static const char *skip(const char *s, const char *end)
{
	while (s < end && is_space(*s))
		s++;
	return s;
}

/* Does a lookup start at s? Only `${` starts one: another `$` is text. */
static int is_lookup(const char *s, const char *end)
{
	return end - s >= 2 && s[0] == '$' && s[1] == '{';
}

/* The text for a byte in a message. buf has 12 bytes. */
static const char *show(char c, char *buf)
{
	static const char hex[] = "0123456789abcdef";
	unsigned char u = (unsigned char)c;

	if (c == ' ')
		return "space";
	if (c == '\t')
		return "tab";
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

/*
 * Check that the line ends after `what`: s points after it. Only spaces
 * and tabs can follow, also no comment.
 */
static int line_ends(struct parser *p, const char *s, const char *end,
		     const char *what)
{
	s = skip(s, end);
	if (s == end)
		return 0;
	if (*s == '#')
		return error(p, "a comment cannot follow %s; write it on a "
			     "line of its own", what);
	return error(p, "nothing can follow %s", what);
}

/* Make room for the parts of a line of n bytes, and drop the old parts. */
static int reserve(struct parser *p, size_t n)
{
	int err;

	if (n > SIZE_MAX / 3 - 1)
		return ARBO_ENOMEM;
	/*
	 * Each piece and each node has at least one byte of the line, and a
	 * piece has a 0 byte. An operator of an expression is written with a
	 * space on each side.
	 */
	if ((err = BAZO_ALLOC_GROW(p->buf, 2 * n + 2, p->alloc_buf)) ||
	    (err = BAZO_ALLOC_GROW(p->pieces, n + 1, p->alloc_pieces)) ||
	    (err = BAZO_ALLOC_GROW(p->nodes, n + 1, p->alloc_nodes)) ||
	    (err = BAZO_ALLOC_GROW(p->expr, 3 * n + 1, p->alloc_expr)))
		return err;
	p->len = 0;
	p->nr_pieces = 0;
	p->nr_nodes = 0;
	p->expr_len = 0;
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

/* Add bytes to the expression, as it is written to a file. */
static void add_expr(struct parser *p, const char *s, size_t n)
{
	if (n >= p->alloc_expr - p->expr_len)
		BAZO_BUG("no room for %" PRIuMAX " bytes", (uintmax_t)n);
	memcpy(p->expr + p->expr_len, s, n);
	p->expr_len += n;
}

/*
 * Parse `\` and the character after it, in quotes. *sp points to the `\`
 * and moves after the character, and *c gets the byte that the two stand
 * for.
 */
static int escape(struct parser *p, const char **sp, const char *end, char *c)
{
	const char *s = *sp + 1;

	if (s == end)
		return error(p, "'\\' at the end of the line");
	if (*s == 'n')
		*c = '\n';
	else if (*s == 'r')
		*c = '\r';
	else if (*s == 't')
		*c = '\t';
	else if (is_alnum(*s))
		return error(p, "'\\%c' is not an escape; '\\' stands before "
			     "'n', 'r' or 't', or before a character that is "
			     "not a letter or a digit", *s);
	else
		*c = *s;
	*sp = s + 1;
	return 0;
}

/*
 * Parse `${name}` and add it to the word whose first piece has the number
 * `first`. *sp points to the `${` and moves after the `}`.
 */
static int lookup(struct parser *p, size_t first, const char **sp,
		  const char *end)
{
	const char *s = *sp + 2;
	const char *name = s;
	const char *level;
	char tmp[12];

	/* A `.`, or one or more `^`, can stand before the name. */
	if (s < end && *s == '.')
		s++;
	else
		while (s < end && *s == '^')
			s++;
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
				     "only letters, digits, '_' and '.'",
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
		while (q < end && *q != '"' && *q != '\\' && !is_lookup(q, end))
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
 * moves to the space or the tab after it, or to the end of the line. Only
 * `"` and `${` are special in a word: every other character is text.
 */
static int word(struct parser *p, const char **sp, const char *end)
{
	size_t first = p->nr_pieces;
	const char *s = *sp;
	const char *q;
	int quotes = 0;
	int err = 0;

	while (!err && s < end && !is_space(*s)) {
		if (*s == '"') {
			quotes = 1;
			err = quoted(p, first, &s, end);
		} else if (is_lookup(s, end)) {
			err = lookup(p, first, &s, end);
		} else {
			/* Text, up to the next special character. */
			for (q = s + 1; q < end && !is_space(*q) && *q != '"' &&
					!is_lookup(q, end); q++)
				;
			add_text(p, first, s, (size_t)(q - s));
			s = q;
		}
	}
	if (err)
		return err;
	if (p->nr_pieces == first)
		add_text(p, first, "", 0);	/* the word is `""` */
	else if (p->nr_pieces == first + 1 && !quotes &&
		 (p->pieces[first].flags & ARBO_PIECE_LOOKUP))
		p->pieces[first].flags |= ARBO_PIECE_LONE;
	if (quotes)
		p->pieces[first].flags |= ARBO_PIECE_QUOTED;
	*sp = s;
	return 0;
}

/*
 * Parse a name: levels with dots between them. Each level becomes a
 * piece. *sp moves after the name.
 */
static int parse_name(struct parser *p, const char **sp, const char *end)
{
	const char *s = *sp;
	const char *q;
	char tmp[12];

	for (;;) {
		new_piece(p, 0);
		q = s;
		while (q < end && is_plain(*q))
			q++;
		if (q == s && p->nr_pieces > 1)
			return error(p, "'.' without a name level after it");
		if (q == s && s == end)
			return error(p, "empty name");
		if (q == s)
			return error(p, "unexpected %s at the start of the "
				     "line", show(*s, tmp));
		add_bytes(p, s, (size_t)(q - s));
		if (q == end || *q != '.')
			break;
		s = q + 1;
	}
	*sp = q;
	return 0;
}

/* The item in cur that the next item goes after, or NULL. */
static struct arbo_item *place(const struct parser *p)
{
	if (p->cur == p->base && p->before)
		return arbo_prev(p->before);
	return arbo_last(p->cur);
}

/* The item in cur that the next item goes before, or NULL. */
static struct arbo_item *next_item(const struct parser *p)
{
	return p->cur == p->base ? p->before : NULL;
}

/* The line has added an item to cur: count it, and give it the number. */
static void count_item(struct parser *p, struct arbo_item *it)
{
	/* The lines of a part of a file have no numbers. */
	if (p->whole)
		it->lineno = p->lineno;
	if (p->cur == p->base)
		p->added++;
}

/* Add an item at the place where the parser is now. */
static int add_item(struct parser *p, enum arbo_kind kind,
		    const struct arbo_piece *levels, size_t nr,
		    struct arbo_item **out)
{
	int err;

	err = arbo_item_add(p->cur, next_item(p), kind, levels, nr, out);
	if (!err)
		count_item(p, *out);
	return err;
}

/* Give the value line without words its text lines, or no words. */
static int flush(struct parser *p)
{
	struct arbo_item *it = p->pending;
	struct arbo_piece piece;

	if (!it)
		return 0;
	p->pending = NULL;
	if (!p->has_text)
		return arbo_item_set_pieces(it, NULL, 0);
	/* The text lines are one word. */
	piece.s = p->text.buf;
	piece.len = p->text.len;
	piece.flags = ARBO_PIECE_WORD;
	it->is_text = 1;
	return arbo_item_set_pieces(it, &piece, 1);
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

/* An empty line. A row of empty lines is one item. */
static int blank_line(struct parser *p)
{
	const struct arbo_item *prev = place(p);
	struct arbo_item *it;

	if (prev && prev->kind == ARBO_BLANK)
		return 0;
	return add_item(p, ARBO_BLANK, NULL, 0, &it);
}

/*
 * A comment line: s points to the `#`. One space after the `#` is not a
 * part of the text.
 */
static int comment_line(struct parser *p, const char *s, const char *end)
{
	struct arbo_item *it;
	int tight;
	int err;

	err = add_item(p, ARBO_COMMENT, NULL, 0, &it);
	if (err)
		return err;
	s++;
	tight = s < end && *s != ' ';
	if (!tight && s < end)
		s++;
	return arbo_item_set_comment(it, s, (size_t)(end - s), tight);
}

/* Remember the line that opens a block or an `if`. */
static int push(struct parser *p)
{
	int err;

	err = BAZO_ALLOC_GROW(p->opened, p->nr_opened + 1, p->alloc_opened);
	if (err)
		return err;
	p->opened[p->nr_opened++] = p->lineno;
	return 0;
}

/* A block line `name {`: the levels of the name are the pieces. */
static int open_block(struct parser *p)
{
	struct arbo_item *it;
	int err;

	if ((err = push(p)) ||
	    (err = add_item(p, ARBO_BLOCK, p->pieces, p->nr_pieces, &it)))
		return err;
	p->cur = it;
	return 0;
}

/* A `}` line: s points after the `}`. */
static int close_block(struct parser *p, const char *s, const char *end)
{
	struct arbo_item *it;
	int err;

	err = line_ends(p, s, end, "'}'");
	if (err)
		return err;
	for (it = p->cur; it != p->base && it->kind != ARBO_BLOCK;
	     it = it->parent)
		;
	if (it == p->base)
		return error(p, "'}' without a block");
	if (it != p->cur)
		return error(p, "'}' before the 'endif' of the 'if' of line %"
			     PRIuMAX, (uintmax_t)p->opened[p->nr_opened - 1]);
	p->cur = it->parent;
	p->nr_opened--;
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
		add_expr(p, "(", 1);
		s = skip(s + 1, end);
		err = chain(p, &s, end, depth + 1, ARBO_OP_OR, out);
		if (err)
			return err;
		s = skip(s, end);
		if (s == end || *s != ')')
			return error(p, "'(' without ')'");
		add_expr(p, ")", 1);
		*sp = s + 1;
		return 0;
	}

	if (is_lookup(s, end)) {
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
	/* An operand is written as it is in the line. */
	add_expr(p, *sp, (size_t)(s - *sp));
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
		add_expr(p, "!", 1);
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
		s = skip(s, end);
		add_expr(p, " ", 1);
		add_expr(p, s, n);
		add_expr(p, " ", 1);
		s = skip(s + n, end);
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
		add_expr(p, op == ARBO_OP_OR ? " || " : " && ", 4);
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
 * Parse an expression. *sp points to its start and moves after it. *root
 * gets the number of its top node.
 */
static int expression(struct parser *p, const char **sp, const char *end,
		      size_t *root)
{
	p->len = 0;
	p->nr_pieces = 0;
	p->nr_nodes = 0;
	p->expr_len = 0;
	*sp = skip(*sp, end);
	return chain(p, sp, end, 0, ARBO_OP_OR, root);
}

/*
 * Parse the expression of an `if` or `elif` line: s points after the
 * keyword. The expression runs to the end of the line. *root gets the
 * number of its top node.
 */
static int condition(struct parser *p, const char *s, const char *end,
		     size_t *root)
{
	char tmp[12];
	int err;

	err = expression(p, &s, end, root);
	if (err)
		return err;
	s = skip(s, end);
	if (s == end)
		return 0;
	if (*s == '=')
		return error(p, "'=' is not an operator; write '==' for "
			     "numbers, or 'eq' for text");
	if (*s == ')')
		return error(p, "')' without '('");
	if (*s == '#')
		return line_ends(p, s, end, "a condition");
	return error(p, "unexpected %s in the condition", show(*s, tmp));
}

/*
 * Give the expression that was parsed last its own memory: one block for
 * the nodes, the pieces, their text and the expression as it is written.
 */
static int make_cond(struct parser *p, size_t root, struct arbo_cond *out)
{
	struct arbo_piece *pieces;
	struct arbo_expr *nodes;
	const struct enode *n;
	size_t len = p->len + 1;	/* with the 0 byte of the last piece */
	size_t nr = p->nr_nodes > p->nr_pieces ? p->nr_nodes : p->nr_pieces;
	char *text;
	size_t i;

	if (p->expr_len >= SIZE_MAX - len ||
	    nr > (SIZE_MAX - len - p->expr_len - 1) /
		 (sizeof(*nodes) + sizeof(*pieces)))
		return ARBO_ENOMEM;
	nodes = bazo_malloc(p->nr_nodes * sizeof(*nodes) +
			    p->nr_pieces * sizeof(*pieces) + len +
			    p->expr_len + 1);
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
		nodes[i].first = n->first == NONE ? NULL : &nodes[n->first];
		nodes[i].next = n->next == NONE ? NULL : &nodes[n->next];
	}
	memcpy(text + len, p->expr, p->expr_len);
	text[len + p->expr_len] = '\0';
	out->mem = nodes;
	out->root = &nodes[root];
	out->text = text + len;
	return 0;
}

/*
 * Add a branch to an `if`, with the expression that was parsed last. root
 * is the number of its top node, or NONE for `else`.
 */
static int add_branch(struct parser *p, struct arbo_item *stmt, size_t root)
{
	struct arbo_cond cond = { NULL, NULL, NULL };
	struct arbo_item *it;
	int err;

	if (root != NONE && (err = make_cond(p, root, &cond)))
		return err;
	err = arbo_item_add(stmt, NULL, ARBO_BRANCH, NULL, 0, &it);
	if (err) {
		free(cond.mem);
		return err;
	}
	arbo_item_set_cond(it, &cond);
	if (p->whole)
		it->lineno = p->lineno;
	p->cur = it;
	return 0;
}

/* An `if` line: s points after the keyword. */
static int open_if(struct parser *p, const char *s, const char *end)
{
	struct arbo_item *stmt;
	size_t root;
	int err;

	if (p->depth >= ARBO_MAX_DEPTH)
		return error(p, "more than %d 'if' statements inside each "
			     "other", ARBO_MAX_DEPTH);
	if ((err = condition(p, s, end, &root)) ||
	    (err = push(p)) ||
	    (err = add_item(p, ARBO_IF, NULL, 0, &stmt)))
		return err;
	p->depth++;
	return add_branch(p, stmt, root);
}

/*
 * Find the open `if` of an `elif`, `else` or `endif` line. The line and
 * its `if` are in the same block.
 */
static int find_if(struct parser *p, const char *keyword,
		   struct arbo_item **out)
{
	struct arbo_item *it;

	for (it = p->cur; it != p->base && it->kind != ARBO_BRANCH;
	     it = it->parent)
		;
	if (it == p->base)
		return error(p, "'%s' without 'if'", keyword);
	if (it != p->cur)
		return error(p, "'%s' before the '}' of the block of line %"
			     PRIuMAX, keyword,
			     (uintmax_t)p->opened[p->nr_opened - 1]);
	*out = it->parent;
	return 0;
}

/* An `elif` or `else` line: s points after the keyword. */
static int next_branch(struct parser *p, const char *s, const char *end,
		       int is_elif)
{
	const char *keyword = is_elif ? "elif" : "else";
	struct arbo_item *stmt = NULL;
	size_t root = NONE;
	const char *q;
	int err;

	err = find_if(p, keyword, &stmt);
	if (err)
		return err;
	if (!arbo_last(stmt)->expr)
		return error(p, "'%s' after 'else'", keyword);
	if (is_elif) {
		err = condition(p, s, end, &root);
	} else {
		q = skip(s, end);
		if (end - q >= 2 && q[0] == 'i' && q[1] == 'f' &&
		    (end - q == 2 || !is_plain(q[2])))
			return error(p, "'else if' is not a keyword; write "
				     "'elif'");
		err = line_ends(p, s, end, "'else'");
	}
	if (err)
		return err;
	return add_branch(p, stmt, root);
}

/* An `endif` line: s points after the keyword. */
static int close_if(struct parser *p, const char *s, const char *end)
{
	struct arbo_item *stmt = NULL;
	int err;

	if ((err = line_ends(p, s, end, "'endif'")) ||
	    (err = find_if(p, "endif", &stmt)))
		return err;
	p->cur = stmt->parent;
	p->nr_opened--;
	p->depth--;
	return 0;
}

/*
 * A value line: the levels of its name are the pieces, and s points after
 * the name. The rest of the line is the words.
 */
static int value_line(struct parser *p, const char *s, const char *end)
{
	struct arbo_item *it;
	const char *q;
	char tmp[12];
	int err;

	err = add_item(p, ARBO_VALUE, p->pieces, p->nr_pieces, &it);
	if (err)
		return err;
	/* The item has its name. The room is for the words now. */
	p->len = 0;
	p->nr_pieces = 0;
	for (;;) {
		q = skip(s, end);
		if (q == end)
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
		return arbo_item_set_pieces(it, p->pieces, p->nr_pieces);
	/* No words: text lines can follow. */
	p->pending = it;
	p->has_text = 0;
	bazo_sbuf_setlen(&p->text, 0);
	return 0;
}

/* Parse the path of an `include` line: s points after the keyword. */
static int include_path(struct parser *p, const char *s, const char *end)
{
	char tmp[12];
	int err;

	if (s < end && !is_space(*s))
		return error(p, "unexpected %s after 'include'",
			     show(*s, tmp));
	s = skip(s, end);
	/* The keyword is a piece now. The path takes its room. */
	p->len = 0;
	p->nr_pieces = 0;
	err = word(p, &s, end);
	if (err)
		return err;
	/* The files are read before the first lookup is possible. */
	if (p->nr_pieces > 1 || (p->pieces->flags & ARBO_PIECE_LOOKUP))
		return error(p, "the path of 'include' cannot have '${}'");
	if (!p->pieces->len)
		return error(p, "'include' without a path");
	return line_ends(p, s, end, "the path of 'include'");
}

/* Get the ids of the files around the text of the call. */
static int get_ids(struct call *c)
{
	const struct arbo_item *file = c->top->file;
	struct bazo_sbuf id = BAZO_SBUF_INIT;
	int err = 0;

	for (; !err && file; file = file->parent ? file->parent->file : NULL) {
		bazo_sbuf_setlen(&id, 0);
		err = bazo_file_id(file->name, &id);
		if (!err)
			err = bazo_svec_push(&c->ids, id.buf);
		/* A text from memory can have a name that no file has. */
		else if (err != ARBO_ENOMEM)
			err = 0;
	}
	bazo_sbuf_release(&id);
	return err;
}

/* Is the next line in the file, also through other files? */
static int is_inside(const struct call *c, const char *id)
{
	size_t i;

	for (i = 0; i < c->ids.nr; i++)
		if (!strcmp(c->ids.v[i], id))
			return 1;
	return 0;
}

static void parser_init(struct parser *p)
{
	memset(p, 0, sizeof(*p));
	bazo_sbuf_init(&p->input);
	bazo_sbuf_init(&p->text);
}

static void parser_release(struct parser *p)
{
	bazo_sbuf_release(&p->input);
	free(p->opened);
	free(p->buf);
	free(p->pieces);
	free(p->nodes);
	free(p->expr);
	bazo_sbuf_release(&p->text);
}

/*
 * Start a text: the next line is its first one. Its items go to `parent`,
 * before the item `before` or at the end. With `whole`, the text is all of
 * the file `parent`, and each item gets the number of its line.
 */
static void enter(struct call *c, struct parser *p, struct arbo_item *parent,
		  struct arbo_item *before, const char *buf, size_t len,
		  int whole)
{
	const struct arbo_item *it;

	/* A UTF-8 byte order mark at the start is skipped. */
	if (len >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3)) {
		buf += 3;
		len -= 3;
	}
	p->s = buf;
	p->left = len;
	p->file = parent->file;
	p->whole = whole;
	p->msg = c->msg;
	p->base = parent;
	p->before = before;
	p->cur = parent;
	for (it = parent; it; it = it->parent)
		if (it->kind == ARBO_BRANCH)
			p->depth++;
	p->call = c;
	p->up = c->top;
	c->top = p;
}

/* End an included file: the next line is the one after its `include`. */
static void leave(struct call *c)
{
	struct parser *p = c->top;

	c->top = p->up;
	bazo_svec_pop(&c->ids);
	/* Only an item of a whole file keeps its number. */
	if (!p->up->whole)
		p->base->parent->lineno = 0;
	parser_release(p);
	free(p);
}

/* Read an included file and start it. Its items go to `file`. */
static int include_file(struct parser *p, struct arbo_item *file,
			const char *id)
{
	struct parser *q = bazo_malloc(sizeof(*q));
	int err;

	if (!q)
		return ARBO_ENOMEM;
	parser_init(q);
	err = bazo_read_file(file->name, &q->input);
	if (!err)
		err = bazo_svec_push(&p->call->ids, id);
	if (err) {
		parser_release(q);
		free(q);
		return err;
	}
	/* A message needs the number, also when the item gets none. */
	file->parent->lineno = p->lineno;
	enter(p->call, q, file, NULL, q->input.buf, q->input.len, 1);
	return 0;
}

/*
 * An `include` line: s points after the keyword. The line holds the file
 * that it names, and the file holds its lines. A file is not included in
 * itself: then the line holds nothing.
 */
static int include_line(struct parser *p, const char *s, const char *end)
{
	struct bazo_sbuf name = BAZO_SBUF_INIT;
	struct bazo_sbuf id = BAZO_SBUF_INIT;
	struct call *c = p->call;
	struct arbo_item *it;
	int inside = 0;
	int err;

	err = include_path(p, s, end);
	if (!err && !c->ids.nr)
		err = get_ids(c);
	if (err)
		return err;
	err = arbo_include_find(p->file, p->pieces->s, c->dirs, &name, &id);
	if (!err) {
		inside = is_inside(c, id.buf);
		if (!inside)
			err = arbo_include_shorten(&name, id.buf);
	}
	if (!err)
		err = arbo_include_add(p->cur, next_item(p), p->pieces,
				       inside ? NULL : name.buf, &it);
	if (!err)
		count_item(p, it);
	if (!err && !inside)
		err = include_file(p, arbo_first(it), id.buf);
	if (err && err != ARBO_ENOMEM)
		err = error(p, "cannot read '%s': %s", p->pieces->s,
			    arbo_strerror(err));
	bazo_sbuf_release(&name);
	bazo_sbuf_release(&id);
	return err;
}

/* Parse one line of len bytes, without its line end. */
static int parse_line(struct parser *p, const char *s, size_t len)
{
	const char *end = s + len;
	const char *keyword;
	const char *q;
	int err;

	if (memchr(s, '\0', len))
		return error(p, "NUL byte");
	s = skip(s, end);
	if (s < end && *s == '|')
		return text_line(p, s + 1, end);
	/* Every other line ends the text of a value line. */
	err = flush(p);
	if (err)
		return err;
	if (s == end)
		return blank_line(p);
	if (*s == '#')
		return comment_line(p, s, end);
	if (*s == '}')
		return close_block(p, s + 1, end);

	if ((err = reserve(p, (size_t)(end - s))) ||
	    (err = parse_name(p, &s, end)))
		return err;
	/* A name of one level can be a keyword. */
	if (p->nr_pieces == 1) {
		keyword = p->pieces[0].s;
		if (!strcmp(keyword, "if"))
			return open_if(p, s, end);
		if (!strcmp(keyword, "elif"))
			return next_branch(p, s, end, 1);
		if (!strcmp(keyword, "else"))
			return next_branch(p, s, end, 0);
		if (!strcmp(keyword, "endif"))
			return close_if(p, s, end);
		if (!strcmp(keyword, "include"))
			return include_line(p, s, end);
		if (!strcmp(keyword, "elseif") || !strcmp(keyword, "elsif"))
			return error(p, "'%s' is not a keyword; write 'elif'",
				     keyword);
	}
	q = skip(s, end);
	if (q < end && *q == '{') {
		/* `name {` alone is a block. */
		if (skip(q + 1, end) == end)
			return open_block(p);
		/* Right after a name, `{` cannot start a word. */
		if (q == s)
			return line_ends(p, q + 1, end, "'{'");
	}
	return value_line(p, s, end);
}

/* The end of the text: every block and every `if` must be closed. */
static int finish(struct parser *p)
{
	int err;

	err = flush(p);
	if (err || !p->nr_opened)
		return err;
	p->lineno = p->opened[p->nr_opened - 1];
	return error(p, p->cur->kind == ARBO_BLOCK ? "'{' without '}'" :
						     "'if' without 'endif'");
}

/* Parse the next line of the text. */
static int next_line(struct parser *p)
{
	const char *s = p->s;
	const char *nl = memchr(s, '\n', p->left);
	size_t n = nl ? (size_t)(nl - s) : p->left;
	size_t used = nl ? n + 1 : n;

	/* A CR before the LF is part of the line end. */
	if (nl && n && s[n - 1] == '\r')
		n--;
	p->s += used;
	p->left -= used;
	p->lineno++;
	return parse_line(p, s, n);
}

/*
 * Parse a text and the files that it includes. The arguments are the ones
 * of enter().
 */
static int parse_text(struct arbo_item *parent, struct arbo_item *before,
		      const char *buf, size_t len, int whole,
		      const char *const *dirs, struct bazo_sbuf *msg)
{
	struct call c = { dirs, msg, NULL, BAZO_SVEC_INIT };
	struct parser first;
	struct parser *p;
	int err = 0;

	parser_init(&first);
	enter(&c, &first, parent, before, buf, len, whole);
	while (!err) {
		p = c.top;
		if (p->left) {
			/* After an `include`, its file is on top. */
			err = next_line(p);
			continue;
		}
		err = finish(p);
		if (err || p == &first)
			break;
		leave(&c);
	}
	while (c.top != &first)
		leave(&c);
	if (err) {
		/* Remove the new items of the parent, the last one first. */
		while (first.added--)
			arbo_item_remove(before ? arbo_prev(before) :
					 arbo_last(parent));
	}
	parser_release(&first);
	bazo_svec_release(&c.ids);
	return err;
}

int arbo_parse(struct arbo *t, const char *name, const char *buf,
	       size_t len, const char *const *dirs, struct bazo_sbuf *msg)
{
	struct arbo_item *file;
	int err;

	err = arbo_file_add(t, name, &file);
	if (err)
		return err;
	err = parse_text(file, NULL, buf, len, 1, dirs, msg);
	if (err)
		arbo_file_remove(t, file);
	return err;
}

int arbo_parse_items(struct arbo_item *parent, struct arbo_item *before,
		     const char *buf, size_t len, const char *const *dirs,
		     struct bazo_sbuf *msg)
{
	if (!arbo_place_ok(parent, before))
		return ARBO_EINVAL;
	return parse_text(parent, before, buf, len, 0, dirs, msg);
}

int arbo_scan_name(const char *name, struct arbo_name *out)
{
	const char *end = name + strlen(name);
	const char *s = name;
	struct parser p;
	int err;

	parser_init(&p);
	err = reserve(&p, (size_t)(end - s));
	if (!err)
		err = parse_name(&p, &s, end);
	if (!err && s != end)
		err = ARBO_EDATA;
	/* A line with only a keyword as its name is not a value line. */
	if (!err && p.nr_pieces == 1 && is_keyword(p.pieces[0].s))
		err = ARBO_EDATA;
	if (!err) {
		/* The caller gets the memory of the levels. */
		out->levels = p.pieces;
		out->nr = p.nr_pieces;
		out->buf = p.buf;
		p.pieces = NULL;
		p.buf = NULL;
	}
	parser_release(&p);
	return err == ARBO_EDATA ? ARBO_EINVAL : err;
}

void arbo_name_release(struct arbo_name *name)
{
	free(name->levels);
	free(name->buf);
	name->levels = NULL;
	name->nr = 0;
	name->buf = NULL;
}

int arbo_scan_expr(const char *expr, struct arbo_cond *out)
{
	const char *end = expr + strlen(expr);
	const char *s = expr;
	struct parser p;
	size_t root;
	int err;

	/* An expression is one line: it is written to a file as it is. */
	if (strchr(expr, '\n'))
		return ARBO_EINVAL;
	parser_init(&p);
	err = reserve(&p, (size_t)(end - s));
	if (!err)
		err = expression(&p, &s, end, &root);
	/* Nothing follows the expression. */
	if (!err && skip(s, end) != end)
		err = ARBO_EDATA;
	if (!err)
		err = make_cond(&p, root, out);
	parser_release(&p);
	return err == ARBO_EDATA ? ARBO_EINVAL : err;
}
