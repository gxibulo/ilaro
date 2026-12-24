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

int arbo_include_find(const struct arbo_item *file, const char *path,
		      const char *const *dirs, struct bazo_sbuf *name,
		      struct bazo_sbuf *id)
{
	int err;

	bazo_sbuf_setlen(id, 0);
	err = arbo_include_name(file, path, name);
	if (!err)
		err = bazo_file_id(name->buf, id);
	/* The next directory, when this one does not have the file. */
	for (; dirs && *dirs && (err == ARBO_ENOENT || err == ARBO_ENOTDIR);
	     dirs++) {
		err = path_from(*dirs, strlen(*dirs), path, name);
		if (!err)
			err = bazo_file_id(name->buf, id);
	}
	return err;
}

int arbo_include_shorten(struct bazo_sbuf *name, const char *id)
{
	struct bazo_sbuf path = BAZO_SBUF_INIT;
	struct bazo_sbuf path_id = BAZO_SBUF_INIT;
	int err;

	/* Most names have no ".." after another name. */
	if (!strstr(name->buf, "/.."))
		return 0;
	err = bazo_sbuf_add(&path, name->buf, name->len);
	if (!err) {
		bazo_path_shorten(&path);
		err = bazo_file_id(path.buf, &path_id);
	}
	/* After a symbolic link, it can be another file, or no file. */
	if (!err && !strcmp(path_id.buf, id)) {
		bazo_sbuf_setlen(name, 0);
		err = bazo_sbuf_add(name, path.buf, path.len);
	}
	bazo_sbuf_release(&path);
	bazo_sbuf_release(&path_id);
	return err == ARBO_ENOMEM ? err : 0;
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
