/*
 * Stem rules, for example one with `tgt ${O}/${stem}.o`. A block without a
 * command does not make the files in its `tgt`. For each of these files that a
 * stem rule makes, munti adds a copy of the rule to the block. This is before
 * the evaluation, so munti compares the words as they are written.
 */
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/list/list.h"
#include "bazo/path/path.h"
#include "bazo/pool/pool.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/internal.h"
#include "munti/munti.h"

#define STEM "${stem}"
#define STEM_LEN (sizeof(STEM) - 1)

/* A word of a value as it is written, for example `${O}/log.o`. */
struct word {
	struct word *next;
	const char *text;
	const struct arbo_line *line;
};

/* A stem rule. */
struct stem_rule {
	struct bazo_list link;
	struct arbo_node *node;
	const struct word *tgt;		/* the words in its `tgt` */
};

/* The stem rule for a file. */
struct use {
	const struct stem_rule *rule;
	const char *stem;		/* the text for `${stem}` */
	const char *name;		/* the file without its directory */
};

/*
 * What the functions of one munti_add_rules() share. The list has the stem
 * rules of the current block and of the blocks around it, the nearest first.
 */
struct step {
	struct bazo_pool *pool;
	struct bazo_list rules;
	struct bazo_sbuf sb;		/* for one text at a time */
};

/* Get the words of a value. It can be NULL, and then it has no words. */
static int get_words(struct step *s, const struct arbo_node *value,
		     struct word **words)
{
	struct bazo_svec sv = BAZO_SVEC_INIT;
	const struct arbo_line *line;
	struct word *w;
	size_t i;
	int err = 0;

	*words = NULL;
	if (!value)
		return 0;
	ARBO_FOR_EACH_VALUE(line, value) {
		if (!err)
			err = arbo_get_words(line, &sv);
		for (i = 0; !err && i < sv.nr; i++) {
			w = bazo_pool_calloc(s->pool, 1, sizeof(*w));
			if (w)
				w->text = bazo_pool_strdup(s->pool, sv.v[i]);
			if (!w || !w->text) {
				err = MUNTI_ENOMEM;
				break;
			}
			w->line = line;
			*words = w;
			words = &w->next;
		}
		bazo_svec_release(&sv);
	}
	return err;
}

/*
 * The length of the text for `${stem}` when `tgt` makes the file `file`, or
 * 0. `${stem}` can be in `tgt` more than once, always with the same text.
 */
static size_t match(const char *tgt, const char *file)
{
	size_t len = strlen(file);
	size_t rest = strlen(tgt);
	const char *stem;
	const char *at;
	size_t nr = 0;

	for (at = tgt; (at = strstr(at, STEM)); at += STEM_LEN)
		nr++;
	rest -= nr * STEM_LEN;
	if (!nr || len <= rest || (len - rest) % nr)
		return 0;
	len = (len - rest) / nr;
	stem = file + (strstr(tgt, STEM) - tgt);
	while ((at = strstr(tgt, STEM))) {
		if (strncmp(file, tgt, (size_t)(at - tgt)))
			return 0;
		file += at - tgt;
		if (strncmp(file, stem, len))
			return 0;
		file += len;
		tgt = at + STEM_LEN;
	}
	return strcmp(file, tgt) ? 0 : len;
}

/*
 * Find the stem rule for a file in the block: the nearest one, then the one
 * with the shortest text for `${stem}`, then the first one. `use` gets it, or
 * NULL when there is none.
 */
static int find_stem_rule(struct step *s, const char *file, struct use *use)
{
	const struct stem_rule *rule;
	const struct word *tgt;
	const char *best = NULL;
	size_t best_len = 0;
	size_t start;
	size_t dir;
	size_t len;

	use->rule = NULL;
	BAZO_LIST_FOR_EACH_ENTRY(rule, &s->rules, struct stem_rule, link) {
		if (best && rule->node->parent != use->rule->node->parent)
			break;
		for (tgt = rule->tgt; tgt; tgt = tgt->next) {
			len = match(tgt->text, file);
			if (!len || (best && len >= best_len))
				continue;
			best = tgt->text;
			best_len = len;
			use->rule = rule;
		}
	}
	if (!best)
		return 0;
	start = (size_t)(strstr(best, STEM) - best);
	dir = bazo_path_dir_len(best);
	use->name = file + (dir < start ? dir : start);
	use->stem = bazo_pool_strndup(s->pool, file + start, best_len);
	return use->stem ? 0 : MUNTI_ENOMEM;
}

/*
 * Write the name for the rule of a file into the buffer: the prefix and the
 * name of the file, with `_` for each character that a name cannot have.
 */
static int put_name(struct step *s, const char *file)
{
	static const char valid[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
				    "abcdefghijklmnopqrstuvwxyz0123456789_";
	int err;

	bazo_sbuf_setlen(&s->sb, 0);
	err = bazo_sbuf_addstr(&s->sb, MUNTI_PREFIX);
	for (; !err && *file; file++) {
		if (strchr(valid, *file))
			err = bazo_sbuf_addch(&s->sb, *file);
		else if (s->sb.len > strlen(MUNTI_PREFIX) &&
			 !strchr("${}", *file))
			err = bazo_sbuf_addch(&s->sb, '_');
	}
	return err;
}

/* Copy the stem rule into a block, in the same `if` as the line. */
static int copy(struct step *s, struct arbo_node *block,
		const struct arbo_line *line, const struct use *use)
{
	struct arbo_node *node = use->rule->node;
	unsigned nr = 1;
	size_t len;
	int err;

	/* The copy gets the value of `stem` with the other lines. */
	bazo_sbuf_setlen(&s->sb, 0);
	if ((err = bazo_sbuf_addf(&s->sb, "\"%s\"", use->stem)) ||
	    (err = arbo_set_value(node, "stem", s->sb.buf, line->file->name,
				  line->lineno)) ||
	    (err = put_name(s, use->name)))
		return err;
	/* Two files can get the same name, and a file can be in two `if`s. */
	len = s->sb.len;
	while (arbo_child(block, s->sb.buf)) {
		bazo_sbuf_setlen(&s->sb, len);
		err = bazo_sbuf_addf(&s->sb, "_%u", ++nr);
		if (err)
			return err;
	}
	return arbo_copy_node(node, block, s->sb.buf, line, NULL);
}

/* Has a block commands? It is not known yet if their lines count. */
static int has_commands(const struct arbo_node *block)
{
	const struct arbo_node *cmd = arbo_child(block, "cmd");

	return cmd && cmd->nr_values;
}

/* Is a node a stem rule, or a copy of one? */
static int is_ours(const struct step *s, const struct arbo_node *node)
{
	const struct stem_rule *rule;

	BAZO_LIST_FOR_EACH_ENTRY(rule, &s->rules, struct stem_rule, link)
		if (rule->node == node)
			return 1;
	return !strncmp(node->name, MUNTI_PREFIX, strlen(MUNTI_PREFIX));
}

/* A stem rule has `${stem}` in its `tgt`, and `stem` has no value. */
static int is_stem_rule(const struct arbo_node *node, const struct word *tgt)
{
	const struct arbo_node *stem;

	while (tgt && !strstr(tgt->text, STEM))
		tgt = tgt->next;
	if (!tgt)
		return 0;
	for (; node; node = node->parent) {
		stem = arbo_child(node, "stem");
		if (stem && stem->nr_values)
			return 0;
	}
	return 1;
}

/* Put the stem rules of a block at the start of the list. */
static int find_stem_rules(struct step *s, const struct arbo_node *block)
{
	struct bazo_list *last = &s->rules;
	struct arbo_node *child;
	struct stem_rule *rule;
	struct word *tgt;
	int err;

	ARBO_FOR_EACH_CHILD(child, block) {
		err = get_words(s, arbo_child(child, "tgt"), &tgt);
		if (err)
			return err;
		if (!is_stem_rule(child, tgt))
			continue;
		rule = bazo_pool_calloc(s->pool, 1, sizeof(*rule));
		if (!rule)
			return MUNTI_ENOMEM;
		rule->node = child;
		rule->tgt = tgt;
		bazo_list_add(&rule->link, last);
		last = &rule->link;
	}
	return 0;
}

/* Remove the stem rules of a block. */
static void remove_stem_rules(struct step *s, const struct arbo_node *block)
{
	struct stem_rule *rule;
	struct stem_rule *next;

	BAZO_LIST_FOR_EACH_ENTRY_SAFE(rule, next, &s->rules, struct stem_rule,
				      link) {
		if (rule->node->parent != block)
			break;
		bazo_list_del(&rule->link);
		arbo_remove_node(rule->node);
	}
}

/* Add the rules for the files in a block, and in the blocks in it. */
static int add_rules(struct step *s, struct arbo_node *block)
{
	struct arbo_node *child;
	struct word *w = NULL;
	struct use use = { NULL, NULL, NULL };
	int err;

	err = find_stem_rules(s, block);
	if (!err && !has_commands(block))
		err = get_words(s, arbo_child(block, "tgt"), &w);
	for (; !err && w; w = w->next) {
		err = find_stem_rule(s, w->text, &use);
		if (!err && use.rule)
			err = copy(s, block, w->line, &use);
	}
	ARBO_FOR_EACH_CHILD(child, block)
		if (!err && !is_ours(s, child))
			err = add_rules(s, child);
	remove_stem_rules(s, block);
	return err;
}

int munti_add_rules(struct munti *m)
{
	struct step s;
	int err;

	s.pool = &m->pool;
	bazo_list_init(&s.rules);
	bazo_sbuf_init(&s.sb);
	err = add_rules(&s, m->tree);
	bazo_sbuf_release(&s.sb);
	return err;
}
