#include <string.h>

#include "bazo/path/internal.h"
#include "bazo/path/path.h"

int bazo_path_is_abs(const char *path)
{
	return bazo_path_root_len(path) > 0;
}

size_t bazo_path_dir_len(const char *path)
{
	size_t root = bazo_path_root_len(path);
	size_t len = strlen(path);

	/* The separators at the end, the last name, the ones before it. */
	while (len > root && bazo_path_is_sep(path[len - 1]))
		len--;
	while (len > root && !bazo_path_is_sep(path[len - 1]))
		len--;
	while (len > root && bazo_path_is_sep(path[len - 1]))
		len--;
	return len;
}

int bazo_path_join(struct bazo_sbuf *sb, const char *path)
{
	size_t len = strlen(path);
	int err = bazo_sbuf_grow(sb, len + 1);

	if (err)
		return err;
	/*
	 * "C:" is the only root of 2 bytes without a separator at its end.
	 * "C:" and "a" give "C:a", a file in the current directory of the
	 * drive. "C:/a" is another file.
	 */
	if (bazo_path_is_abs(path))
		sb->len = 0;
	else if (len && sb->len && !bazo_path_is_sep(sb->buf[sb->len - 1]) &&
		 !(sb->len == 2 && bazo_path_root_len(sb->buf) == 2))
		sb->buf[sb->len++] = '/';
	memcpy(sb->buf + sb->len, path, len + 1);
	sb->len += len;
	return 0;
}

/* Is the name of n bytes at p "." or ".."? */
static int is_dots(const char *p, size_t n)
{
	return (n == 1 || n == 2) && p[0] == '.' && p[n - 1] == '.';
}

/*
 * The length of the path without its last name. It is len when there is no
 * name after the root, or when the name is "." or "..".
 */
static size_t cut_name(const char *p, size_t root, size_t len)
{
	size_t at = len;

	while (at > root && p[at - 1] != '/')
		at--;
	if (at == len || is_dots(p + at, len - at))
		return len;
	return at > root ? at - 1 : at;
}

/* Write a path in its normal form. With `up`, "a/.." goes away too. */
static void normalize(struct bazo_sbuf *sb, int up)
{
	char *p = sb->buf;
	size_t root = bazo_path_root_len(p);
	size_t len = 0;
	size_t cut;
	size_t i;
	size_t n;

	/* The root. The "//" at the start of "//server/share" stays. */
	for (i = 0; i < root; i++) {
		if (!bazo_path_is_sep(p[i]))
			p[len++] = p[i];
		else if (len < 3 || p[len - 1] != '/')
			p[len++] = '/';
	}
	/* Only a drive starts with a letter. */
	if (root && p[0] >= 'a' && p[0] <= 'z')
		p[0] = (char)(p[0] - 'a' + 'A');
	root = len;

	/* The names, except ".", with one "/" before each but the first. */
	for (;;) {
		while (bazo_path_is_sep(p[i]))
			i++;
		if (!p[i])
			break;
		for (n = 1; p[i + n] && !bazo_path_is_sep(p[i + n]); n++)
			;
		if (n == 1 && p[i] == '.') {
			i++;
			continue;
		}
		cut = up && n == 2 && is_dots(p + i, n) ?
			cut_name(p, root, len) : len;
		if (cut < len) {
			len = cut;
			i += n;
			continue;
		}
		/* "./C:a" must not become "C:a", which is on a drive. */
		if (!len && bazo_path_is_abs(p + i))
			p[len++] = '.';
		if (len > root)
			p[len++] = '/';
		memmove(p + len, p + i, n);
		len += n;
		i += n;
	}
	/* "./" must not become "", which is no path. */
	if (!len && i)
		p[len++] = '.';
	bazo_sbuf_setlen(sb, len);
}

void bazo_path_normalize(struct bazo_sbuf *sb)
{
	normalize(sb, 0);
}

void bazo_path_shorten(struct bazo_sbuf *sb)
{
	normalize(sb, 1);
	/* On Windows, "./c:a/../b" is "./b" now. */
	normalize(sb, 0);
}
