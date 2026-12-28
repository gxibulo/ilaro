#include <stddef.h>
#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/list/list.h"
#include "bazo/sbuf/sbuf.h"

/* Write one tab for each block and each branch around a line. */
static int put_indent(struct bazo_sbuf *sb, size_t depth)
{
	int err = 0;

	while (!err && depth--)
		err = bazo_sbuf_addch(sb, '\t');
	return err;
}

/* Write a comment line: `#`, and the text after one space. */
static int put_comment(struct bazo_sbuf *sb, const struct arbo_item *it)
{
	int err = bazo_sbuf_addch(sb, '#');

	if (!err && *it->comment && !(it->flags & ARBO_ITEM_TIGHT))
		err = bazo_sbuf_addch(sb, ' ');
	if (!err)
		err = bazo_sbuf_addstr(sb, it->comment);
	if (!err)
		err = bazo_sbuf_addch(sb, '\n');
	return err;
}

/*
 * How is a byte written in quotes? Return the character that is written
 * after `\`, or 0 for a byte that is written as it is. `"` and `\` give
 * themselves, and so does `$` when the next byte is `{`. A newline gives
 * `n`, a carriage return `r` and a tab `t`.
 */
static char escape(char c, char next)
{
	switch (c) {
	case '"':
	case '\\':
		return c;
	case '$':
		/* Only `${` starts a lookup. */
		return next == '{' ? c : 0;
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
 * Write text as it is written between quotes. The text has a 0 byte after
 * its len bytes.
 */
static int put_quoted(struct bazo_sbuf *sb, const char *s, size_t len)
{
	size_t start = 0;
	size_t i;
	char c;
	int err = 0;

	for (i = 0; !err && i < len; i++) {
		c = escape(s[i], s[i + 1]);
		if (!c)
			continue;
		if ((err = bazo_sbuf_add(sb, s + start, i - start)) ||
		    (err = bazo_sbuf_addch(sb, '\\')) ||
		    (err = bazo_sbuf_addch(sb, c)))
			break;
		start = i + 1;
	}
	if (!err)
		err = bazo_sbuf_add(sb, s + start, len - start);
	return err;
}

int arbo_quote(const char *text, struct bazo_sbuf *sb)
{
	size_t len = sb->len;
	int err;

	if ((err = bazo_sbuf_addch(sb, '"')) ||
	    (err = put_quoted(sb, text, strlen(text))) ||
	    (err = bazo_sbuf_addch(sb, '"')))
		bazo_sbuf_setlen(sb, len);
	return err;
}

int arbo_get_words(const struct arbo_line *line, struct bazo_svec *words)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_piece *pc = line->pieces;
	size_t nr = words->nr;
	size_t i;
	int err = 0;

	for (i = 0; !err && i < line->nr_pieces; i++) {
		if (pc[i].flags & ARBO_PIECE_LOOKUP)
			err = bazo_sbuf_addf(&sb, "${%s}", pc[i].s);
		else
			err = put_quoted(&sb, pc[i].s, pc[i].len);
		if (err || (i + 1 < line->nr_pieces &&
			    !(pc[i + 1].flags & ARBO_PIECE_WORD)))
			continue;
		/* The end of a word. */
		err = bazo_svec_push(words, sb.buf ? sb.buf : "");
		bazo_sbuf_setlen(&sb, 0);
	}
	bazo_sbuf_release(&sb);
	while (err && words->nr > nr)
		bazo_svec_pop(words);
	return err;
}

/*
 * Can the text be a part of a word without quotes? Quotes are needed for
 * a space, a tab, a line end, `"` and `${`. The text has a 0 byte after
 * its len bytes.
 */
static int is_bare(const char *s, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++) {
		switch (s[i]) {
		case ' ':
		case '\t':
		case '\n':
		case '\r':
		case '"':
			return 0;
		case '$':
			if (s[i + 1] == '{')
				return 0;
			break;
		default:
			break;
		}
	}
	return 1;
}

/* Write a word, which has n pieces. With `quotes`, it is in quotes. */
static int put_word(struct bazo_sbuf *sb, const struct arbo_piece *pc,
		    size_t n, int quotes)
{
	size_t len = 0;
	size_t i;
	int err = 0;

	if (pc[0].flags & ARBO_PIECE_QUOTED)
		quotes = 1;
	for (i = 0; i < n; i++) {
		if (pc[i].flags & ARBO_PIECE_LOOKUP)
			continue;
		len += pc[i].len;
		if (!is_bare(pc[i].s, pc[i].len))
			quotes = 1;
	}
	/*
	 * An empty word needs quotes. So does a word that is only one lookup,
	 * when it is one word: without quotes, it is all the words of the
	 * value.
	 */
	if (!len && n == 1 && !(pc[0].flags & ARBO_PIECE_LONE))
		quotes = 1;

	if (quotes)
		err = bazo_sbuf_addch(sb, '"');
	for (i = 0; !err && i < n; i++) {
		if (pc[i].flags & ARBO_PIECE_LOOKUP) {
			if ((err = bazo_sbuf_addstr(sb, "${")) ||
			    (err = bazo_sbuf_add(sb, pc[i].s, pc[i].len)))
				break;
			err = bazo_sbuf_addch(sb, '}');
		} else if (quotes) {
			err = put_quoted(sb, pc[i].s, pc[i].len);
		} else {
			err = bazo_sbuf_add(sb, pc[i].s, pc[i].len);
		}
	}
	if (!err && quotes)
		err = bazo_sbuf_addch(sb, '"');
	return err;
}

/*
 * Is the value written with text lines? It is when the file had text
 * lines, or when its one word has a newline. A text line cannot end with
 * a carriage return, so such a word is written in quotes.
 */
static int has_text_lines(const struct arbo_piece *pc, size_t nr, int is_text)
{
	size_t i;

	if (nr != 1 || (pc->flags & ARBO_PIECE_LOOKUP))
		return 0;
	if (!is_text && !memchr(pc->s, '\n', pc->len))
		return 0;
	for (i = 0; i < pc->len; i++)
		if (pc->s[i] == '\r' &&
		    (i + 1 == pc->len || pc->s[i + 1] == '\n'))
			return 0;
	return 1;
}

/* Write the text lines of a value. */
static int put_text(struct bazo_sbuf *sb, const struct arbo_piece *pc,
		    size_t depth)
{
	const char *s = pc->s;
	const char *end = s + pc->len;
	const char *nl;
	size_t n;
	int err;

	for (;;) {
		nl = memchr(s, '\n', (size_t)(end - s));
		n = nl ? (size_t)(nl - s) : (size_t)(end - s);
		if ((err = put_indent(sb, depth)) ||
		    (err = bazo_sbuf_addch(sb, '|')) ||
		    (n && (err = bazo_sbuf_addch(sb, ' '))) ||
		    (err = bazo_sbuf_add(sb, s, n)) ||
		    (err = bazo_sbuf_addch(sb, '\n')) || !nl)
			return err;
		s = nl + 1;
	}
}

/*
 * Write a value line, with its text lines. When its one word is `{`, the
 * word needs quotes: `name {` is the start of a block.
 */
static int put_value(struct bazo_sbuf *sb, const char *name,
		     const struct arbo_piece *pc, size_t nr, int is_text,
		     size_t depth)
{
	/* The name of a lookup has no `{`, so the piece is text. */
	int quotes = nr == 1 && pc->len == 1 && pc->s[0] == '{';
	size_t i;
	size_t n;
	int err;

	if ((err = put_indent(sb, depth)) ||
	    (err = bazo_sbuf_addstr(sb, name)))
		return err;
	if (has_text_lines(pc, nr, is_text)) {
		err = bazo_sbuf_addch(sb, '\n');
		if (!err)
			err = put_text(sb, pc, depth + 1);
		return err;
	}
	for (i = 0; i < nr; i += n) {
		/* The n pieces of one word. */
		for (n = 1; i + n < nr && !(pc[i + n].flags & ARBO_PIECE_WORD);
		     n++)
			;
		if ((err = bazo_sbuf_addch(sb, ' ')) ||
		    (err = put_word(sb, pc + i, n, quotes)))
			return err;
	}
	return bazo_sbuf_addch(sb, '\n');
}

/* Write the first line of a block. */
static int put_block(struct bazo_sbuf *sb, const char *name, size_t depth)
{
	int err;

	if ((err = put_indent(sb, depth)) ||
	    (err = bazo_sbuf_addstr(sb, name)))
		return err;
	return bazo_sbuf_addstr(sb, " {\n");
}

/*
 * Is the empty line written? A row of empty lines is one line. No empty
 * line is at the start or at the end of a file, a block or a branch.
 */
static int is_shown(const struct arbo_item *it)
{
	const struct arbo_item *x = arbo_prev(it);

	if (!x || x->kind == ARBO_BLANK)
		return 0;
	for (x = arbo_next(it); x; x = arbo_next(x))
		if (x->kind != ARBO_BLANK)
			return 1;
	return 0;
}

/* Write the first line of an item: all its lines, when it holds no items. */
static int put_open(struct bazo_sbuf *sb, const struct arbo_item *it,
		    const struct arbo_item *top, size_t depth)
{
	int err;

	switch (it->kind) {
	case ARBO_FILE:
	case ARBO_IF:
		return 0;
	case ARBO_BLANK:
		if (it != top && !is_shown(it))
			return 0;
		return bazo_sbuf_addch(sb, '\n');
	case ARBO_VALUE:
		return put_value(sb, it->name, it->pieces, it->nr_pieces,
				 it->is_text, depth);
	case ARBO_BLOCK:
		return put_block(sb, it->name, depth);
	default:
		break;
	}
	err = put_indent(sb, depth);
	if (err)
		return err;
	switch (it->kind) {
	case ARBO_COMMENT:
		return put_comment(sb, it);
	case ARBO_INCLUDE:
		if ((err = bazo_sbuf_addstr(sb, "include ")) ||
		    (err = put_word(sb, it->pieces, it->nr_pieces, 0)))
			return err;
		break;
	default:
		/* A branch. */
		err = bazo_sbuf_addstr(sb, !it->expr ? "else" :
				       arbo_prev(it) ? "elif " : "if ");
		if (!err && it->expr)
			err = bazo_sbuf_addstr(sb, it->expr);
		if (err)
			return err;
		break;
	}
	return bazo_sbuf_addch(sb, '\n');
}

/* Write the last line of a block or of an `if` statement. */
static int put_close(struct bazo_sbuf *sb, const struct arbo_item *it,
		     size_t depth)
{
	int err;

	if (it->kind != ARBO_BLOCK && it->kind != ARBO_IF)
		return 0;
	if ((err = put_indent(sb, depth)) ||
	    (err = bazo_sbuf_addstr(sb, it->kind == ARBO_BLOCK ? "}\n" :
							       "endif\n")))
		return err;
	return 0;
}

/* Are the lines in the item one tab deeper than its own lines? */
static int is_deeper(const struct arbo_item *it)
{
	return it->kind == ARBO_BLOCK || it->kind == ARBO_BRANCH;
}

int arbo_write(const struct arbo_item *item, struct bazo_sbuf *sb)
{
	const struct arbo_item *it = item;
	const struct arbo_item *x;
	size_t len = sb->len;
	size_t depth = 0;
	int down = 1;	/* the item starts here; 0: it ends here */
	int err = 0;

	if (item->kind == ARBO_BRANCH)
		return ARBO_EINVAL;
	while (!err) {
		if (down) {
			err = put_open(sb, it, item, depth);
			x = arbo_first(it);
			if (!err && x) {
				depth += (size_t)is_deeper(it);
				it = x;
				continue;
			}
		}
		if (!err)
			err = put_close(sb, it, depth);
		if (err || it == item)
			break;
		x = arbo_next(it);
		down = x != NULL;
		if (down) {
			it = x;
		} else {
			it = it->parent;
			depth -= (size_t)is_deeper(it);
		}
	}
	if (err)
		bazo_sbuf_setlen(sb, len);
	return err;
}

/* Write the lines of one node, each one with the whole path of the node. */
static int put_node(struct bazo_sbuf *sb, const struct arbo_node *node,
		    struct bazo_sbuf *path)
{
	const struct arbo_line *line;
	int err;

	bazo_sbuf_setlen(path, 0);
	err = arbo_path(node, path);
	if (err)
		return err;
	ARBO_FOR_EACH_VALUE(line, node) {
		if (line->branch)
			return ARBO_EINVAL;
		err = put_value(sb, path->buf, line->pieces, line->nr_pieces,
				line->is_text, 0);
		if (err)
			return err;
	}
	ARBO_FOR_EACH_BLOCK(line, node)
		if (line->branch)
			return ARBO_EINVAL;
	/* A block without lines. */
	if (!node->nr_blocks || node->nr_children)
		return 0;
	err = put_block(sb, path->buf, 0);
	return err ? err : bazo_sbuf_addstr(sb, "}\n");
}

int arbo_write_nodes(const struct arbo_node *top, struct bazo_sbuf *sb)
{
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	const struct arbo_node *node = top;
	const struct arbo_node *x;
	size_t len = sb->len;
	int err = 0;

	while (node && !(err = put_node(sb, node, &path))) {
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
	if (err)
		bazo_sbuf_setlen(sb, len);
	bazo_sbuf_release(&path);
	return err;
}
