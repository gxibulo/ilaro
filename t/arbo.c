#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "test.h"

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
	{ "T", { "esp32" } },
	{ "Q", { "\"q\"", "${A}", "\\" } },
	{ "a.b", { "7" } },
	{ NULL, { NULL } }
};

static int nlookups;	/* calls of lookup() */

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

/* Parse text as the file "f". */
static int parse(struct arbo *t, const char *text, struct bazo_sbuf *msg)
{
	return arbo_parse(t, "f", text, strlen(text), msg);
}

/*
 * Add the text form of a node and the nodes under it: "path=[word][word]"
 * for a value line, "path=?" for a value line with a lookup, and "path"
 * for a node without value lines and without children.
 */
static void dump(const struct arbo_node *n, struct bazo_sbuf *sb)
{
	const struct arbo_line *line;
	size_t i;
	size_t j;

	for (i = 0; i < n->nr_values; i++) {
		line = n->values[i];
		check(!arbo_path(n, sb) && !bazo_sbuf_addch(sb, '='));
		if (!line->words)
			check(!bazo_sbuf_addch(sb, '?'));
		for (j = 0; j < line->nr_words; j++)
			check(!bazo_sbuf_addf(sb, "[%s]", line->words[j]));
		check(!bazo_sbuf_addch(sb, '\n'));
	}
	if (n->parent && !n->nr_values && !n->nr_children)
		check(!arbo_path(n, sb) && !bazo_sbuf_addch(sb, '\n'));
	for (i = 0; i < n->nr_children; i++)
		dump(n->children[i], sb);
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

/* Does the text parse, and is `want` the text form of its tree? */
static int parses(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = !parse(&t, text, &msg) && said(&msg, "") && same(&t, want);
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/* Is the text a syntax error with the message `want`, and no tree? */
static int bad(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int ok;

	ok = parse(&t, text, &msg) == ARBO_EDATA && said(&msg, want) &&
	     !t.nr_lines && !t.root->nr_children;
	arbo_release(&t);
	bazo_sbuf_release(&msg);
	return ok;
}

/*
 * Parse the text and evaluate the whole tree with the values of vars. Is
 * `want` the text form of the result?
 */
static int evals(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	int ok;

	ok = !parse(&t, text, &msg) && !arbo_eval_tree(&t, &ctx, &out) &&
	     said(&msg, "") && same(&out, want);
	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
	return ok;
}

/* Does the text parse, and fail in the evaluation with the message `want`? */
static int fails(const char *text, const char *want)
{
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	int ok;

	ok = !parse(&t, text, &msg) &&
	     arbo_eval_tree(&t, &ctx, &out) == ARBO_EDATA &&
	     said(&msg, want) && !out.nr_lines && !out.root->nr_children;
	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
	return ok;
}

/*
 * Is the expression true (1) or false (0) with the values of vars? -1 is
 * an error.
 */
static int cond(const char *expr)
{
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct arbo_ctx ctx =
		ARBO_CTX_INIT(lookup, (void *)vars, NULL);
	const struct arbo_node *r;
	int res = -1;

	check(!bazo_sbuf_addf(&sb, "if %s\nr 1\nelse\nr 0\nendif\n", expr));
	if (!parse(&t, sb.buf, NULL) && !arbo_eval_tree(&t, &ctx, &out)) {
		r = arbo_find(out.root, "r");
		if (r && r->nr_values == 1 && r->values[0]->nr_words == 1)
			res = !strcmp(r->values[0]->words[0], "1");
	}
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
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, NULL);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct arbo t2;

	/* A tree without nodes needs no memory, and it has a root. */
	check(t.root == &arbo_empty && !t.root->name[0] &&
	      !t.root->parent && !t.root->nr_children && !t.nr_lines);
	check(!arbo_find(t.root, "a") && !arbo_child(t.root, "a"));
	check(!arbo_eval(t.root, &ctx, &vals) && !vals.nr);
	check(!arbo_eval_tree(&t, &ctx, &out) && same(&out, ""));
	arbo_release(&t);
	check(t.root == &arbo_empty);
	arbo_init(&t2);
	check(t2.root == &arbo_empty && !t2.nr_lines);

	/* A file without lines gives a root without children. */
	check(!arbo_parse(&t, "f", NULL, 0, NULL));
	check(!t.root->nr_children && !t.root->parent && same(&t, ""));
	check(parses("\n\n# only a comment\n \t\n", ""));
	arbo_release(&t);
	arbo_release(&out);
	arbo_values_release(&vals);
}

static void values(void)
{
	struct arbo t = ARBO_INIT;
	const struct arbo_line *line;
	const struct arbo_node *n;

	check(!parse(&t, "src a.c\tb.c  \n  name\nsrc c.c # a comment\n",
		     NULL));
	check(same(&t, "src=[a.c][b.c]\nsrc=[c.c]\nname=\n"));
	n = arbo_find(t.root, "src");
	check(n && !strcmp(n->name, "src") && n->parent == t.root);
	check(n && n->nr_values == 2 && !n->nr_blocks && !n->nr_children);
	line = n ? n->values[1] : NULL;
	check(line && !strcmp(line->file, "f") && line->lineno == 3);
	check(line && line->node == n && line->block == t.root);
	check(line && !line->is_block && !line->cond);
	check(line && line->nr_words == 1 && !line->words[1]);
	/* All lines, in the order of the file. */
	check(t.nr_lines == 3 && t.lines[0]->lineno == 1 &&
	      t.lines[1]->lineno == 2 && t.lines[2] == line);
	arbo_release(&t);

	/* Quotes, escapes and comments. */
	check(parses("x esp32 \"esp32\" \"\" \"a b\" -DNAME=\"a b\" a\"\"b\n",
		     "x=[esp32][esp32][][a b][-DNAME=a b][ab]\n"));
	check(parses("x \"a#b '{}\" a#b \\# #c\n", "x=[a#b '{}][a#b][#]\n"));
	check(parses("run sh -c \"echo \\\"\\$HOME\\\"\"\n",
		     "run=[sh][-c][echo \"$HOME\"]\n"));
	check(parses("x \\\\ \\' \"'\" \\{ \\} a\\ b \\\"\n",
		     "x=[\\]['][']" "[{][}][a b][\"]\n"));
	/* A word is text: no types, and no value of a name. */
	check(parses("v 1.10 no 010 CFLAGS |x a|b\n",
		     "v=[1.10][no][010][CFLAGS][|x][a|b]\n"));
	check(parses("x \xc5\xa1 \"\xc5\xa1\" \\\xc5\xa1\n",
		     "x=[\xc5\xa1][\xc5\xa1][\xc5\xa1]\n"));
	/* A line with a lookup has no words before an evaluation. */
	check(parses("x a ${A}\ny b\n", "x=?\ny=[b]\n"));
}

static void names(void)
{
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct arbo_node *n;
	char longname[301];

	check(!parse(&t,
		     "component.spi_flash.src a.c\n"
		     "file.\"main.c\".cflags -O2\n"
		     "\"a\\\"b\\\\c\\$d e\" 1\n"
		     "n-1_ 2\n",
		     NULL));
	check(same(&t,
		   "component.spi_flash.src=[a.c]\n"
		   "file.\"main.c\".cflags=[-O2]\n"
		   "\"a\\\"b\\\\c\\$d e\"=[1]\n"
		   "n-1_=[2]\n"));
	n = arbo_find(t.root, "component.spi_flash.src");
	check(n && !strcmp(n->name, "src") &&
	      !strcmp(n->parent->name, "spi_flash") &&
	      n->parent->parent->parent == t.root);
	check(arbo_find(arbo_find(t.root, "component"), "spi_flash.src") == n);
	check(arbo_child(n ? n->parent : NULL, "src") == n);
	/* A level with a dot is found only by arbo_child(). */
	check(!arbo_find(t.root, "file.main.c.cflags"));
	n = arbo_child(arbo_child(t.root, "file"), "main.c");
	check(n && arbo_child(n, "cflags"));
	check(arbo_child(t.root, "a\"b\\c$d e"));
	check(!arbo_find(t.root, "component.spi_flash.nope"));
	check(!arbo_find(t.root, "component..src"));
	check(!arbo_find(t.root, "") && !arbo_find(t.root, "."));
	check(!arbo_find(NULL, "a") && !arbo_child(NULL, "a"));
	/* The path of the root is empty. */
	check(!bazo_sbuf_addstr(&sb, "x:") && !arbo_path(t.root, &sb));
	check(!strcmp(sb.buf, "x:"));
	arbo_release(&t);

	/* A level of 300 bytes does not fit the buffer of arbo_find(). */
	memset(longname, 'n', 300);
	longname[300] = '\0';
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%s.b 1\na.%sx.b 2\n", longname,
			      longname));
	check(!parse(&t, sb.buf, NULL));
	bazo_sbuf_setlen(&sb, 0);
	check(!bazo_sbuf_addf(&sb, "a.%s.b", longname));
	n = arbo_find(t.root, sb.buf);
	check(n && n->nr_values == 1 && !strcmp(n->values[0]->words[0], "1"));
	check(!bazo_sbuf_addch(&sb, 'x') && !arbo_find(t.root, sb.buf));
	arbo_release(&t);
	bazo_sbuf_release(&sb);

	/* The keywords are names in other places and in quotes. */
	check(parses("ifx 1\nif.x 2\nif-1\n\"if\" 3\nx.if 4\nIF 5\n"
		     "\"elseif\" 6\nelse.b 7\n",
		     "ifx=[1]\nif=[3]\nif.x=[2]\nif-1=\nx.if=[4]\nIF=[5]\n"
		     "elseif=[6]\nelse.b=[7]\n"));
}

static void blocks(void)
{
	struct arbo t = ARBO_INIT;
	const struct arbo_node *a;
	const struct arbo_node *b;

	/* A block and a path give the same tree. */
	check(parses("component.spi_flash {\n\tsrc a.c\n}\n",
		     "component.spi_flash.src=[a.c]\n"));
	check(parses("component.spi_flash.src a.c\n",
		     "component.spi_flash.src=[a.c]\n"));
	/* Lines with the same path are the same node. */
	check(parses("a.b 1\na {\n c 2\n}\na{ #c\n}\n", "a.b=[1]\na.c=[2]\n"));
	/* The children are in the order of their first line. */
	check(parses("b.x 1\na 1\nb.y 2\nb {\n z 3\n x 4\n}\n",
		     "b.x=[1]\nb.x=[4]\nb.y=[2]\nb.z=[3]\na=[1]\n"));
	/* A block makes its node, also when the block is empty. */
	check(parses("a {\n}\nb.c {\n\t}  # end\n", "a\nb.c\n"));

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
	check(a && a->nr_blocks == 1 && a->blocks[0]->is_block &&
	      a->blocks[0]->lineno == 1 && a->blocks[0]->node == a &&
	      a->blocks[0]->block == t.root && !a->blocks[0]->nr_words);
	check(b && b->nr_blocks == 1 && b->blocks[0]->block == a);
	check(b && b->children[0]->values[0]->block == b);
	check(a && a->children[2]->values[0]->block == a);
	check(t.root->children[1]->values[0]->block == t.root);
	/* The block lines are in the lines of the tree too. */
	check(t.nr_lines == 6 && t.lines[0] == (a ? a->blocks[0] : NULL) &&
	      t.lines[2] == (b ? b->blocks[0] : NULL));
	arbo_release(&t);
}

static void text_lines(void)
{
	check(parses("help\n| Sets the tick (see\n| the docs).\nx 1\n",
		     "help=[Sets the tick (see\nthe docs).]\nx=[1]\n"));
	/* The text is kept as written. Only one space after `|` is removed. */
	check(parses("t\n\t|  two \\n \"q\" ${A} # no\n|\n|x\n",
		     "t=[ two \\n \"q\" ${A} # no\n\nx]\n"));
	/* One empty text line is one empty word. No text line is no word. */
	check(parses("t\n|\nu\n", "t=[]\nu=\n"));
	check(parses("t # c\n| a\n", "t=[a]\n"));
	check(parses("a {\n  t\n  | x\n}\n", "a.t=[x]\n"));
	/* The last line of a file can be a text line without a line end. */
	check(parses("t\n| a\n| b", "t=[a\nb]\n"));
}

static void line_ends(void)
{
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;

	check(parses("a 1\r\nb {\r\n\tc 2\r\n}\r\nt\r\n| x\r\n",
		     "a=[1]\nb.c=[2]\nt=[x]\n"));
	check(parses("\xEF\xBB\xBF" "a 1\n", "a=[1]\n"));
	check(parses("a 1", "a=[1]\n"));
	/* Only a CR before a LF is removed. */
	check(parses("a 1\r", "a=[1\r]\n"));
	check(parses("a 1\rb\n", "a=[1\rb]\n"));
	/* A NUL byte is an error, also in a comment and in a text line. */
	check(arbo_parse(&t, "f", "a 1\nb \0 2\n", 10, &msg) == ARBO_EDATA);
	check(said(&msg, "f:2: NUL byte") && !t.nr_lines &&
	      !t.root->nr_children);
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_parse(&t, "f", "a\n| \0\n", 6, &msg) == ARBO_EDATA);
	check(said(&msg, "f:2: NUL byte"));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

static void syntax(void)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int i;

	/* Names. */
	check(bad("=x\n", "f:1: unexpected '=' at the start of the line"));
	check(bad("a 1\n  {\n",
		  "f:2: unexpected '{' at the start of the line"));
	check(bad("'a' 1\n", "f:1: unexpected \"'\" at the start of the line"));
	check(bad("\xc5\xa1 1\n",
		  "f:1: unexpected byte 0xc5 at the start of the line"));
	check(bad("\"a\n", "f:1: '\"' without the closing '\"'"));
	check(bad("\"\" 1\n", "f:1: empty name level"));
	check(bad("a.\"\".b 1\n", "f:1: empty name level"));
	check(bad("a. 1\n", "f:1: '.' without a name level after it"));
	check(bad("a..b 1\n", "f:1: '.' without a name level after it"));
	check(bad("a.", "f:1: '.' without a name level after it"));
	check(bad("\"a$b\" 1\n", "f:1: '$' in a name needs '\\' before it"));
	check(bad("\"a\\n\" 1\n",
		  "f:1: '\\n' has no meaning; '\\' stands only before a "
		  "character that is not a letter or a digit"));
	check(bad("\"a\\", "f:1: '\\' at the end of the line"));
	check(bad("a=1\n", "f:1: unexpected '=' after the name; a space, a "
		  "tab or '{' follows a name"));
	check(bad("a\"b\" 1\n", "f:1: unexpected '\"' after the name; a space, "
		  "a tab or '{' follows a name"));
	check(bad("a#b 1\n", "f:1: unexpected '#' after the name; a space, a "
		  "tab or '{' follows a name"));
	check(bad("elseif 1\n",
		  "f:1: 'elseif' is not a keyword; write 'elif'"));
	check(bad("if 1\nelsif 1\nendif\n",
		  "f:2: 'elsif' is not a keyword; write 'elif'"));

	/* Words. */
	check(bad("a 'b c'\n", "f:1: \"'\" is not a quote; write '\"' for "
		  "quotes, or \"\\'\" for the character"));
	check(bad("a b {\n", "f:1: '{' in a word needs quotes"));
	check(bad("a }\n", "f:1: '}' in a word needs quotes"));
	check(bad("a \"b\n", "f:1: '\"' without the closing '\"'"));
	check(bad("a b\\n\n",
		  "f:1: '\\n' has no meaning; '\\' stands only before a "
		  "character that is not a letter or a digit"));
	check(bad("a C:\\Users\n",
		  "f:1: '\\U' has no meaning; '\\' stands only before a "
		  "character that is not a letter or a digit"));
	check(bad("a b\\\n", "f:1: '\\' at the end of the line"));
	check(bad("a $b\n", "f:1: '$' needs '{' after it; write '\\$' for a "
		  "dollar sign"));
	check(bad("a b$", "f:1: '$' needs '{' after it; write '\\$' for a "
		  "dollar sign"));
	check(bad("a $(b)\n", "f:1: '$' needs '{' after it; write '\\$' for a "
		  "dollar sign"));
	check(bad("a ${b\n", "f:1: '${' without '}'"));
	check(bad("a \"${b\"\n", "f:1: unexpected '\"' in '${}'; the name has "
		  "only letters, digits, '_', '-' and '.'"));
	check(bad("a ${}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a..b}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${.a}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a.}\n", "f:1: empty name level in '${}'"));
	check(bad("a ${a b}\n", "f:1: unexpected a space in '${}'; the name "
		  "has only letters, digits, '_', '-' and '.'"));
	check(bad("a ${\"b\"}\n", "f:1: unexpected '\"' in '${}'; the name has "
		  "only letters, digits, '_', '-' and '.'"));

	/* Blocks. */
	check(bad("a {x\n", "f:1: only a comment can follow '{'"));
	check(bad("a { }\n", "f:1: only a comment can follow '{'"));
	check(bad("a {# c\n}\n", "f:1: only a comment can follow '{'"));
	check(bad("a {\n} x\n", "f:2: only a comment can follow '}'"));
	check(bad("a {\n}}\n", "f:2: only a comment can follow '}'"));
	check(bad("a 1\n}\n", "f:2: '}' without a block"));
	check(bad("if 1\n}\nendif\n", "f:2: '}' without a block"));
	check(bad("a {\nif 1\n}\nendif\n",
		  "f:3: '}' before the 'endif' of the 'if' of line 2"));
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
	check(bad("a {\n| x\n}\n", "f:2: a text line follows only a value "
		  "line without words, or another text line"));

	/* Conditions. */
	check(bad("if 1\nx 1\n", "f:1: 'if' without 'endif'"));
	check(bad("a {\nif 1\n", "f:2: 'if' without 'endif'"));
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
	check(bad("if 1\nelse x\nendif\n",
		  "f:2: only a comment can follow 'else'"));
	check(bad("if 1\nelse# c\nendif\n",
		  "f:2: only a comment can follow 'else'"));
	check(bad("if 1\nendif x\n", "f:2: only a comment can follow 'endif'"));

	/* Expressions. */
	check(bad("if\n", "f:1: the condition ends before a value"));
	check(bad("if 1 &&\n", "f:1: the condition ends before a value"));
	check(bad("if IDF_TARGET eq \"esp32\"\nendif\n",
		  "f:1: 'IDF_TARGET' is a word without quotes; write "
		  "'${name}' for a value, or quotes around text"));
	check(bad("if ${T} eq esp32\nendif\n",
		  "f:1: 'esp32' is a word without quotes; write '${name}' "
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
		  "f:1: a comment needs a space before '#'"));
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
	check(bad("if \"a\\n\" eq \"a\"\nendif\n",
		  "f:1: '\\n' has no meaning; '\\' stands only before a "
		  "character that is not a letter or a digit"));
	check(bad("if ${a b}\nendif\n", "f:1: unexpected a space in '${}'; "
		  "the name has only letters, digits, '_', '-' and '.'"));
	check(bad("if - 1\nendif\n",
		  "f:1: '-' is a word without quotes; write '${name}' for a "
		  "value, or quotes around text"));

	/* An error in a branch that is false later is still an error. */
	check(bad("if 0\n  x 'a'\nendif\n", "f:2: \"'\" is not a quote; write "
		  "'\"' for quotes, or \"\\'\" for the character"));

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
		"    h 'x'\n"
		"  endif\n"
		"}\n";
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const struct arbo_node *a;
	size_t nr;

	check(!parse(&t, "a.b 1\nif ${A}\na.c ${X}\nendif\nd {\n}\n", &msg));
	check(same(&t, before));
	a = arbo_find(t.root, "a");
	nr = t.nr_lines;
	check(arbo_parse(&t, "g", text, strlen(text), &msg) ==
	      ARBO_EDATA);
	check(said(&msg, "g:9: \"'\" is not a quote; write '\"' for quotes, or "
		   "\"\\'\" for the character"));
	check(same(&t, before) && t.nr_lines == nr);
	check(arbo_find(t.root, "a") == a && a && a->nr_children == 2);
	check(!arbo_find(t.root, "a.new") && !arbo_find(t.root, "d.e"));
	/* The tree still takes a file. */
	check(!arbo_parse(&t, "g", "a.new 3\nd.e 4\n", 14, &msg));
	check(same(&t, "a.b=[1]\na.c=?\na.new=[3]\nd.e=[4]\n"));
	check(!strcmp(t.lines[t.nr_lines - 1]->file, "g") &&
	      !strcmp(t.lines[0]->file, "f"));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

static void conditions(void)
{
	static const char chip[] =
		"if ${T} eq \"esp32\"\n"
		"\tID 0x0000\n"
		"elif ${T} eq \"esp32s2\"\n"
		"\tID 0x0002\n"
		"else\n"
		"\tID 0xFFFF\n"
		"endif\n";

	check(parses(chip, "ID=[0x0000]\nID=[0x0002]\nID=[0xFFFF]\n"));
	check(evals(chip, "ID=[0x0000]\n"));
	check(evals("if ${T} eq \"x\"\na 1\nelif ${T} eq \"esp32\"\na 2\n"
		    "elif 1\na 3\nelse\na 4\nendif\n", "a=[2]\n"));
	check(evals("if ${B}\na 1\nelif ${B}\na 2\nelse\na 4\nendif\n",
		    "a=[4]\n"));
	check(evals("if ${B}\na 1\nendif\nb 2\n", "b=[2]\n"));
	check(evals("if(${A}) #c\na 1\nendif # c\n", "a=[1]\n"));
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
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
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
	struct arbo t = ARBO_INIT;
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
	check(cond("${T} eq \"esp32\"") == 1 && cond("${T} ne \"esp32\"") == 0);
	check(cond("\"esp32\" eq \"ESP32\"") == 0);
	check(cond("${T} eq \"esp32s2\"") == 0 && cond("${T} ne \"e\"") == 1);
	check(cond("\"${T}s2\" eq \"esp32s2\"") == 1);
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
			 "f:1: ${T} is 'esp32', which is not a number"));
	check(cond_fails("${T} == \"esp32\"",
			 "f:1: ${T} is 'esp32', which is not a number"));
	check(cond_fails("16 < \"abc\"", "f:1: 'abc' is not a number"));
	check(cond_fails("!\"x\"", "f:1: 'x' is not a number"));
	check(cond_fails("${A} && ${T}",
			 "f:1: ${T} is 'esp32', which is not a number"));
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
		    "f:3: ${T} is 'esp32', which is not a number"));
}

static void lookups(void)
{
	/* The example of arbo.md, with C for CFLAGS. */
	check(evals("cflags ${C} \"${C}\" -I${T}/include\n",
		    "cflags=[x][y][x y][-Iesp32/include]\n"));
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
	/* Names and text lines have no lookups, and `\\$` is a dollar sign. */
	check(evals("v \\$\\{A\\} \"\\${A}\"\nt\n| ${A}\n\"\\${A}\" 1\n",
		    "v=[${A}][${A}]\nt=[${A}]\n\"\\${A}\"=[1]\n"));
	check(fails("a 1\nb x${NOPE}\n", "f:2: unknown name 'NOPE'"));
	check(fails("a {\n b ${nope.x}\n}\n", "f:2: unknown name 'nope.x'"));
}

/* What record() saw in its last call. */
static struct {
	char name[32];
	char block[64];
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

	check(ctx->block && !arbo_path(ctx->block, &sb));
	check(strlen(name) < sizeof(seen.name) && sb.len < sizeof(seen.block));
	strcpy(seen.name, ctx->name);
	strcpy(seen.block, sb.buf);
	strcpy(seen.file, ctx->file);
	seen.lineno = ctx->lineno;
	seen.depth = ctx->depth;
	seen.use = ctx->use;
	/* The context above is the one of the program. */
	seen.up_ok = ctx->up && !ctx->up->name && !ctx->up->up &&
		     !ctx->up->depth && !ctx->up->file && !ctx->up->block &&
		     ctx->lookup == record && ctx->data == data &&
		     ctx->name == name && data == (void *)vars;
	bazo_sbuf_release(&sb);
	return lookup(ctx, name, value, data);
}

/* Evaluate the text. Did record() see this name, use and line? */
static int sees(const char *text, const char *name, enum arbo_use use,
		const char *block, size_t lineno)
{
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct arbo_ctx ctx;
	int ok;

	arbo_ctx_init(&ctx, record, (void *)vars, NULL);
	memset(&seen, 0, sizeof(seen));
	ok = !parse(&t, text, NULL) && !arbo_eval_tree(&t, &ctx, &out) &&
	     !strcmp(seen.name, name) && seen.use == use &&
	     !strcmp(seen.block, block) && seen.lineno == lineno &&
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
	check(sees("if ${T} eq \"esp32\"\nx 1\nendif\n", "T", ARBO_TEXT,
		   "", 1));
	check(sees("if \"a\" ne ${T}\nx 1\nendif\n", "T", ARBO_TEXT, "", 1));
	check(sees("if \"${X}\" == 16\nx 1\nendif\n", "X", ARBO_TEXT, "", 1));
	check(sees("if \"${A}\"\nx 1\nendif\n", "A", ARBO_TEXT, "", 1));
	/* The block where `${name}` is written, and its line. */
	check(sees("p.q {\n\n  x ${A}\n}\n", "A", ARBO_TEXT, "p.q", 3));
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
 * Ask the config tool for an option of the text. Return its value as a
 * number, or -1 with the message of the error in msg.
 */
static int ask(const char *text, const struct var *user, const char *name,
	       struct bazo_sbuf *msg)
{
	struct arbo t = ARBO_INIT;
	struct bazo_svec value = BAZO_SVEC_INIT;
	struct tool tool;
	struct arbo_ctx ctx = ARBO_CTX_INIT(option, &tool, msg);
	int res = -1;

	tool.t = &t;
	tool.user = user;
	bazo_sbuf_setlen(msg, 0);
	nlookups = 0;
	if (!parse(&t, text, msg) &&
	    !arbo_lookup(&ctx, name, ARBO_TEXT, &value) &&
	    value.nr == 1)
		res = atoi(value.v[0]);
	else
		check(!value.nr);
	bazo_svec_release(&value);
	arbo_release(&t);
	return res;
}

/* The examples of arbo.md: a config tool, a loop and a forced value. */
static void config(void)
{
	static const char defaults[] =
		"A {\n"
		"\tdefault 1\n"
		"}\n"
		"B {\n"
		"\tif ${A}\n"
		"\t\tdefault 1\n"
		"\tendif\n"
		"}\n"
		"C {\n"
		"\tif ${B}\n"
		"\t\tdefault 10\n"
		"\telse\n"
		"\t\tdefault 20\n"
		"\tendif\n"
		"}\n";
	static const char loop[] =
		"A {\n"
		"\tif ${B}\n"
		"\t\tdefault 1\n"
		"\tendif\n"
		"}\n"
		"B {\n"
		"\tif ${A}\n"
		"\t\tdefault 1\n"
		"\tendif\n"
		"}\n";
	static const char force[] =
		"X {\n"
		"\ttype bool\n"
		"}\n"
		"if ${X}\n"
		"\tT.force 1\n"
		"endif\n";
	/* The ESP-IDF options of components/bt/esp_ble_audio, in arbo. */
	static const char bt[] =
		"SERVER {\n"
		"}\n"
		"if ${SERVER}\n"
		"\tASCS.force 1\n"
		"\tif ${ASE_SNK}\n"
		"\t\tPAC_SNK.force 1\n"
		"\tendif\n"
		"endif\n"
		"if ${ASCS}\n"
		"\tASE_SNK.default 1\n"
		"endif\n";
	static const struct var a0[] = { { "A", { "0" } }, { NULL, { NULL } } };
	static const struct var x1[] = { { "X", { "1" } }, { NULL, { NULL } } };
	static const struct var x1t0[] = {
		{ "X", { "1" } }, { "T", { "0" } }, { NULL, { NULL } }
	};
	static const struct var t1[] = { { "T", { "1" } }, { NULL, { NULL } } };
	static const struct var s1[] = {
		{ "SERVER", { "1" } }, { NULL, { NULL } }
	};
	struct bazo_sbuf msg = BAZO_SBUF_INIT;

	/* C needs B, and B needs A: three lookups. */
	check(ask(defaults, NULL, "C", &msg) == 10 && nlookups == 3);
	check(ask(defaults, a0, "C", &msg) == 20 && said(&msg, ""));
	check(ask(defaults, NULL, "A", &msg) == 1 && nlookups == 1);

	/* A needs B, and B needs A. */
	check(ask(loop, NULL, "A", &msg) == -1);
	check(said(&msg, "f:2: loop: B -> A -> B"));
	check(ask(loop, NULL, "B", &msg) == -1);
	check(said(&msg, "f:7: loop: A -> B -> A"));
	check(ask(loop, a0, "B", &msg) == 0 && said(&msg, ""));

	/* A forced value wins over the value from the user. */
	check(ask(force, NULL, "T", &msg) == 0);
	check(ask(force, x1, "T", &msg) == 1);
	check(ask(force, x1t0, "T", &msg) == 1);
	check(ask(force, t1, "T", &msg) == 1);
	check(ask("if ${T}\nT.force 1\nendif\n", NULL, "T", &msg) == -1);
	check(said(&msg, "f:1: loop: T -> T"));

	/* No loop: ASCS needs only its own line under `if ${SERVER}`. */
	check(ask(bt, s1, "ASCS", &msg) == 1 && said(&msg, ""));
	check(ask(bt, s1, "ASE_SNK", &msg) == 1 && said(&msg, ""));
	check(ask(bt, s1, "PAC_SNK", &msg) == 1 && said(&msg, ""));
	check(ask(bt, NULL, "PAC_SNK", &msg) == 0 && said(&msg, ""));

	/* The message of the lookup function, with the place of `${name}`. */
	check(ask("A {\n if ${NOPE}\n  default 1\n endif\n}\n", NULL, "A",
		  &msg) == -1);
	check(said(&msg, "f:2: no option 'NOPE'"));
	/* The program asked for the name, so there is no place. */
	check(ask("A 1\n", NULL, "NOPE", &msg) == -1);
	check(said(&msg, "no option 'NOPE'"));
	bazo_sbuf_release(&msg);
}

/*
 * A lookup function that searches a name in the block where `${name}` is
 * written, and then from the root. The value is all the values of the
 * node.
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

	n = arbo_find(ctx->block, name);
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
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(scoped, &t, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;

	check(!parse(&t,
		     "target.lib {\n"
		     "\tcflags -DLIB\n"
		     "\tpublic ${cflags} -Ilib\n"
		     "}\n"
		     "target.app {\n"
		     "\tcflags ${target.lib.public} -DAPP\n"
		     "\trecipe cc ${cflags}\n"
		     "\trecipe ld ${output}\n"
		     "}\n"
		     "output a.out\n"
		     "bad {\n"
		     "\tx ${y}\n"
		     "\ty ${x}\n"
		     "}\n", &msg));
	check(!arbo_eval(arbo_find(t.root, "target.app.recipe"),
			 &ctx, &vals) && said(&msg, ""));
	/* Each `recipe` line is one value. */
	check(vals.nr == 2 && vals.v[0].words.nr == 4 &&
	      !strcmp(vals.v[0].words.v[0], "cc") &&
	      !strcmp(vals.v[0].words.v[1], "-DLIB") &&
	      !strcmp(vals.v[0].words.v[2], "-Ilib") &&
	      !strcmp(vals.v[0].words.v[3], "-DAPP"));
	check(vals.nr == 2 && vals.v[1].words.nr == 2 &&
	      !strcmp(vals.v[1].words.v[1], "a.out"));
	/* The same name in the same block again is a loop. */
	check(arbo_eval(arbo_find(t.root, "bad.x"), &ctx, &vals) == ARBO_EDATA);
	check(said(&msg, "f:12: loop: y -> x -> y") && vals.nr == 2);
	arbo_values_release(&vals);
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
	struct arbo t = ARBO_INIT;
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
	return arbo_lookup(ctx, next, ctx->use, value);
}

/* A lookup function that asks for its own name, or for another one. */
static int self(const struct arbo_ctx *ctx, const char *name,
		struct bazo_svec *value, void *data)
{
	(void)data;
	if (!strcmp(name, "P"))
		return arbo_lookup(ctx, "Q", ARBO_TEXT, value);
	if (!strcmp(name, "Q"))
		return arbo_lookup(ctx, "P", ARBO_NUMBER, value);
	if (!strcmp(name, "W")) {
		int err = bazo_svec_push(value, "w");

		if (err)
			return err;
		return arbo_lookup(ctx, "NOPE", ARBO_TEXT, value);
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
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	int last;

	/* The words are added at the end. */
	check(!bazo_svec_push(&value, "old"));
	check(!arbo_lookup(&ctx, "C", ARBO_TEXT, &value));
	check(value.nr == 3 && !strcmp(value.v[0], "old") &&
	      !strcmp(value.v[2], "y"));
	check(arbo_lookup(&ctx, "NOPE", ARBO_TEXT, &value) == ARBO_EDATA);
	check(said(&msg, "unknown name 'NOPE'") && value.nr == 3);

	/* Without a lookup function, no name has a value. */
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&none, "A", ARBO_TEXT, &value) == ARBO_EDATA);
	check(said(&msg, "unknown name 'A'") && value.nr == 3);
	bazo_sbuf_setlen(&msg, 0);
	check(!parse(&t, "x 1\ny ${A}\n", &msg));
	check(arbo_eval_tree(&t, &none, &out) == ARBO_EDATA);
	check(said(&msg, "f:2: unknown name 'A'"));
	arbo_release(&t);

	/* P needs Q, and Q needs P. */
	bazo_sbuf_setlen(&msg, 0);
	ctx.lookup = self;
	check(arbo_lookup(&ctx, "P", ARBO_TEXT, &value) == ARBO_EDATA);
	check(said(&msg, "loop: P -> Q -> P") && value.nr == 3);
	/* The words of a lookup that fails later are removed. */
	bazo_sbuf_setlen(&msg, 0);
	check(arbo_lookup(&ctx, "W", ARBO_TEXT, &value) == ARBO_EDATA);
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
	check(!arbo_lookup(&ctx, "n0", ARBO_NUMBER, &value));
	check(value.nr == 4 && !strcmp(value.v[3], "1"));
	last = 100;
	check(arbo_lookup(&ctx, "n0", ARBO_NUMBER, &value) == ARBO_EDATA);
	check(said(&msg, "more than 100 lookups need each other") &&
	      value.nr == 4);

	bazo_svec_release(&value);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
}

static void eval_node(void)
{
	struct arbo t = ARBO_INIT;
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
	check(vals.nr == 3 && vals.v[0].line == n->values[0] &&
	      vals.v[0].words.nr == 1 && !vals.v[0].words.v[1]);
	check(vals.nr == 3 && vals.v[1].line == n->values[1] &&
	      vals.v[1].words.nr == 3 && !strcmp(vals.v[1].words.v[2], "y"));
	check(vals.nr == 3 && vals.v[2].line == n->values[3] &&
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
	line = n->values[0];
	check(!arbo_eval_one(arbo_find(t.root, "none"), &ctx, &words, &line));
	check(!line && words.nr == 1);
	line = n->values[0];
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
	check(parse(&t, "a 'b'\n", NULL) == ARBO_EDATA);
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

/* The example of arbo.md. */
static const char example[] =
	"# The tick rate of FreeRTOS.\n"
	"FREERTOS_HZ {\n"
	"\ttype int\n"
	"\tprompt \"configTICK_RATE_HZ\"\n"
	"\trange 1 1000\n"
	"\thelp\n"
	"\t| Sets the FreeRTOS tick interrupt frequency in Hz (see\n"
	"\t| configTICK_RATE_HZ documentation for more details).\n"
	"}\n"
	"FREERTOS_HZ 100\n"
	"\n"
	"component.spi_flash {\n"
	"\tinclude include\n"
	"\tif ${IDF_TARGET} eq \"linux\"\n"
	"\t\tsrc linux/spi_flash_linux.c linux/flash_mmap.c\n"
	"\t\trequires esp_hal_mspi esp_mspi esp_blockdev\n"
	"\telse\n"
	"\t\tsrc spi_flash_chip_generic.c esp_flash_api.c\n"
	"\t\trequires hal esp_hal_mspi esp_mspi esp_blockdev\n"
	"\t\tif ${IDF_TARGET} eq \"esp32s2\"\n"
	"\t\t\tpriv_requires esp_security\n"
	"\t\tendif\n"
	"\tendif\n"
	"}\n";

static void eval_tree(void)
{
	static const struct var s2[] = {
		{ "IDF_TARGET", { "esp32s2" } }, { NULL, { NULL } }
	};
	static const struct var linux_target[] = {
		{ "IDF_TARGET", { "linux" } }, { NULL, { NULL } }
	};
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)s2, &msg);
	const struct arbo_node *n;

	check(!arbo_parse(&t, "example.arbo", example, strlen(example), &msg));
	nlookups = 0;
	check(!arbo_eval_tree(&t, &ctx, &out) && nlookups == 2);
	check(same(&out,
		   "FREERTOS_HZ=[100]\n"
		   "FREERTOS_HZ.type=[int]\n"
		   "FREERTOS_HZ.prompt=[configTICK_RATE_HZ]\n"
		   "FREERTOS_HZ.range=[1][1000]\n"
		   "FREERTOS_HZ.help=[Sets the FreeRTOS tick interrupt "
		   "frequency in Hz (see\nconfigTICK_RATE_HZ documentation "
		   "for more details).]\n"
		   "component.spi_flash.include=[include]\n"
		   "component.spi_flash.src=[spi_flash_chip_generic.c]"
		   "[esp_flash_api.c]\n"
		   "component.spi_flash.requires=[hal][esp_hal_mspi][esp_mspi]"
		   "[esp_blockdev]\n"
		   "component.spi_flash.priv_requires=[esp_security]\n"));

	/* The result does not need the first tree. */
	arbo_release(&t);
	n = arbo_find(out.root, "component.spi_flash.priv_requires");
	check(n && n->nr_values == 1 && !n->values[0]->cond &&
	      !strcmp(n->values[0]->file, "example.arbo") &&
	      n->values[0]->lineno == 21 &&
	      n->values[0]->block == n->parent && n->values[0]->node == n);
	n = arbo_find(out.root, "FREERTOS_HZ");
	check(n && n->nr_blocks == 1 && n->blocks[0]->lineno == 2 &&
	      n->blocks[0]->block == out.root && n->nr_values == 1 &&
	      n->values[0]->lineno == 10);
	check(out.nr_lines == 11);

	/* The result of another evaluation is added to the tree. */
	ctx.data = (void *)linux_target;
	check(!parse(&t, "extra {\n\tx ${IDF_TARGET}\n}\nFREERTOS_HZ 200\n",
		     &msg));
	check(!arbo_eval_tree(&t, &ctx, &out));
	n = arbo_find(out.root, "FREERTOS_HZ");
	check(n && n->nr_values == 2 && !strcmp(n->values[1]->file, "f") &&
	      !strcmp(n->values[1]->words[0], "200"));
	n = arbo_find(out.root, "extra.x");
	check(n && !strcmp(n->values[0]->words[0], "linux") &&
	      out.nr_lines == 14);

	/* On an error, the tree does not change. */
	arbo_release(&t);
	check(!parse(&t, "more.a 1\nextra.y 2\nmore.b ${NOPE}\n", &msg));
	check(arbo_eval_tree(&t, &ctx, &out) == ARBO_EDATA);
	check(said(&msg, "f:3: unknown name 'NOPE'") && out.nr_lines == 14);
	check(!arbo_find(out.root, "more") &&
	      !arbo_find(out.root, "extra.y") &&
	      arbo_find(out.root, "extra.x"));

	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
}

/* Each allocation of a parse fails once. The tree stays as it was. */
static void nomem_parse(void)
{
	static const char before[] = "old.a=[1]\nold.b=?\n";
	static const char text[] =
		"a.b {\n"
		"  src x.c \"y z\" ${A}/${X}\n"
		"  help\n"
		"  | line one\n"
		"  | line two\n"
		"  if ${A} && (${X} == 16 || !${B}) # c\n"
		"    old.a 2\n"
		"    c.d.e {\n"
		"    }\n"
		"  elif ${T} eq \"esp32\"\n"
		"    f 3\n"
		"  else\n"
		"    g 4\n"
		"  endif\n"
		"}\n";
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	int err;
	int n;

	/* The first file of a tree. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = parse(&t, "old.a 1\nold.b ${A}\n", &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && same(&t, ""));
	}
	check(n > 5 && n < 1000 && same(&t, before));

	/* A file for a tree that has nodes. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = parse(&t, text, &msg);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && same(&t, before) &&
		      t.nr_lines == 2);
	}
	check(n > 20 && n < 1000);
	check(same(&t,
		   "old.a=[1]\nold.b=?\n"
		   "a.b.src=?\na.b.help=[line one\nline two]\n"
		   "a.b.old.a=[2]\na.b.c.d.e\na.b.f=[3]\na.b.g=[4]\n"));

	/* The message of a syntax error needs memory too. */
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = parse(&t, "h {\n i 1\n j 'x'\n}\n", &msg);
		test_fail_alloc(0);
		if (err != ARBO_ENOMEM)
			break;
		check(!msg.len && !arbo_find(t.root, "h"));
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA && msg.len &&
	      !arbo_find(t.root, "h"));
	arbo_release(&t);
	bazo_sbuf_release(&msg);
}

/* Each allocation of an evaluation fails once. The result does not change. */
static void nomem_eval(void)
{
	static const char text[] =
		"old 1\n"
		"if ${A} && ${X} == 16\n"
		"  a.b {\n"
		"    src x.c ${C} \"${C} ${T}\" -I${T}\n"
		"    if ${T} eq \"esp32\"\n"
		"      src y.c\n"
		"    endif\n"
		"  }\n"
		"  one ${T}\n"
		"endif\n";
	struct arbo t = ARBO_INIT;
	struct arbo out = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, (void *)vars, &msg);
	struct arbo_values vals = ARBO_VALUES_INIT;
	struct bazo_svec words = BAZO_SVEC_INIT;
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
	      !strcmp(vals.v[1].words.v[3], "x y esp32"));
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
	      !strcmp(words.v[1], "esp32"));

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
		err = arbo_lookup(&ctx, "C", ARBO_TEXT, &words);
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
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &ctx, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && out.nr_lines == 1 &&
		      same(&out, "keep=[1]\n"));
	}
	check(n > 20 && n < 1000);
	check(same(&out,
		   "keep=[1]\nold=[1]\n"
		   "a.b.src=[x.c][x][y][x y esp32][-Iesp32]\na.b.src=[y.c]\n"
		   "one=[esp32]\n"));
	/* Into a tree without nodes. */
	arbo_release(&out);
	for (n = 1; n < 1000; n++) {
		test_fail_alloc(n);
		err = arbo_eval_tree(&t, &ctx, &out);
		test_fail_alloc(0);
		if (!err)
			break;
		check(err == ARBO_ENOMEM && !msg.len && same(&out, ""));
	}
	check(n > 20 && n < 1000 && out.nr_lines == 5);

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
		check(!msg.len && same(&out, ""));
	}
	check(n > 3 && n < 1000 && err == ARBO_EDATA);
	check(said(&msg, "f:1: unknown name 'NOPE'") && same(&out, ""));

	arbo_release(&t);
	arbo_release(&out);
	bazo_sbuf_release(&msg);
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
	struct arbo t = ARBO_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;

	make("a {\n\tb 1 2\n}\n");
	check(!arbo_parse_file(&t, "test-arbo.tmp", &msg));
	check(same(&t, "a.b=[1][2]\n") && !msg.len);
	check(t.nr_lines && !strcmp(t.lines[0]->file, "test-arbo.tmp"));

	/* A file that cannot be read gives the code, without a message. */
	check(arbo_parse_file(&t, "test-arbo.missing", &msg) == ARBO_ENOENT);
	check(!msg.len && same(&t, "a.b=[1][2]\n"));

	make("c 3\nd 'x'\n");
	check(arbo_parse_file(&t, "test-arbo.tmp", &msg) == ARBO_EDATA);
	check(said(&msg, "test-arbo.tmp:2: \"'\" is not a quote; write '\"' "
		   "for quotes, or \"\\'\" for the character"));
	check(same(&t, "a.b=[1][2]\n"));
	remove("test-arbo.tmp");
	arbo_release(&t);
	bazo_sbuf_release(&msg);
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
	test("arbo/undo", undo);
	test("arbo/conditions", conditions);
	test("arbo/lazy", lazy);
	test("arbo/expressions", expressions);
	test("arbo/lookups", lookups);
	test("arbo/context", context);
	test("arbo/config", config);
	test("arbo/scopes", scopes);
	test("arbo/instances", instances);
	test("arbo/asks", asks);
	test("arbo/eval_node", eval_node);
	test("arbo/eval_tree", eval_tree);
	test("arbo/nomem_parse", nomem_parse);
	test("arbo/nomem_eval", nomem_eval);
	test("arbo/file", file);
}
