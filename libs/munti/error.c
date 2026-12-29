#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>

#include "arbo/arbo.h"
#include "bazo/list/list.h"
#include "bazo/sbuf/sbuf.h"
#include "munti/internal.h"
#include "munti/munti.h"

const char *munti_strerror(int err)
{
	if (err == MUNTI_ECMD)
		return "Command failed";
	return arbo_strerror(err);
}

int munti_error(struct munti *m, int err, const char *fmt, ...)
{
	va_list ap;
	int bad;

	if (!m->msg)
		return err;
	va_start(ap, fmt);
	bad = bazo_sbuf_vaddf(m->msg, fmt, ap);
	va_end(ap);
	return bad ? bad : err;
}

int munti_error_for(struct munti *m, int err, const struct arbo_node *node)
{
	const struct arbo_node *stem = arbo_child(node, "stem");
	const struct arbo_line *line;
	int bad;

	if (!m->msg || !node->parent)
		return err;
	if ((bad = bazo_sbuf_addstr(m->msg, "\n  for '")) ||
	    (bad = arbo_path(node, m->msg)) ||
	    (bad = bazo_sbuf_addch(m->msg, '\'')))
		return bad;
	if (!stem || !stem->nr_values)
		return err;
	line = BAZO_LIST_FIRST_ENTRY(&stem->values, struct arbo_line, link);
	return munti_error(m, err, " from %s:%" PRIuMAX, line->file->name,
			   (uintmax_t)line->lineno);
}

int munti_error_at(struct munti *m, int err, const struct arbo_node *node,
		   const struct arbo_line *line, const char *fmt, ...)
{
	struct arbo_ctx ctx = ARBO_CTX_INIT(NULL, NULL, m->msg);
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	va_list ap;
	int bad;

	va_start(ap, fmt);
	bad = bazo_sbuf_vaddf(&text, fmt, ap);
	va_end(ap);
	/* arbo writes the place of a context. Here, this is the line. */
	ctx.file = line->file;
	ctx.lineno = line->lineno;
	if (!bad) {
		bad = arbo_error(&ctx, "%s", text.buf);
		if (bad == ARBO_EDATA)
			bad = 0;
	}
	bazo_sbuf_release(&text);
	return bad ? bad : munti_error_for(m, err, node);
}
