#include <string.h>

#include "arbo/arbo.h"
#include "arbo/internal.h"
#include "bazo/io/io.h"
#include "bazo/path/path.h"
#include "bazo/sbuf/sbuf.h"

/* Get `path` from a directory, which is the first len bytes of dir. */
static int path_from(const char *dir, size_t len, const char *path,
		     struct bazo_sbuf *name)
{
	int err;

	bazo_sbuf_setlen(name, 0);
	if ((err = bazo_sbuf_add(name, dir, len)) ||
	    (err = bazo_path_join(name, path)))
		return err;
	bazo_path_normalize(name);
	return 0;
}

int arbo_include_name(const struct arbo_item *file, const char *path,
		      struct bazo_sbuf *name)
{
	return path_from(file->name, bazo_path_dir_len(file->name), path,
			 name);
}

int arbo_include_read(const struct arbo_item *file, const char *path,
		      const char *const *dirs, struct bazo_sbuf *name,
		      struct bazo_sbuf *text)
{
	int err;

	err = arbo_include_name(file, path, name);
	if (!err)
		err = bazo_read_file(name->buf, text);
	/* The next directory, when this one does not have the file. */
	for (; dirs && *dirs && (err == ARBO_ENOENT || err == ARBO_ENOTDIR);
	     dirs++) {
		err = path_from(*dirs, strlen(*dirs), path, name);
		if (!err)
			err = bazo_read_file(name->buf, text);
	}
	return err;
}

int arbo_parse_file(struct arbo *t, const char *path,
		    const char *const *dirs, struct bazo_sbuf *msg)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int err;

	err = bazo_read_file(path, &sb);
	if (!err)
		err = arbo_parse(t, path, sb.buf, sb.len, dirs, msg);
	bazo_sbuf_release(&sb);
	return err;
}

int arbo_write_file(const struct arbo_item *file, const char *path)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int err;

	if (file->kind != ARBO_FILE)
		return ARBO_EINVAL;
	err = arbo_write(file, &sb);
	if (!err)
		err = bazo_write_file(path, sb.buf, sb.len);
	bazo_sbuf_release(&sb);
	return err;
}
