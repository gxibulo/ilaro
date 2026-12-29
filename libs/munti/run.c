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

/**
 * struct job - A rule whose commands run, one after the other.
 * @is_running: 1 while a command runs. When it is 0, the job is free.
 * @rule:       The rule.
 * @cmd:        Its commands.
 * @hash:       The hash of the commands.
 * @depfiles:   Its depfiles.
 * @line:       The line with the command that runs, or that ran last.
 */
struct job {
	int is_running;
	struct munti_rule *rule;
	const struct arbo_node *cmd;
	uint64_t hash;
	struct munti_files depfiles;
	const struct arbo_line *line;
};

/**
 * struct run - The commands that run, and the rules that can start.
 * @m:          The build.
 * @err:        The first error, or 0.
 * @jobs:       The jobs.
 * @procs:      The programs of the jobs.
 * @nr:         Number of elements in @jobs and in @procs.
 * @nr_running: Number of jobs with a command that runs.
 * @waiting:    The rules that must wait for other rules, in the order of the
 *              plan.
 * @ready:      The rules that had to wait and can start now.
 * @has_run:    1 when a rule was not up to date.
 */
struct run {
	struct munti *m;
	int err;
	struct job *jobs;
	struct bazo_proc *procs;
	size_t nr;
	size_t nr_running;
	struct bazo_list waiting;
	struct bazo_list ready;
	int has_run;
};

/* Save what the commands of a job made. */
static int save(struct munti *m, const struct job *job)
{
	const struct munti_rule *rule = job->rule;
	struct munti_files headers = { NULL, 0 };
	struct munti_record *r;
	struct munti_file *f;
	size_t i;
	int err = 0;

	if (rule->tgt.nr)
		err = read_headers(m, rule, job->line, &job->depfiles,
				   &headers);
	for (i = 0; !err && i < rule->tgt.nr; i++) {
		f = rule->tgt.v[i];
		f->is_known = 0;
		if (munti_stat(f))
			return munti_error_at(m, MUNTI_ECMD, rule->node,
					      job->line,
					      "the command did not make '%s'",
					      f->path);
		f->is_new = 1;
		r = bazo_pool_calloc(&m->pool, 1, sizeof(*r));
		if (!r)
			return MUNTI_ENOMEM;
		r->hash = job->hash;
		r->headers = headers;
		err = munti_write_record(m, f, r);
	}
	return err;
}

/* A rule has ended. So the rules that waited only for it can start. */
static void end_rule(struct run *r, const struct munti_rule *rule)
{
	struct munti_use *use;

	BAZO_LIST_FOR_EACH_ENTRY(use, &rule->users, struct munti_use, link) {
		if (!--use->rule->nr_needs && use->rule->is_waiting) {
			bazo_list_del(&use->rule->planned);
			bazo_list_add_tail(&use->rule->planned, &r->ready);
		}
	}
}

/* Start the command in the line of job i. */
static int start_command(struct run *r, size_t i)
{
	struct job *job = &r->jobs[i];
	int err = print_command(r->m, job->line);

	if (err)
		return err;
	r->procs[i].argv = job->line->words;
	err = bazo_proc_start(&r->procs[i]);
	if (err == MUNTI_ENOMEM)
		return err;
	if (err)
		return munti_error_at(r->m, MUNTI_ECMD, job->rule->node,
				      job->line, "cannot run '%s': %s",
				      job->line->words[0], munti_strerror(err));
	job->is_running = 1;
	r->nr_running++;
	return 0;
}

/*
 * Start the command after the one in the line of job i, or the first one.
 * When there is no other one, the rule ends.
 */
static int next_command(struct run *r, size_t i)
{
	struct job *job = &r->jobs[i];
	const struct arbo_line *next;
	int err;

	for (;;) {
		next = job->line ?
		       BAZO_LIST_NEXT_ENTRY(job->line, &job->cmd->values,
					    struct arbo_line, link) :
		       BAZO_LIST_FIRST_ENTRY(&job->cmd->values,
					     struct arbo_line, link);
		if (!next)
			break;
		job->line = next;
		/* After an error, no new command starts. */
		if (next->nr_words)
			return r->err ? 0 : start_command(r, i);
	}
	err = save(r->m, job);
	if (!err)
		end_rule(r, job->rule);
	return err;
}

/* Start the commands of a rule, when it is not up to date. */
static int start_rule(struct run *r, struct munti_rule *rule)
{
	struct munti *m = r->m;
	struct job job = { 0 };
	size_t i;
	size_t k;
	int err;

	job.rule = rule;
	job.cmd = arbo_child(rule->node, "cmd");
	if (job.cmd && job.cmd->nr_values)
		job.hash = hash_commands(job.cmd);
	if (!job.cmd || !job.cmd->nr_values || is_done(rule, job.hash)) {
		end_rule(r, rule);
		return 0;
	}
	r->has_run = 1;
	err = munti_get_files(m, rule->node, "depfile", &job.depfiles);
	for (i = 0; !err && i < rule->tgt.nr; i++)
		err = munti_drop_record(m, rule->tgt.v[i]);
	for (i = 0; !err && i < rule->tgt.nr; i++)
		err = prepare(m, rule->tgt.v[i]->path);
	for (i = 0; !err && i < job.depfiles.nr; i++)
		err = prepare(m, job.depfiles.v[i]->path);
	if (err)
		return err;
	for (k = 0; r->jobs[k].is_running; k++)
		;
	r->jobs[k] = job;
	return next_command(r, k);
}

/* Get the next rule that can start, or NULL. */
static struct munti_rule *next_rule(struct run *r)
{
	struct munti_rule *rule;

	/* These are earlier in the plan. */
	rule = BAZO_LIST_FIRST_ENTRY(&r->ready, struct munti_rule, planned);
	if (rule) {
		bazo_list_del(&rule->planned);
		return rule;
	}
	while (!bazo_list_empty(&r->m->plan)) {
		rule = BAZO_LIST_FIRST_ENTRY(&r->m->plan, struct munti_rule,
					     planned);
		bazo_list_del(&rule->planned);
		if (!rule->nr_needs)
			return rule;
		rule->is_waiting = 1;
		bazo_list_add_tail(&rule->planned, &r->waiting);
	}
	if (r->nr_running)
		return NULL;
	/*
	 * Rules wait, but nothing runs. So names of header files from the last
	 * build made a loop. The files in the `dep` of the first rule are made.
	 */
	rule = BAZO_LIST_FIRST_ENTRY(&r->waiting, struct munti_rule, planned);
	if (rule) {
		rule->is_waiting = 0;
		bazo_list_del(&rule->planned);
	}
	return rule;
}

/* Wait until a command has ended, and go on with its rule. */
static int wait_command(struct run *r)
{
	struct job *job;
	size_t i;
	int status;
	int err = bazo_proc_wait_any(r->procs, r->nr, &i, &status);

	job = &r->jobs[i];
	job->is_running = 0;
	r->nr_running--;
	if (err)
		return munti_error_at(r->m, MUNTI_ECMD, job->rule->node,
				      job->line, "cannot run '%s': %s",
				      job->line->words[0], munti_strerror(err));
	if (status)
		return munti_error_at(r->m, MUNTI_ECMD, job->rule->node,
				      job->line, "'%s' failed with status %d",
				      job->line->words[0], status);
	return next_command(r, i);
}

/* Remember the first error. The ones after it get no message. */
static void keep_error(struct run *r, int err)
{
	if (err && !r->err) {
		r->err = err;
		r->m->msg = NULL;
	}
}

int munti_run(struct munti *m)
{
	struct run r = { 0 };
	struct munti_rule *rule;

	r.m = m;
	r.nr = m->opts->jobs ? m->opts->jobs : bazo_proc_nr_cpus();
	r.jobs = bazo_pool_calloc(&m->pool, r.nr, sizeof(*r.jobs));
	r.procs = bazo_pool_calloc(&m->pool, r.nr, sizeof(*r.procs));
	if (!r.jobs || !r.procs)
		return MUNTI_ENOMEM;
	bazo_list_init(&r.waiting);
	bazo_list_init(&r.ready);
	for (;;) {
		while (!r.err && r.nr_running < r.nr &&
		       (rule = next_rule(&r)))
			keep_error(&r, start_rule(&r, rule));
		if (!r.nr_running)
			break;
		keep_error(&r, wait_command(&r));
	}
	if (!r.err && !r.has_run && m->opts->out)
		bazo_fputs(m->opts->out, "munti: nothing to do\n");
	return r.err;
}
