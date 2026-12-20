#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <io.h>
#include <windows.h>

#include "bazo/error/error.h"
#include "bazo/error/error_win.h"
#include "bazo/io/io.h"
#include "bazo/utf16/utf16.h"

/* Return the console handle of fp, or NULL if fp is not a console. */
static HANDLE console(FILE *fp)
{
	int fd = _fileno(fp);
	DWORD mode;
	HANDLE h;

	if (fd < 0)
		return NULL;
	h = (HANDLE)_get_osfhandle(fd);
	return GetConsoleMode(h, &mode) ? h : NULL;
}

/*
 * Return how many bytes of s to convert in one chunk: at most max, and
 * not inside a UTF-8 sequence. A sequence has at most 3 continuation
 * bytes, so the chunk gets at most 3 bytes shorter.
 */
static size_t chunk_len(const char *s, size_t len, size_t max)
{
	const unsigned char *u = (const unsigned char *)s;
	size_t i = max;

	if (len <= max)
		return len;
	while (max - i < 3 && (u[i] & 0xC0) == 0x80)
		i--;
	return (u[i] & 0xC0) == 0x80 ? max : i;
}

/* Write len bytes of UTF-8 to the console h of fp. */
static int console_write(FILE *fp, HANDLE h, const char *s, size_t len)
{
	uint16_t w[1024];
	size_t n;
	size_t u;
	DWORD done;
	int err = 0;

	/* As the C library does for each call, so threads do not mix text. */
	_lock_file(fp);
	errno = 0;
	if (fflush(fp))
		err = bazo_error_from_errno(errno);
	while (!err && len) {
		/* n bytes give at most n units, so they fit in w. */
		n = chunk_len(s, len, sizeof(w) / sizeof(*w));
		u = bazo_utf16_from_utf8(w, n, s, n);
		if (!WriteConsoleW(h, w, (DWORD)u, &done, NULL))
			err = bazo_error_from_win32(GetLastError());
		else if (done != u)
			err = BAZO_EIO;
		s += n;
		len -= n;
	}
	_unlock_file(fp);
	return err;
}

int bazo_vfprintf(FILE *fp, const char *fmt, va_list ap)
{
	HANDLE h = console(fp);
	char buf[4096];
	char *s = buf;
	va_list cp;
	int len;
	int err;

	errno = 0;
	if (!h)
		return vfprintf(fp, fmt, ap) < 0 ?
		       bazo_error_from_errno(errno) : 0;

	va_copy(cp, ap);
	len = vsnprintf(buf, sizeof(buf), fmt, cp);
	va_end(cp);
	if (len < 0)
		return bazo_error_from_errno(errno);
	if ((size_t)len >= sizeof(buf)) {
		s = malloc((size_t)len + 1);
		if (s) {
			vsnprintf(s, (size_t)len + 1, fmt, ap);
		} else {
			s = buf;
			len = (int)sizeof(buf) - 1;
		}
	}
	err = console_write(fp, h, s, (size_t)len);
	if (s != buf)
		free(s);
	return err;
}

int bazo_fputs(FILE *fp, const char *s)
{
	HANDLE h = console(fp);

	if (h)
		return console_write(fp, h, s, strlen(s));
	errno = 0;
	return fputs(s, fp) == EOF ? bazo_error_from_errno(errno) : 0;
}
