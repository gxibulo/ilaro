#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "bazo/error/error.h"
#include "bazo/error/internal.h"

const char *bazo_strerror(int err)
{
	switch (err) {
	case 0:
		return "Success";
	case BAZO_ENOMEM:
		return "Cannot allocate memory";
	case BAZO_EINVAL:
		return "Invalid argument";
	case BAZO_ENOENT:
		return "No such file or directory";
	case BAZO_EEXIST:
		return "File exists";
	case BAZO_EACCES:
		return "Permission denied";
	case BAZO_ENOTDIR:
		return "Not a directory";
	case BAZO_EISDIR:
		return "Is a directory";
	case BAZO_ENOTEMPTY:
		return "Directory not empty";
	case BAZO_ENAMETOOLONG:
		return "File name too long";
	case BAZO_ELOOP:
		return "Too many levels of symbolic links";
	case BAZO_EMFILE:
		return "Too many open files";
	case BAZO_ENOSPC:
		return "No space left on device";
	case BAZO_EROFS:
		return "Read-only file system";
	case BAZO_EXDEV:
		return "Invalid cross-device link";
	case BAZO_E2BIG:
		return "Argument list too long";
	case BAZO_ENOEXEC:
		return "Exec format error";
	case BAZO_EAGAIN:
		return "Resource temporarily unavailable";
	case BAZO_EIO:
		return "Input/output error";
	default:
		return "Unknown error";
	}
}

int bazo_error_from_errno(int errnum)
{
	switch (errnum) {
	case ENOMEM:
		return BAZO_ENOMEM;
	case EINVAL:
		return BAZO_EINVAL;
	case ENOENT:
		return BAZO_ENOENT;
	case EEXIST:
		return BAZO_EEXIST;
	case EACCES:
	case EPERM:
		return BAZO_EACCES;
	case ENOTDIR:
		return BAZO_ENOTDIR;
	case EISDIR:
		return BAZO_EISDIR;
	case ENOTEMPTY:
		return BAZO_ENOTEMPTY;
	case ENAMETOOLONG:
		return BAZO_ENAMETOOLONG;
	case ELOOP:
		return BAZO_ELOOP;
	case EMFILE:
	case ENFILE:
		return BAZO_EMFILE;
	case ENOSPC:
		return BAZO_ENOSPC;
	case EROFS:
		return BAZO_EROFS;
	case EXDEV:
		return BAZO_EXDEV;
	case E2BIG:
		return BAZO_E2BIG;
	case ENOEXEC:
		return BAZO_ENOEXEC;
	case EAGAIN:
		return BAZO_EAGAIN;
	default:
		return BAZO_EIO;
	}
}

/*
 * buf starts with a prefix of n bytes. Add the message, cut it when it
 * does not fit, end it with a newline and write it with one write.
 */
static void report(char *buf, size_t size, int n, const char *fmt,
		   va_list ap)
{
	size_t len = n < 0 ? 0 : (size_t)n;
	int ret;

	if (len > size - 1)
		len = size - 1;
	ret = vsnprintf(buf + len, size - len, fmt, ap);
	if (ret < 0)
		ret = snprintf(buf + len, size - len,
			       "vsnprintf() failed for format \"%s\"", fmt);
	if (ret > 0)
		len += (size_t)ret;
	if (len > size - 1)
		len = size - 1;
	buf[len++] = '\n';
	bazo_error_write(buf, len);
}

void bazo_die(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;

	va_start(ap, fmt);
	report(buf, sizeof(buf), snprintf(buf, sizeof(buf), "fatal: "),
	       fmt, ap);
	va_end(ap);
	exit(EXIT_FAILURE);
}

void bazo_bug_at(const char *file, int line, const char *fmt, ...)
{
	char buf[1024];
	va_list ap;

	va_start(ap, fmt);
	report(buf, sizeof(buf),
	       snprintf(buf, sizeof(buf), "BUG: %s:%d: ", file, line),
	       fmt, ap);
	va_end(ap);
	abort();
}
