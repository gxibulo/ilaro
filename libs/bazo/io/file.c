#include <errno.h>
#include <stdio.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/path/path.h"
#include "bazo/sbuf/sbuf.h"

int bazo_read_stream(FILE *fp, struct bazo_sbuf *sb)
{
	size_t len = sb->len;
	size_t n;
	int err;

	errno = 0;
	do {
		err = bazo_sbuf_grow(sb, 8192);
		if (err)
			break;
		n = fread(sb->buf + sb->len, 1, sb->alloc - sb->len - 1, fp);
		sb->len += n;
	} while (n);
	if (!err && ferror(fp))
		err = bazo_error_from_errno(errno);
	bazo_sbuf_setlen(sb, err ? len : sb->len);
	return err;
}

int bazo_read_file(const char *path, struct bazo_sbuf *sb)
{
	FILE *fp;
	int err = bazo_fopen(&fp, path, "r");

	if (err)
		return err;
	err = bazo_read_stream(fp, sb);
	fclose(fp);
	return err;
}

int bazo_write_file(const char *path, const void *buf, size_t len)
{
	FILE *fp;
	int err = bazo_fopen(&fp, path, "w");

	if (err)
		return err;
	errno = 0;
	if (len && fwrite(buf, 1, len, fp) != len)
		err = bazo_error_from_errno(errno);
	/* The last bytes are written here, so this can fail too. */
	if (fclose(fp) && !err)
		err = bazo_error_from_errno(errno);
	return err;
}

int bazo_mkdirs(const char *path)
{
	size_t len = bazo_path_dir_len(path);
	struct bazo_sbuf dir = BAZO_SBUF_INIT;
	struct bazo_stat st;
	int err;

	if (!path[0])
		return 0;
	err = bazo_mkdir(path);
	/* A parent is missing. A root has none, and its len is all of path. */
	if (err == BAZO_ENOENT && path[len]) {
		err = bazo_sbuf_add(&dir, path, len);
		if (!err)
			err = bazo_mkdirs(dir.buf);
		bazo_sbuf_release(&dir);
		if (err)
			return err == BAZO_EEXIST ? BAZO_ENOTDIR : err;
		err = bazo_mkdir(path);
	}
	/*
	 * The directory can exist already. The code is not always BAZO_EEXIST
	 * then, because a system can give BAZO_EACCES or BAZO_EROFS first.
	 */
	if (err && !bazo_stat(path, &st) && st.type == BAZO_STAT_DIR)
		return 0;
	return err;
}
