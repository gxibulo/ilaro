/*
 * The state file. It has what munti must know about the last build:
 *
 *   munti 1
 *   f log/include/log.h
 *   f log/log.c
 *   x build/log/log.o
 *   o 8c5f3a1b2d4e6f70 1766900000 123456789 2 2 1 build/log/log.o
 *
 * An `f` line has the name of a header file. The first one has the number 1.
 * An `o` line has the record of a target: the hash of its commands, its time
 * in seconds and nanoseconds, the number of its header files, their numbers,
 * and its path. An `x` line has the path of a target whose record does not
 * count any more, because its commands start now.
 *
 * The last line of a path counts. So the commands run again when they fail,
 * or when munti is killed. The names of the header files are in front of the
 * `o` line, so no record is there without them.
 */
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/path/path.h"
#include "bazo/pool/pool.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/smap/smap.h"
#include "munti/internal.h"
#include "munti/munti.h"

/* The first line. It changes with the format, so an old file is not read. */
#define FIRST_LINE "munti 1\n"

/* Read a number after a space. 0 when there is none. */
static size_t read_nr(char **p)
{
	size_t nr = 0;

	if (**p == ' ')
		++*p;
	for (; **p >= '0' && **p <= '9'; ++*p)
		nr = 10 * nr + (size_t)(**p - '0');
	return nr;
}

/* Read the record in an `o` line. A line with an error gives no record. */
static int read_record(struct munti *m, char *p, struct munti_file **names,
		       size_t nr_names)
{
	struct munti_record *r = bazo_pool_calloc(&m->pool, 1, sizeof(*r));
	struct munti_file *f;
	size_t nr;
	size_t i;

	if (!r)
		return MUNTI_ENOMEM;
	r->hash = strtoull(p, &p, 16);
	r->time.sec = strtoll(p, &p, 10);
	r->time.nsec = strtol(p, &p, 10);
	r->headers.nr = read_nr(&p);
	if (r->headers.nr > strlen(p))
		return 0;
	r->headers.v = bazo_pool_calloc(&m->pool, r->headers.nr,
					sizeof(*r->headers.v));
	if (!r->headers.v)
		return MUNTI_ENOMEM;
	for (i = 0; i < r->headers.nr; i++) {
		nr = read_nr(&p);
		if (!nr || nr > nr_names)
			return 0;
		r->headers.v[i] = names[nr - 1];
	}
	if (*p != ' ')
		return 0;
	f = munti_get_file(m, p + 1);
	if (!f)
		return MUNTI_ENOMEM;
	f->record = r;
	return 0;
}

int munti_read_state(struct munti *m)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	struct munti_file **names = NULL;
	struct munti_file *f;
	size_t alloc = 0;
	size_t nr = 0;
	char *end;
	char *p;
	int err;

	err = bazo_read_file(m->state_path, &sb);
	/* Without a state file, all commands run again. */
	if (err || strncmp(sb.buf, FIRST_LINE, strlen(FIRST_LINE))) {
		bazo_sbuf_release(&sb);
		return err == MUNTI_ENOMEM ? err : 0;
	}
	for (p = sb.buf; !err && (end = strchr(p, '\n')); p = end + 1) {
		*end = '\0';
		if (!strncmp(p, "o ", 2)) {
			err = read_record(m, p + 2, names, nr);
			continue;
		}
		if (strncmp(p, "f ", 2) && strncmp(p, "x ", 2))
			continue;
		f = munti_get_file(m, p + 2);
		err = f ? 0 : MUNTI_ENOMEM;
		if (!err && *p == 'x')
			f->record = NULL;
		else if (!err && !(err = BAZO_ALLOC_GROW(names, nr + 1, alloc)))
			names[nr++] = f;
	}
	free(names);
	bazo_sbuf_release(&sb);
	return err;
}

/* Add a space and a number. This is faster than bazo_sbuf_addf(). */
static int put_nr(struct bazo_sbuf *sb, size_t nr)
{
	char s[24];
	char *p = s + sizeof(s);

	do
		*--p = (char)('0' + nr % 10);
	while (nr /= 10);
	*--p = ' ';
	return bazo_sbuf_add(sb, p, (size_t)(s + sizeof(s) - p));
}

/* Add the `o` line of a file, after the names that the file does not have. */
static int put_record(struct munti *m, const struct munti_file *f,
		      struct bazo_sbuf *sb)
{
	const struct munti_record *r = f->record;
	struct munti_file *h;
	size_t i;
	int err;

	for (i = 0; i < r->headers.nr; i++) {
		h = r->headers.v[i];
		if (h->nr)
			continue;
		h->nr = ++m->nr_names;
		if ((err = bazo_sbuf_addstr(sb, "f ")) ||
		    (err = bazo_sbuf_addstr(sb, h->path)) ||
		    (err = bazo_sbuf_addch(sb, '\n')))
			return err;
	}
	if ((err = bazo_sbuf_addf(sb, "o %" PRIx64 " %" PRId64 " %ld", r->hash,
				  r->time.sec, r->time.nsec)) ||
	    (err = put_nr(sb, r->headers.nr)))
		return err;
	for (i = 0; i < r->headers.nr; i++) {
		err = put_nr(sb, r->headers.v[i]->nr);
		if (err)
			return err;
	}
	if ((err = bazo_sbuf_addch(sb, ' ')) ||
	    (err = bazo_sbuf_addstr(sb, f->path)))
		return err;
	return bazo_sbuf_addch(sb, '\n');
}

/* Write the records of the last build to a new state file, and open it. */
static int open_state(struct munti *m)
{
	struct bazo_sbuf dir = BAZO_SBUF_INIT;
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	const struct munti_file *f;
	const char *key;
	size_t cursor = 0;
	void *val;
	int err;

	err = bazo_sbuf_add(&dir, m->state_path,
			    bazo_path_dir_len(m->state_path));
	if (!err)
		err = bazo_mkdirs(dir.buf);
	if (!err)
		err = bazo_sbuf_addstr(&sb, FIRST_LINE);
	while (!err && bazo_smap_iter(&m->files, &cursor, &key, &val)) {
		f = val;
		if (f->record)
			err = put_record(m, f, &sb);
	}
	if (!err)
		err = bazo_write_file(m->state_path, sb.buf, sb.len);
	if (!err)
		err = bazo_fopen(&m->state, m->state_path, "a");
	bazo_sbuf_release(&dir);
	bazo_sbuf_release(&sb);
	return err;
}

/* Write text to the state file now, and not later from a buffer. */
static int write_text(struct munti *m, const char *text)
{
	int err = bazo_fputs(m->state, text);

	if (!err && fflush(m->state))
		err = bazo_error_from_errno(errno);
	return err;
}

/* Get the time of now, from the clock of the file system. */
static int get_now(struct munti *m, struct bazo_time *now)
{
	struct bazo_stat st;
	int err = write_text(m, "\n");

	if (!err)
		err = bazo_stat(m->state_path, &st);
	if (!err)
		*now = st.mtime;
	return err;
}

/* Release the buffer, and write the message of an error. */
static int end_write(struct munti *m, struct bazo_sbuf *sb, int err)
{
	bazo_sbuf_release(sb);
	if (err && err != MUNTI_ENOMEM)
		return munti_error(m, err, "cannot write '%s': %s",
				   m->state_path, munti_strerror(err));
	return err;
}

int munti_drop_record(struct munti *m, struct munti_file *f)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int err = 0;

	if (!f->record)
		return 0;
	f->record = NULL;
	if (!m->state)
		err = open_state(m);
	if (!err)
		err = bazo_sbuf_addf(&sb, "x %s\n", f->path);
	if (!err)
		err = write_text(m, sb.buf);
	return end_write(m, &sb, err);
}

int munti_write_record(struct munti *m, struct munti_file *f,
		       struct munti_record *r)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int err = 0;

	if (!m->state)
		err = open_state(m);
	/* A directory gets the time of now, see munti_stat(). */
	if (!err && f->is_dir)
		err = get_now(m, &f->time);
	if (!err) {
		r->time = f->time;
		f->record = r;
		err = put_record(m, f, &sb);
	}
	if (!err)
		err = write_text(m, sb.buf);
	return end_write(m, &sb, err);
}
