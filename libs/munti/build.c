/* The steps of a build. */
#include <stdio.h>
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/pool/pool.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"
#include "munti/internal.h"
#include "munti/munti.h"

static const struct munti_opts no_opts = MUNTI_OPTS_INIT;

/* Build the targets in the items of a project file. */
static int build(struct munti *m, const struct arbo_item *items)
{
	int err;

	/* 1. The node tree has the lines of all files. */
	if ((err = arbo_expand_items(items, NULL, &m->tree, m->msg)) ||
	    (err = munti_set_values(m)) ||
	    /* 2. It gets a rule for each file that a stem rule makes. */
	    (err = munti_add_rules(m)) ||
	    /* 3. The final tree has all values. */
	    (err = munti_eval(m)) ||
	    /* 4. The build graph is made from the final tree. */
	    (err = munti_find_rules(m)) ||
	    (err = munti_read_state(m)) ||
	    (err = munti_plan(m)))
		return err;
	return munti_run(m);
}

int munti_build_text(const char *name, const char *buf, size_t len,
		     const struct munti_opts *opts, struct bazo_sbuf *msg)
{
	size_t msg_len = msg ? msg->len : 0;
	struct arbo_item *items = NULL;
	struct munti m;
	int err;

	memset(&m, 0, sizeof(m));
	m.opts = opts ? opts : &no_opts;
	m.msg = msg;
	bazo_pool_init(&m.pool);
	bazo_smap_init(&m.files);
	bazo_list_init(&m.rules);
	bazo_list_init(&m.plan);
	err = arbo_parse_text(name, buf, len, NULL, &items, msg);
	if (!err)
		err = build(&m, items);
	if (m.state)
		fclose(m.state);
	arbo_free_items(items);
	arbo_free_nodes(m.tree);
	arbo_free_nodes(m.final);
	bazo_smap_release(&m.files);
	bazo_pool_release(&m.pool);
	/* The message can have a part of its text when memory runs out. */
	if (err == MUNTI_ENOMEM && msg)
		bazo_sbuf_setlen(msg, msg_len);
	return err;
}

int munti_build_file(const char *path, const struct munti_opts *opts,
		     struct bazo_sbuf *msg)
{
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	int err = bazo_read_file(path, &text);
	int bad = 0;

	if (!err)
		err = munti_build_text(path, text.buf, text.len, opts, msg);
	else if (err != MUNTI_ENOMEM && msg)
		bad = bazo_sbuf_addf(msg, "cannot read '%s': %s", path,
				     munti_strerror(err));
	bazo_sbuf_release(&text);
	return bad ? bad : err;
}
