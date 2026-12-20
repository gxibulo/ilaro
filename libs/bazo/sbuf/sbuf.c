#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"

char bazo_sbuf_empty[1];

void bazo_sbuf_init(struct bazo_sbuf *sb)
{
	sb->buf = bazo_sbuf_empty;
	sb->len = 0;
	sb->alloc = 0;
}

void bazo_sbuf_release(struct bazo_sbuf *sb)
{
	if (sb->alloc)
		free(sb->buf);
	bazo_sbuf_init(sb);
}

char *bazo_sbuf_detach(struct bazo_sbuf *sb)
{
	char *buf;

	if (bazo_sbuf_grow(sb, 0))
		return NULL;
	buf = sb->buf;
	bazo_sbuf_init(sb);
	return buf;
}

int bazo_sbuf_grow(struct bazo_sbuf *sb, size_t extra)
{
	char *buf = sb->alloc ? sb->buf : NULL;

	if (extra >= SIZE_MAX - sb->len)
		return BAZO_ENOMEM;
	if (BAZO_ALLOC_GROW(buf, sb->len + extra + 1, sb->alloc))
		return BAZO_ENOMEM;
	sb->buf = buf;
	sb->buf[sb->len] = '\0';
	return 0;
}

void bazo_sbuf_setlen(struct bazo_sbuf *sb, size_t len)
{
	if (len > (sb->alloc ? sb->alloc - 1 : 0))
		BAZO_BUG("length %" PRIuMAX " does not fit in %" PRIuMAX
			" bytes", (uintmax_t)len, (uintmax_t)sb->alloc);
	sb->len = len;
	/* All threads share bazo_sbuf_empty, so never write to it. */
	if (sb->alloc)
		sb->buf[len] = '\0';
}

int bazo_sbuf_addch(struct bazo_sbuf *sb, int c)
{
	int err = bazo_sbuf_grow(sb, 1);

	if (err)
		return err;
	sb->buf[sb->len++] = (char)c;
	sb->buf[sb->len] = '\0';
	return 0;
}

int bazo_sbuf_add(struct bazo_sbuf *sb, const void *data, size_t len)
{
	int err = bazo_sbuf_grow(sb, len);

	if (err)
		return err;
	memcpy(sb->buf + sb->len, data, len);
	sb->len += len;
	sb->buf[sb->len] = '\0';
	return 0;
}

int bazo_sbuf_addstr(struct bazo_sbuf *sb, const char *s)
{
	return bazo_sbuf_add(sb, s, strlen(s));
}

int bazo_sbuf_addf(struct bazo_sbuf *sb, const char *fmt, ...)
{
	va_list ap;
	int err;

	va_start(ap, fmt);
	err = bazo_sbuf_vaddf(sb, fmt, ap);
	va_end(ap);
	return err;
}

int bazo_sbuf_vaddf(struct bazo_sbuf *sb, const char *fmt, va_list ap)
{
	va_list cp;
	int err = 0;
	int n;

	/* An empty buffer has 0 bytes of room, so this only measures. */
	va_copy(cp, ap);
	n = vsnprintf(sb->buf + sb->len, sb->alloc - sb->len, fmt, cp);
	va_end(cp);
	if (n >= 0 && (size_t)n >= sb->alloc - sb->len) {
		err = bazo_sbuf_grow(sb, (size_t)n);
		if (!err)
			n = vsnprintf(sb->buf + sb->len, sb->alloc - sb->len,
				      fmt, ap);
	}
	if (!err && n < 0)
		err = BAZO_EINVAL;
	if (err) {
		/* vsnprintf() may have written text after the end. */
		if (sb->alloc)
			sb->buf[sb->len] = '\0';
		return err;
	}
	sb->len += (size_t)n;
	return 0;
}
