#include <stdio.h>
#include <string.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/path/path.h"
#include "bazo/proc/internal.h"
#include "bazo/proc/proc.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"

/* Test if a list has an entry for the variable in s. */
static int has_var(const char *const *list, const char *s)
{
	for (; *list; list++)
		if (!bazo_proc_env_cmp(*list, s))
			return 1;
	return 0;
}

/* Make the environment of a program: the one of the caller, with changes. */
static int make_env(struct bazo_svec *env, const char *const *changes)
{
	static const char *const none[] = { NULL };
	struct bazo_svec old = BAZO_SVEC_INIT;
	size_t i;
	int err = bazo_proc_environ(&old);

	if (!changes)
		changes = none;
	for (i = 0; !err && i < old.nr; i++)
		if (!has_var(changes, old.v[i]))
			err = bazo_svec_push(env, old.v[i]);
	/* When a variable is there more than once, the last change wins. */
	for (; !err && *changes; changes++)
		if (strchr(*changes, '=') && !has_var(changes + 1, *changes))
			err = bazo_svec_push(env, *changes);
	bazo_svec_release(&old);
	return err;
}

/* Test if a file is a program. A relative path starts at dir. */
static int is_program(const char *dir, const char *file, int *is)
{
	struct bazo_sbuf full = BAZO_SBUF_INIT;
	struct bazo_stat st;
	int err = dir ? bazo_sbuf_addstr(&full, dir) : 0;

	if (!err)
		err = bazo_path_join(&full, file);
	if (!err)
		err = bazo_stat(full.buf, &st);
	*is = !err && st.type == BAZO_STAT_FILE && bazo_proc_can_run(full.buf);
	bazo_sbuf_release(&full);
	return err == BAZO_ENOMEM ? err : 0;
}

/* Test if sb is the path of a program, and add the ending that it needs. */
static int add_ending(struct bazo_sbuf *sb, const char *dir, int *found)
{
	size_t len = sb->len;
	const char *const *end;
	int err = 0;

	*found = 0;
	for (end = bazo_proc_endings; !err && !*found && *end; end++) {
		bazo_sbuf_setlen(sb, len);
		err = bazo_sbuf_addstr(sb, *end);
		if (!err)
			err = is_program(dir, sb->buf, found);
	}
	return err;
}

/* Get the path of the program file. */
static int find_file(struct bazo_sbuf *sb, const struct bazo_proc *proc,
		     const struct bazo_svec *env)
{
	const char *name = proc->argv[0];
	const char *p = "";
	size_t i;
	size_t n;
	int found;
	int err;

	if (!*name)
		return BAZO_ENOENT;
	if (bazo_path_dir_len(name)) {
		/* When it is not found, spawn gives the right error. */
		err = bazo_sbuf_addstr(sb, name);
		return err ? err : add_ending(sb, proc->dir, &found);
	}
	for (i = 0; i < env->nr; i++) {
		if (!bazo_proc_env_cmp(env->v[i], "PATH")) {
			p = env->v[i] + strlen("PATH");
			p += *p == '=';
			break;
		}
	}
	for (; *p; p += n + (p[n] != '\0')) {
		for (n = 0; p[n] && p[n] != bazo_proc_path_sep; n++)
			;
		/* In a shell, "" means the current directory. Skip it. */
		if (!n)
			continue;
		bazo_sbuf_setlen(sb, 0);
		if ((err = bazo_sbuf_add(sb, p, n)) ||
		    (err = bazo_path_join(sb, name)) ||
		    (err = add_ending(sb, proc->dir, &found)))
			return err;
		if (found)
			return 0;
	}
	return BAZO_ENOENT;
}

int bazo_proc_start(struct bazo_proc *proc)
{
	FILE **std[3] = { &proc->in, &proc->out, &proc->err };
	FILE *ends[3] = { NULL, NULL, NULL };
	struct bazo_proc p = *proc;
	struct bazo_svec env = BAZO_SVEC_INIT;
	struct bazo_sbuf file = BAZO_SBUF_INIT;
	struct bazo_stat st;
	int i;
	int err = 0;

	if (p.id || !p.argv || !p.argv[0] || p.in == BAZO_PROC_STDOUT ||
	    p.out == BAZO_PROC_STDOUT)
		return BAZO_EINVAL;
	/* An empty path is the current directory, as in bazo_mkdirs(). */
	if (p.dir && !p.dir[0])
		p.dir = NULL;
	if (p.dir)
		err = bazo_stat(p.dir, &st);
	/* BAZO_ENOENT is for a program that does not exist. */
	if (err == BAZO_ENOENT)
		err = BAZO_ENOTDIR;
	if (!err)
		err = make_env(&env, p.env);
	if (!err)
		err = find_file(&file, &p, &env);
	if (!err) {
		/* The text of the caller comes before the program's. */
		fflush(stdout);
		fflush(stderr);
		err = bazo_proc_spawn(&p, file.buf, &env, ends, &proc->id);
	}
	for (i = 0; i < 3; i++) {
		if (ends[i] && err) {
			fclose(ends[i]);
		} else if (ends[i]) {
			*std[i] = ends[i];
			proc->pipes |= 1u << i;
		}
	}
	bazo_sbuf_release(&file);
	bazo_svec_release(&env);
	return err;
}

int bazo_proc_wait(struct bazo_proc *proc, int *status)
{
	FILE **std[3] = { &proc->in, &proc->out, &proc->err };
	intptr_t id = proc->id;
	int i;

	if (!id)
		return BAZO_EINVAL;
	for (i = 0; i < 3; i++) {
		if (proc->pipes & 1u << i) {
			if (*std[i])
				fclose(*std[i]);
			*std[i] = BAZO_PROC_PIPE;
		}
	}
	proc->pipes = 0;
	proc->id = 0;
	return bazo_proc_reap(id, status);
}

int bazo_proc_wait_any(struct bazo_proc *procs, size_t nr, size_t *which,
		       int *status)
{
	size_t i;

	for (i = 0; i < nr && !procs[i].id; i++)
		;
	if (i == nr)
		return BAZO_EINVAL;
	*which = bazo_proc_find_ended(procs, nr);
	return bazo_proc_wait(&procs[*which], status);
}

int bazo_proc_run(struct bazo_proc *proc, int *status)
{
	int err;

	if (proc->in == BAZO_PROC_PIPE || proc->out == BAZO_PROC_PIPE ||
	    proc->err == BAZO_PROC_PIPE)
		return BAZO_EINVAL;
	err = bazo_proc_start(proc);
	return err ? err : bazo_proc_wait(proc, status);
}

int bazo_proc_capture(struct bazo_proc *proc, struct bazo_sbuf *sb,
		      int *status)
{
	FILE *out = proc->out;
	size_t len = sb->len;
	int st;
	int err;
	int e;

	if (proc->in == BAZO_PROC_PIPE || proc->err == BAZO_PROC_PIPE)
		return BAZO_EINVAL;
	proc->out = BAZO_PROC_PIPE;
	err = bazo_proc_start(proc);
	if (!err) {
		err = bazo_read_stream(proc->out, sb);
		e = bazo_proc_wait(proc, &st);
		if (!err && e) {
			bazo_sbuf_setlen(sb, len);
			err = e;
		}
		if (!err)
			*status = st;
	}
	proc->out = out;
	return err;
}
