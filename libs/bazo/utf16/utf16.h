#ifndef BAZO_UTF16_H
#define BAZO_UTF16_H

#include <stddef.h>
#include <stdint.h>

/**
 * bazo_utf16_from_utf8() - Convert WTF-8 to UTF-16.
 * @dst: Buffer for the result, or NULL when @n is 0.
 * @n:   Size of @dst in units.
 * @src: The bytes to convert.
 * @len: Number of bytes in @src.
 *
 * Writes at most @n units to @dst and adds no terminating 0.
 *
 * Invalid bytes become U+FFFD. A byte that cannot start a sequence gives
 * one U+FFFD. A sequence that is cut, by a byte that does not fit or by
 * the end of @src, gives one U+FFFD for its bytes before the cut, and
 * conversion goes on at the byte that did not fit. Sequences that use
 * more bytes than needed, and code points above U+10FFFF, are invalid.
 *
 * Return: the number of units the whole result needs, at most @len. If it
 * is larger than @n, the result did not fit and @dst must not be used.
 */
size_t bazo_utf16_from_utf8(uint16_t *dst, size_t n, const char *src,
			    size_t len);

/**
 * bazo_utf16_to_utf8() - Convert UTF-16 to WTF-8.
 * @dst: Buffer for the result, or NULL when @n is 0.
 * @n:   Size of @dst in bytes.
 * @src: The units to convert.
 * @len: Number of units in @src.
 *
 * Writes at most @n bytes to @dst and adds no terminating 0. Every input
 * is valid: a surrogate pair becomes one 4-byte sequence, and an unpaired
 * surrogate becomes a 3-byte sequence.
 *
 * Return: the number of bytes the whole result needs, at most 3 * @len.
 * If it is larger than @n, the result did not fit and @dst must not be
 * used.
 */
size_t bazo_utf16_to_utf8(char *dst, size_t n, const uint16_t *src,
			  size_t len);

#endif
