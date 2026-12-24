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
 * never written as "\r\n" on Windows. A program that proc starts does not
 * get the file, unless it is the stdin, stdout or stderr of the program.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_fopen(FILE **fp, const char *path, const char *mode) BAZO_MUST_CHECK;

/**
 * bazo_read_stream() - Read the rest of a stream.
 * @fp: The stream.
 * @sb: Buffer. The bytes are added at its end.
 *
 * Reads to the end of the file. The end of a pipe comes when no program can
 * write to it any more. On an error, @sb keeps its old length.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_read_stream(FILE *fp, struct bazo_sbuf *sb) BAZO_MUST_CHECK;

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

/**
 * bazo_same_file() - Test if two paths are the same file.
 * @a:    The first path, in UTF-8.
 * @b:    The second path, in UTF-8.
 * @same: Set to 1 when the two are the same file or the same directory, and
 *        to 0 when they are not. Not changed on an error.
 *
 * It asks the file system and does not compare the text of the paths. A
 * symbolic link is the same file as its target, and two hard links are the
 * same file. Two files with the same content are not.
 *
 * Return: 0, or a BAZO_E* code. BAZO_ENOENT when one of the paths does not
 * exist.
 */
int bazo_same_file(const char *a, const char *b, int *same) BAZO_MUST_CHECK;

/**
 * bazo_file_id() - Get a text that is the same for every path of a file.
 * @path: Path in UTF-8.
 * @sb:   Gets the text at its end. On an error, it does not change.
 *
 * Two files have different texts. So the text can be the key of a map that
 * finds a file by any of its paths. What is the same file and what is not,
 * is as in bazo_same_file().
 *
 * The text is for one run of a program: after a file is removed, a new
 * file can get its text.
 *
 * Return: 0, or a BAZO_E* code. BAZO_ENOENT when @path does not exist.
 */
int bazo_file_id(const char *path, struct bazo_sbuf *sb) BAZO_MUST_CHECK;

/**
 * bazo_mkdir() - Make a directory.
 * @path: Path in UTF-8. Its parent must exist.
 *
 * Return: 0, or a BAZO_E* code. BAZO_EEXIST when @path exists, also when it
 * is a directory.
 */
int bazo_mkdir(const char *path) BAZO_MUST_CHECK;

/**
 * bazo_mkdirs() - Make a directory and its missing parents.
 * @path: Path in UTF-8. An empty path is the current directory.
 *
 * It is not an error when the directory exists. So a caller can make the
 * directory of a file without a check: give it the directory part of the
 * path, also when that is empty.
 *
 * On an error, some of the parents can be made already.
 *
 * Return: 0, or a BAZO_E* code. BAZO_EEXIST when @path exists and is not a
 * directory, and BAZO_ENOTDIR when a parent is not a directory.
 */
int bazo_mkdirs(const char *path) BAZO_MUST_CHECK;

/**
 * bazo_remove() - Remove a file or an empty directory.
 * @path: Path in UTF-8.
 *
 * For a symbolic link, it removes the link and not the target. It removes
 * a read-only file too, on every system.
 *
 * Return: 0, or a BAZO_E* code. BAZO_ENOTEMPTY for a directory that is not
 * empty.
 */
int bazo_remove(const char *path) BAZO_MUST_CHECK;

#endif
