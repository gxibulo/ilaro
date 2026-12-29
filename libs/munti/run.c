/* Run the commands of the rules that are not up to date. */
#include <stdint.h>
#include <string.h>

#include "arbo/arbo.h"
#include "bazo/io/io.h"
#include "bazo/list/list.h"
#include "bazo/path/path.h"
#include "bazo/pool/pool.h"
#include "bazo/proc/proc.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/internal.h"
#include "munti/munti.h"

/* The numbers of the hash FNV-1a with 64 bits. */
#define START 14695981039346656037u
#define PRIME 1099511628211u

/* Add a string and its 0 byte to a hash. */
static uint64_t add_hash(uint64_t hash, const char *s)
{
	do
		hash = (hash ^ (unsigned char)*s) * PRIME;
	while (*s++);
	return hash;
}

/* The hash of the commands of a rule. */
static uint64_t hash_commands(const struct arbo_node *cmd)
{
	const struct arbo_line *line;
	uint64_t hash = START;
	size_t i;

	ARBO_FOR_EACH_VALUE(line, cmd) {
		/* So `a b` is not the same as `a` and `b` in two lines. */
		hash = (hash ^ line->nr_words) * PRIME;
		for (i = 0; i < line->nr_words; i++)
			hash = add_hash(hash, line->words[i]);
	}
	return hash;
}

static int is_newer(const struct bazo_time *a, const struct bazo_time *b)
{
	return a->sec != b->sec ? a->sec > b->sec : a->nsec > b->nsec;
}

/*
 * Is one of the files newer than a time, or is it not there? A file that was
 * made in this build is always newer. Its time can be older, for example
 * after `cp -p`, or the same when the build is fast.
 */
static int has_newer(const struct munti_files *files,
		     const struct bazo_time *time)
{
	size_t i;

	for (i = 0; i < files->nr; i++)
		if (files->v[i]->is_new || munti_stat(files->v[i]) ||
		    is_newer(&files->v[i]->time, time))
			return 1;
	return 0;
}

/* Are the files of a rule up to date? Its commands have this hash. */
static int is_done(const struct munti_rule *rule, uint64_t hash)
{
	const struct munti_record *r = NULL;
	struct bazo_time oldest = { INT64_MAX, 0 };
	struct munti_file *f;
	size_t i;

	for (i = 0; i < rule->tgt.nr; i++) {
		f = rule->tgt.v[i];
		r = f->record;
		/* The time is another one when another program changed it. */
		if (munti_stat(f) || !r || r->hash != hash ||
		    r->time.sec != f->time.sec || r->time.nsec != f->time.nsec)
			return 0;
		if (is_newer(&oldest, &f->time))
			oldest = f->time;
	}
	/* A rule without a target is never up to date. */
	return r && !has_newer(&rule->dep, &oldest) &&
	       !has_newer(&r->headers, &oldest);
}

/* Remove an old file, and make its directory when it is not there. */
static int prepare(struct munti *m, const char *path)
{
	struct bazo_sbuf dir = BAZO_SBUF_INIT;
	int err;

	err = bazo_sbuf_add(&dir, path, bazo_path_dir_len(path));
	if (!err)
		err = bazo_mkdirs(dir.buf);
	if (err && err != MUNTI_ENOMEM)
		err = munti_error(m, err, "cannot make the directory '%s': %s",
				  dir.buf, munti_strerror(err));
	bazo_sbuf_release(&dir);
	if (err)
		return err;
	/* A directory with files in it stays. */
	err = bazo_remove(path);
	if (!err || err == MUNTI_ENOENT || err == MUNTI_ENOTEMPTY)
		return 0;
	return munti_error(m, err, "cannot remove '%s': %s", path,
			   munti_strerror(err));
}

/* Write a word as it is written in a shell. */
static int put_word(struct bazo_sbuf *sb, const char *word)
{
	static const char plain[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
				    "abcdefghijklmnopqrstuvwxyz0123456789"
				    "_@%+=:,./-";
	int err;

	if (*word && !word[strspn(word, plain)])
		return bazo_sbuf_addstr(sb, word);
	err = bazo_sbuf_addch(sb, '\'');
	for (; !err && *word; word++)
		err = *word == '\'' ? bazo_sbuf_addstr(sb, "'\\''") :
				      bazo_sbuf_addch(sb, *word);
	return err ? err : bazo_sbuf_addch(sb, '\'');
}

/* Write a command to the stream of the options. */
static int print_command(const struct munti *m, const struct arbo_line *line)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t i;
	int err = 0;

	if (!m->opts->out)
		return 0;
	for (i = 0; !err && i < line->nr_words; i++) {
		err = put_word(&sb, line->words[i]);
		if (!err)
			err = bazo_sbuf_addch(&sb, i + 1 < line->nr_words ?
						   ' ' : '\n');
	}
	if (!err)
		bazo_fputs(m->opts->out, sb.buf);
	fflush(m->opts->out);
	bazo_sbuf_release(&sb);
	return err;
}

/* Run the command in a line of a rule. */
static int run_command(struct munti *m, const struct munti_rule *rule,
		       const struct arbo_line *line)
{
	struct bazo_proc proc = BAZO_PROC_INIT;
	int status;
	int err;

	if (!line->nr_words)
		return 0;
	err = print_command(m, line);
	if (err)
		return err;
	proc.argv = line->words;
	err = bazo_proc_run(&proc, &status);
	if (err == MUNTI_ENOMEM)
		return err;
	if (err)
		return munti_error_at(m, MUNTI_ECMD, rule->node, line,
				      "cannot run '%s': %s", line->words[0],
				      munti_strerror(err));
	if (status)
		return munti_error_at(m, MUNTI_ECMD, rule->node, line,
				      "'%s' failed with status %d",
				      line->words[0], status);
	return 0;
}

/* Read the names in the depfiles of a rule, whose last command is `line`. */
static int read_headers(struct munti *m, const struct munti_rule *rule,
			const struct arbo_line *line,
			const struct munti_files *depfiles,
			struct munti_files *headers)
{
	struct bazo_svec names = BAZO_SVEC_INIT;
	size_t i;
	int err = 0;

	for (i = 0; !err && i < depfiles->nr; i++) {
		err = munti_read_depfile(depfiles->v[i]->path, &names);
		if (err && err != MUNTI_ENOMEM)
			err = munti_error_at(m, MUNTI_ECMD, rule->node, line,
					     "cannot read '%s': %s",
					     depfiles->v[i]->path,
					     munti_strerror(err));
	}
	if (!err) {
		headers->v = bazo_pool_calloc(&m->pool, names.nr,
					      sizeof(*headers->v));
		if (!headers->v)
			err = MUNTI_ENOMEM;
	}
	for (i = 0; !err && i < names.nr; i++) {
		headers->v[headers->nr] = munti_get_file(m, names.v[i]);
		if (!headers->v[headers->nr++])
			err = MUNTI_ENOMEM;
	}
	bazo_svec_release(&names);
	return err;
}

/* Run the commands of a rule, and save what they made. */
static int run_rule(struct munti *m, const struct munti_rule *rule,
		    const struct arbo_node *cmd, uint64_t hash)
{
	struct munti_files depfiles = { NULL, 0 };
	struct munti_files headers = { NULL, 0 };
	const struct arbo_line *line;
	const struct arbo_line *last = NULL;
	struct munti_record *r;
	struct munti_file *f;
	size_t i;
	int err;

	err = munti_get_files(m, rule->node, "depfile", &depfiles);
	for (i = 0; !err && i < rule->tgt.nr; i++)
		err = munti_drop_record(m, rule->tgt.v[i]);
	for (i = 0; !err && i < rule->tgt.nr; i++)
		err = prepare(m, rule->tgt.v[i]->path);
	for (i = 0; !err && i < depfiles.nr; i++)
		err = prepare(m, depfiles.v[i]->path);
	if (err)
		return err;
	ARBO_FOR_EACH_VALUE(line, cmd) {
		err = run_command(m, rule, line);
		if (err)
			return err;
		last = line;
	}
	if (rule->tgt.nr)
		err = read_headers(m, rule, last, &depfiles, &headers);
	for (i = 0; !err && i < rule->tgt.nr; i++) {
		f = rule->tgt.v[i];
		f->is_known = 0;
		if (munti_stat(f))
			return munti_error_at(m, MUNTI_ECMD, rule->node, last,
					      "the command did not make '%s'",
					      f->path);
		f->is_new = 1;
		r = bazo_pool_calloc(&m->pool, 1, sizeof(*r));
		if (!r)
			return MUNTI_ENOMEM;
		r->hash = hash;
		r->headers = headers;
		err = munti_write_record(m, f, r);
	}
	return err;
}

int munti_run(struct munti *m)
{
	const struct arbo_node *cmd;
	struct munti_rule *rule;
	uint64_t hash;
	size_t nr = 0;
	int err;

	BAZO_LIST_FOR_EACH_ENTRY(rule, &m->plan, struct munti_rule, planned) {
		cmd = arbo_child(rule->node, "cmd");
		if (!cmd || !cmd->nr_values)
			continue;
		hash = hash_commands(cmd);
		if (is_done(rule, hash))
			continue;
		err = run_rule(m, rule, cmd, hash);
		if (err)
			return err;
		nr++;
	}
	if (!nr && m->opts->out)
		bazo_fputs(m->opts->out, "munti: nothing to do\n");
	return 0;
}
