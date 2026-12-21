#include "arbo/arbo.h"
#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"

int arbo_parse_file(struct arbo *t, const char *path, struct bazo_sbuf *msg)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int err;

	err = bazo_read_file(path, &sb);
	if (!err)
		err = arbo_parse(t, path, sb.buf, sb.len, msg);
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
