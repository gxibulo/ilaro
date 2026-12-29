#include <stdlib.h>
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/list/list.h"
#include "bazo/path/path.h"
#include "bazo/pool/pool.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/internal.h"
#include "munti/munti.h"

/* Does munti give a value for a name when the files have none? */
static int is_given(const char *name)
{
	return !strcmp(name, "S") || !strcmp(name, "O");
}

int munti_set_values(struct munti *m)
{
	const char *const *v = m->opts->values;
	const struct arbo_node *node;
	const char *name;
	const char *eq;
	int err;

	for (; v && *v; v++) {
		eq = strchr(*v, '=');
		if (!eq)
			return munti_error(m, MUNTI_EINVAL, "no '=' in '%s'",
					   *v);
		name = bazo_pool_strndup(&m->pool, *v, (size_t)(eq - *v));
		if (!name)
			return MUNTI_ENOMEM;
		node = arbo_find(m->tree, name);
		if ((!node || !node->nr_values) && !is_given(name))
			return munti_error(m, MUNTI_EDATA,
					   "no value '%s' in the files", name);
		err = arbo_set_value(m->tree, name, eq + 1, "the command line",
				     0);
		if (err == ARBO_EINVAL)
			return munti_error(m, MUNTI_EDATA,
					   "'%s' is not a valid value", eq + 1);
		if (err)
			return err;
	}
	return 0;
}

/* Remember the line that arbo evaluates now, for the message of an error. */
static void set_last(struct munti *m, const struct arbo_ctx *ctx)
{
	const struct arbo_ctx *first = ctx;

	while (first->depth > 1)
		first = first->up;
	m->last = first->from;
	m->last_file = ctx->file;
	m->last_line = ctx->lineno;
}

/* Add the directory of a file to a value. */
static int push_dir(struct bazo_svec *value, const char *path)
{
	struct bazo_sbuf dir = BAZO_SBUF_INIT;
	size_t len = bazo_path_dir_len(path);
	int err = bazo_sbuf_add(&dir, len ? path : ".", len ? len : 1);

	if (!err)
		err = bazo_svec_push(value, dir.buf);
	bazo_sbuf_release(&dir);
	return err;
}

/*
 * The name of the arbo file that a line belongs to. The copy of a stem rule
 * belongs to the file with the `tgt` line, because munti adds it there. `stem`
 * in the copy has the place of this line.
 */
static const char *get_file_name(const struct arbo_ctx *ctx)
{
	const struct arbo_node *node;
	const struct arbo_node *stem;

	for (node = ctx->block; node; node = node->parent) {
		if (strncmp(node->name, MUNTI_PREFIX, strlen(MUNTI_PREFIX)))
			continue;
		stem = arbo_child(node, "stem");
		if (stem && stem->nr_values)
			return BAZO_LIST_FIRST_ENTRY(&stem->values,
						     struct arbo_line,
						     link)->file->name;
	}
	return ctx->file->name;
}

/*
 * The lookup function. All values are in the files. When they have no `S` or
 * no `O`, munti gives it: `S` is the directory of the file, and `O` is `build`.
 */
static int lookup(const struct arbo_ctx *ctx, const char *name,
		  struct bazo_svec *value, void *data)
{
	struct munti *m = data;
	int err;

	set_last(m, ctx);
	err = arbo_lookup_default(ctx, name, value);
	if (err == ARBO_ENOENT && !strcmp(name, "S"))
		err = push_dir(value, get_file_name(ctx));
	else if (err == ARBO_ENOENT && !strcmp(name, "O"))
		err = bazo_svec_push(value, "build");
	/* An error is in a line that arbo evaluated for this value. */
	if (err != ARBO_EDATA)
		set_last(m, ctx);
	return err;
}

/* Does a message start with the place of the last line? */
static int is_at_last(const struct munti *m, const char *msg)
{
	size_t len;

	if (!m->last || !m->last_file)
		return 0;
	len = strlen(m->last_file->name);
	return !strncmp(msg, m->last_file->name, len) && msg[len] == ':' &&
	       strtoul(msg + len + 1, NULL, 10) == m->last_line;
}

int munti_eval(struct munti *m)
{
	static const char state[] = MUNTI_PREFIX "state";
	struct arbo_ctx ctx = ARBO_CTX_INIT(lookup, m, m->msg);
	size_t len = m->msg ? m->msg->len : 0;
	const struct arbo_line *line;
	int err;

	/* The state file is in the `O` of the root. arbo gives its path. */
	err = arbo_set_value(m->tree, state, "${O}/munti.state", "munti", 0);
	if (!err)
		err = arbo_eval_nodes(m->tree, &ctx, &m->final);
	if (err == ARBO_EDATA && m->msg && is_at_last(m, m->msg->buf + len))
		return munti_error_for(m, err, m->last);
	if (err)
		return err;
	line = BAZO_LIST_FIRST_ENTRY(&arbo_child(m->final, state)->values,
				     struct arbo_line, link);
	m->state_path = line->words[0];
	return 0;
}
