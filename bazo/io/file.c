#include <errno.h>
#include <stdio.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"

int bazo_read_file(const char *path, struct bazo_sbuf *sb)
{
	size_t len = sb->len;
	size_t n;
	FILE *fp;
	int err = bazo_fopen(&fp, path, "r");

	if (err)
		return err;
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
	fclose(fp);
	if (err) {
		bazo_sbuf_setlen(sb, len);
		return err;
	}
	sb->buf[sb->len] = '\0';
	return 0;
}
