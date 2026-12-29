/* The files and rules of the final tree, and the order to run them. */
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/path/path.h"
#include "bazo/pool/pool.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"
#include "munti/internal.h"
#include "munti/munti.h"

/* A block with a value for one of these is a rule. */
static const char *const keys[] = { "tgt", "dep", "cmd", "depfile", NULL };

struct munti_file *munti_get_file(struct munti *m, const char *path)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct munti_file *f = NULL;

	if (!bazo_path_join(&sb, path)) {
		bazo_path_normalize(&sb);
		f = bazo_smap_get(&m->files, sb.buf);
		if (!f && (f = bazo_pool_calloc(&m->pool, 1, sizeof(*f)))) {
			f->path = bazo_pool_strdup(&m->pool, sb.buf);
			if (!f->path || bazo_smap_put(&m->files, sb.buf, f,
						      NULL))
				f = NULL;
		}
	}
	bazo_sbuf_release(&sb);
	return f;
}

int munti_stat(struct munti_file *f)
{
	struct bazo_stat st;

	if (f->is_known)
		return f->err;
	f->is_known = 1;
	f->err = bazo_stat(f->path, &st);
	if (f->err)
		return f->err;
	f->is_dir = st.type == BAZO_STAT_DIR;
	f->time = f->is_dir && f->record ? f->record->time : st.mtime;
	return 0;
}

int munti_get_files(struct munti *m, const struct arbo_node *node,
		    const char *key, struct munti_files *files)
{
	const struct arbo_node *value = arbo_child(node, key);
	const struct arbo_line *line;
	struct munti_file **v;
	size_t nr = files->nr;
	size_t i;

	if (!value)
		return 0;
	ARBO_FOR_EACH_VALUE(line, value)
		nr += line->nr_words;
	v = bazo_pool_calloc(&m->pool, nr, sizeof(*v));
	if (!v)
		return MUNTI_ENOMEM;
	for (i = 0; i < files->nr; i++)
		v[i] = files->v[i];
	files->v = v;
	ARBO_FOR_EACH_VALUE(line, value)
		for (i = 0; i < line->nr_words; i++) {
			files->v[files->nr] = munti_get_file(m, line->words[i]);
			if (!files->v[files->nr++])
				return MUNTI_ENOMEM;
		}
	return 0;
}

static int has_value(const struct arbo_node *node, const char *key)
{
	const struct arbo_node *value = arbo_child(node, key);

	return value && value->nr_values;
}

/* Did munti add this rule for a file? */
static int is_added(const struct munti_rule *rule)
{
	return !strncmp(rule->node->name, MUNTI_PREFIX, strlen(MUNTI_PREFIX));
}

/* Make the rule of a block, and find the files that it makes. */
static int add_rule(struct munti *m, const struct arbo_node *node)
{
	struct munti_rule *rule = bazo_pool_calloc(&m->pool, 1, sizeof(*rule));
	struct munti_file *f;
	size_t i;
	int err;

	if (!rule)
		return MUNTI_ENOMEM;
	rule->node = node;
	bazo_list_init(&rule->users);
	bazo_list_add_tail(&rule->link, &m->rules);
	err = munti_get_files(m, node, "tgt", &rule->tgt);
	/* Without a command, other rules make its files. */
	if (err || !has_value(node, "cmd"))
		return err;
	/*
	 * Each file has one rule: the first one. A rule in the arbo files
	 * counts before one that munti added.
	 */
	for (i = 0; i < rule->tgt.nr; i++) {
		f = rule->tgt.v[i];
		if (!f->rule || (is_added(f->rule) && !is_added(rule)))
			f->rule = rule;
	}
	return 0;
}

/* Find the rules in a block, and in the blocks in it. */
static int find_rules(struct munti *m, const struct arbo_node *node)
{
	struct arbo_node *child;
	int err = 0;
	size_t i;

	for (i = 0; keys[i] && !has_value(node, keys[i]); i++)
		;
	if (node->parent && keys[i])
		err = add_rule(m, node);
	ARBO_FOR_EACH_CHILD(child, node)
		if (!err)
			err = find_rules(m, child);
	return err;
}

int munti_find_rules(struct munti *m)
{
	return find_rules(m, m->final);
}

/* Is a line of the rule in the project file, and not in an included one? */
static int is_in_project_file(const struct munti_rule *rule)
{
	const struct arbo_node *value;
	const struct arbo_line *line;
	size_t i;

	ARBO_FOR_EACH_BLOCK(line, rule->node)
		if (!line->file->from)
			return 1;
	for (i = 0; keys[i]; i++) {
		value = arbo_child(rule->node, keys[i]);
		if (value)
			ARBO_FOR_EACH_VALUE(line, value)
				if (!line->file->from)
					return 1;
	}
	return 0;
}

/*
 * The rule for a target of the options: the one that makes this file, or the
 * one with this name. NULL when there is none.
 */
static struct munti_rule *find_rule(const struct munti *m,
				    const struct munti_file *f,
				    const char *name)
{
	const struct arbo_node *node;
	struct munti_rule *rule;

	if (f->rule)
		return f->rule;
	node = arbo_find(m->final, name);
	BAZO_LIST_FOR_EACH_ENTRY(rule, &m->rules, struct munti_rule, link)
		if (rule->node == node)
			break;
	/* Another rule can make its files, because each one is made once. */
	if (rule && rule->tgt.nr && has_value(node, "cmd"))
		return rule->tgt.v[0]->rule;
	return rule;
}

static int plan(struct munti *m, struct munti_rule *rule);

/* Put the rule that makes a file into the plan. The line has the file. */
static int plan_file(struct munti *m, struct munti_file *f,
		     const struct arbo_node *node, const struct arbo_line *line,
		     const char *word)
{
	if (f->rule && f->rule->mark == MUNTI_VISITED)
		return munti_error_at(m, MUNTI_EDATA, node, line,
				      "'%s' needs itself", f->path);
	if (f->rule)
		return plan(m, f->rule);
	if (munti_stat(f))
		return munti_error_at(m, MUNTI_EDATA, node, line,
				      "no rule for '%s', and no such file",
				      word);
	return 0;
}

/* Tell a rule that another one needs it. */
static int add_use(struct munti *m, struct munti_rule *rule,
		   struct munti_rule *user)
{
	struct munti_use *use = bazo_pool_calloc(&m->pool, 1, sizeof(*use));

	if (!use)
		return MUNTI_ENOMEM;
	use->rule = user;
	bazo_list_add_tail(&use->link, &rule->users);
	user->nr_needs++;
	return 0;
}

/* Add the files in the lines of a key to the files that a rule needs. */
static int plan_files(struct munti *m, struct munti_rule *rule,
		      const struct arbo_node *node, const char *key)
{
	const struct arbo_node *value = arbo_child(node, key);
	const struct arbo_line *line;
	struct munti_file *f;
	size_t nr = rule->dep.nr;
	size_t i;
	int err = munti_get_files(m, node, key, &rule->dep);

	if (err || !value)
		return err;
	ARBO_FOR_EACH_VALUE(line, value) {
		for (i = 0; !err && i < line->nr_words; i++) {
			f = rule->dep.v[nr++];
			err = plan_file(m, f, node, line, line->words[i]);
			if (!err && f->rule)
				err = add_use(m, f->rule, rule);
		}
	}
	return err;
}

/* Put a rule into the plan, after the rules that make its files. */
static int plan(struct munti *m, struct munti_rule *rule)
{
	int err;

	if (rule->mark == MUNTI_PLANNED)
		return 0;
	rule->mark = MUNTI_VISITED;
	err = plan_files(m, rule, rule->node, "dep");
	/* The block with the file can have `dep` for it too. */
	if (!err && is_added(rule))
		err = plan_files(m, rule, rule->node->parent, "dep");
	if (!err && !has_value(rule->node, "cmd"))
		err = plan_files(m, rule, rule->node, "tgt");
	if (err)
		return err;
	rule->mark = MUNTI_PLANNED;
	bazo_list_add_tail(&rule->planned, &m->plan);
	return 0;
}

/* Put the rules of the targets into the plan. */
static int plan_targets(struct munti *m)
{
	const char *const *name = m->opts->targets;
	struct munti_rule *rule;
	struct munti_file *f;
	int err;

	if (!name || !*name) {
		BAZO_LIST_FOR_EACH_ENTRY(rule, &m->rules, struct munti_rule,
					 link)
			if (!is_added(rule) && is_in_project_file(rule))
				return plan(m, rule);
		return munti_error(m, MUNTI_EDATA,
				   "no rule in the project file");
	}
	for (; *name; name++) {
		f = munti_get_file(m, *name);
		if (!f)
			return MUNTI_ENOMEM;
		rule = find_rule(m, f, *name);
		if (!rule)
			return munti_error(m, MUNTI_EDATA, "no rule for '%s'",
					   *name);
		err = plan(m, rule);
		if (err)
			return err;
	}
	return 0;
}

/*
 * A rule can make a header file that another one used in the last build. Then
 * it runs first, also when no `dep` names the file.
 */
static int add_header_uses(struct munti *m)
{
	struct munti_rule *rule;
	const struct munti_file *f;
	struct munti_rule *maker;
	size_t i;
	size_t k;
	int err;

	BAZO_LIST_FOR_EACH_ENTRY(rule, &m->plan, struct munti_rule, planned) {
		for (i = 0; i < rule->tgt.nr; i++) {
			f = rule->tgt.v[i];
			if (f->rule != rule || !f->record)
				continue;
			for (k = 0; k < f->record->headers.nr; k++) {
				maker = f->record->headers.v[k]->rule;
				if (!maker || maker == rule ||
				    maker->mark != MUNTI_PLANNED)
					continue;
				err = add_use(m, maker, rule);
				if (err)
					return err;
			}
		}
	}
	return 0;
}

int munti_plan(struct munti *m)
{
	int err = plan_targets(m);

	return err ? err : add_header_uses(m);
}
