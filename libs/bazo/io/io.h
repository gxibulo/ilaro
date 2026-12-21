#ifndef BAZO_IO_H
#define BAZO_IO_H

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include "bazo/compiler/compiler.h"
#include "bazo/sbuf/sbuf.h"

/**
 * bazo_printf() - Write formatted text to stdout.
 * @fmt: printf() format of the text.
 * @...: Arguments for @fmt.
 *
 * Same as bazo_fprintf() with stdout as the stream.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_printf(const char *fmt, ...) BAZO_PRINTF(1, 2);

/**
 * bazo_fprintf() - Write formatted text to a stream.
 * @fp:  The stream.
 * @fmt: printf() format of the text.
 * @...: Arguments for @fmt.
 *
 * The text must be UTF-8. On Windows, when @fp is a console, the text is
 * converted to UTF-16 and written with WriteConsoleW(). Text longer than
 * 4095 bytes then needs malloc(); if it fails, only the first 4095 bytes
 * are written. In all other cases the bytes are written unchanged.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_fprintf(FILE *fp, const char *fmt, ...) BAZO_PRINTF(2, 3);

/**
 * bazo_vfprintf() - Write formatted text to a stream, with a va_list.
 * @fp:  The stream.
 * @fmt: printf() format of the text.
 * @ap:  Arguments for @fmt.
 *
 * Same as bazo_fprintf(). As with vfprintf(), @ap must not be used again
 * after the call.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_vfprintf(FILE *fp, const char *fmt, va_list ap) BAZO_PRINTF(2, 0);

/**
 * bazo_fputs() - Write a string to a stream.
 * @fp: The stream.
 * @s:  The string, UTF-8.
 *
 * Same as bazo_fprintf(), but @s is not a format. It never allocates
 * memory.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_fputs(FILE *fp, const char *s);

/**
 * bazo_fopen() - Open a file.
 * @fp:   Set to the stream. Not changed on an error.
 * @path: Path in UTF-8.
 * @mode: Mode as for fopen(), for example "r" or "w".
 *
 * Like fopen(), but the file is always opened in binary mode, so "\n" is
 * never written as "\r\n" on Windows.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_fopen(FILE **fp, const char *path, const char *mode) BAZO_MUST_CHECK;

/**
 * bazo_read_file() - Read a whole file.
 * @path: Path in UTF-8.
 * @sb:   Buffer. The bytes of the file are added at its end.
 *
 * On an error, @sb keeps its old length.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_read_file(const char *path, struct bazo_sbuf *sb) BAZO_MUST_CHECK;

/**
 * bazo_write_file() - Write a whole file.
 * @path: Path in UTF-8.
 * @buf:  The bytes. It may be NULL when @len is 0.
 * @len:  Number of bytes in @buf.
 *
 * The file is made when it does not exist, and replaced when it does. On
 * an error, the file can be empty or have only a part of the bytes.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_write_file(const char *path, const void *buf, size_t len)
	BAZO_MUST_CHECK;

/**
 * enum bazo_stat_type - Type of a file.
 * @BAZO_STAT_OTHER: Not a regular file or a directory, for example a device.
 * @BAZO_STAT_FILE:  A regular file.
 * @BAZO_STAT_DIR:   A directory.
 */
enum bazo_stat_type {
	BAZO_STAT_OTHER,
	BAZO_STAT_FILE,
	BAZO_STAT_DIR,
};

/**
 * struct bazo_time - A point in time.
 * @sec:  Seconds since 1970-01-01 00:00:00 UTC. Negative before 1970.
 * @nsec: Nanoseconds after @sec, from 0 to 999999999.
 *
 * As struct timespec, but @sec has 64 bits on every system.
 */
struct bazo_time {
	int64_t sec;
	long nsec;
};

/**
 * struct bazo_stat - Data about a file.
 * @type:  Type of the file.
 * @size:  Size in bytes.
 * @mtime: Time of the last change of the content.
 */
struct bazo_stat {
	enum bazo_stat_type type;
	uint64_t size;
	struct bazo_time mtime;
};

/**
 * bazo_stat() - Get data about a file.
 * @path: Path in UTF-8.
 * @st:   Set to the data.
 *
 * Like stat(), it follows symbolic links.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_stat(const char *path, struct bazo_stat *st) BAZO_MUST_CHECK;

#endif
