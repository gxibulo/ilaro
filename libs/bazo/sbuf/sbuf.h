#ifndef BAZO_SBUF_H
#define BAZO_SBUF_H

#include <stdarg.h>
#include <stddef.h>

#include "bazo/compiler/compiler.h"

/**
 * struct bazo_sbuf - A string buffer that grows.
 * @buf:   The bytes, followed by a 0 byte. Never NULL.
 * @len:   Number of bytes, without the 0 byte at the end.
 * @alloc: Size of @buf in bytes, or 0 when @buf is bazo_sbuf_empty.
 */
struct bazo_sbuf {
	char *buf;
	size_t len;
	size_t alloc;
};

/* The @buf of every empty buffer. Do not write to it. */
extern char bazo_sbuf_empty[];

/**
 * define BAZO_SBUF_INIT - Initializer for an empty struct bazo_sbuf.
 */
#define BAZO_SBUF_INIT { .buf = bazo_sbuf_empty, .len = 0, .alloc = 0 }

/**
 * bazo_sbuf_init() - Make a buffer empty, without freeing anything.
 * @sb: The buffer.
 *
 * Same as BAZO_SBUF_INIT, for a buffer that cannot use an initializer, for
 * example one inside memory from bazo_malloc().
 */
void bazo_sbuf_init(struct bazo_sbuf *sb);

/**
 * bazo_sbuf_release() - Free the memory of a buffer and make it empty.
 * @sb: The buffer.
 */
void bazo_sbuf_release(struct bazo_sbuf *sb);

/**
 * bazo_sbuf_detach() - Take the memory out of a buffer.
 * @sb: The buffer. It is empty after the call, or unchanged on an error.
 *
 * Return: the bytes of @sb and the 0 byte after them, in memory that the
 * caller frees with free(). Also an empty @sb gives such memory. NULL
 * when memory runs out, which can happen only when @sb->alloc is 0.
 */
char *bazo_sbuf_detach(struct bazo_sbuf *sb) BAZO_MUST_CHECK;

/**
 * bazo_sbuf_grow() - Make room for more bytes.
 * @sb:    The buffer.
 * @extra: Number of bytes, not counting the 0 byte.
 *
 * After the call, @extra bytes and a 0 byte can be written at @sb->buf +
 * @sb->len. Pointers into @sb->buf may become invalid. On an error, @sb
 * does not change.
 *
 * Return: 0, or BAZO_ENOMEM when memory runs out or the size does not fit
 * in size_t.
 */
int bazo_sbuf_grow(struct bazo_sbuf *sb, size_t extra) BAZO_MUST_CHECK;

/**
 * bazo_sbuf_setlen() - Set the length of a buffer.
 * @sb:  The buffer.
 * @len: The new length. It must be less than @sb->alloc, or 0.
 *
 * Writes a 0 byte at @sb->buf[@len]. Use it to cut @sb, or after writing
 * bytes into the room that bazo_sbuf_grow() made. A @len that does not fit
 * is a bug in the caller, so it calls BAZO_BUG().
 */
void bazo_sbuf_setlen(struct bazo_sbuf *sb, size_t len);

/**
 * bazo_sbuf_addch() - Add one byte.
 * @sb: The buffer. On an error, it does not change.
 * @c:  The byte.
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_sbuf_addch(struct bazo_sbuf *sb, int c) BAZO_MUST_CHECK;

/**
 * bazo_sbuf_add() - Add bytes.
 * @sb:   The buffer. On an error, it does not change.
 * @data: The bytes. They must not be in @sb->buf, because it may move.
 * @len:  Number of bytes.
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_sbuf_add(struct bazo_sbuf *sb, const void *data, size_t len)
	BAZO_MUST_CHECK;

/**
 * bazo_sbuf_addstr() - Add a string, without its 0 byte.
 * @sb: The buffer. On an error, it does not change.
 * @s:  The string. It must not be in @sb->buf, because it may move.
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_sbuf_addstr(struct bazo_sbuf *sb, const char *s) BAZO_MUST_CHECK;

/**
 * bazo_sbuf_addf() - Add formatted text.
 * @sb:  The buffer. On an error, its bytes and length do not change.
 * @fmt: printf() format.
 * @...: Arguments for @fmt. They must not point into @sb->buf.
 *
 * Return: 0, BAZO_ENOMEM, or BAZO_EINVAL when vsnprintf() fails, for
 * example for a wide character that has no multibyte form.
 */
int bazo_sbuf_addf(struct bazo_sbuf *sb, const char *fmt, ...)
	BAZO_PRINTF(2, 3) BAZO_MUST_CHECK;

/**
 * bazo_sbuf_vaddf() - Add formatted text, with a va_list.
 * @sb:  The buffer.
 * @fmt: printf() format.
 * @ap:  Arguments for @fmt.
 *
 * Same as bazo_sbuf_addf(). As with vsnprintf(), @ap must not be used again
 * after the call.
 *
 * Return: 0, BAZO_ENOMEM, or BAZO_EINVAL.
 */
int bazo_sbuf_vaddf(struct bazo_sbuf *sb, const char *fmt, va_list ap)
	BAZO_PRINTF(2, 0) BAZO_MUST_CHECK;

#endif
