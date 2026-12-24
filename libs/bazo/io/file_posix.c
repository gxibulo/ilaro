/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L
/*
 * 64-bit off_t and time_t on 32-bit Linux. Without them, stat() fails for
 * files over 2 GiB and for times outside the years 1901 to 2038.
 */
#define _FILE_OFFSET_BITS 64
#define _TIME_BITS 64

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#include "bazo/error/error.h"
#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"

int bazo_fopen(FILE **fp, const char *path, const char *mode)
{
	FILE *f = fopen(path, mode);

	if (!f)
		return bazo_error_from_errno(errno);
	/* A program that the caller starts must not get the file. */
	fcntl(fileno(f), F_SETFD, FD_CLOEXEC);
	*fp = f;
	return 0;
}

int bazo_stat(const char *path, struct bazo_stat *st)
{
	struct stat s;

	if (stat(path, &s))
		return bazo_error_from_errno(errno);
	if (S_ISREG(s.st_mode))
		st->type = BAZO_STAT_FILE;
	else if (S_ISDIR(s.st_mode))
		st->type = BAZO_STAT_DIR;
	else
		st->type = BAZO_STAT_OTHER;
	st->size = (uint64_t)s.st_size;
#ifdef st_mtime
	/* Linux and the BSDs define st_mtime as st_mtim.tv_sec. */
	st->mtime.sec = s.st_mtim.tv_sec;
	st->mtime.nsec = s.st_mtim.tv_nsec;
#else
	/* macOS with _POSIX_C_SOURCE. */
	st->mtime.sec = s.st_mtime;
	st->mtime.nsec = s.st_mtimensec;
#endif
	return 0;
}

int bazo_same_file(const char *a, const char *b, int *same)
{
	struct stat sa;
	struct stat sb;

	if (stat(a, &sa) || stat(b, &sb))
		return bazo_error_from_errno(errno);
	*same = sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
	return 0;
}

int bazo_file_id(const char *path, struct bazo_sbuf *sb)
{
	struct stat s;

	if (stat(path, &s))
		return bazo_error_from_errno(errno);
	return bazo_sbuf_addf(sb, "%" PRIxMAX ":%" PRIxMAX,
			      (uintmax_t)s.st_dev, (uintmax_t)s.st_ino);
}

int bazo_mkdir(const char *path)
{
	return mkdir(path, 0777) ? bazo_error_from_errno(errno) : 0;
}

int bazo_remove(const char *path)
{
	return remove(path) ? bazo_error_from_errno(errno) : 0;
}
