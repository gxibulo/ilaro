#ifndef BAZO_ERROR_H
#define BAZO_ERROR_H

#include "bazo/compiler/compiler.h"

/**
 * enum bazo_error - Error codes of ilaro functions.
 * @BAZO_ENOMEM:       Cannot allocate memory.
 * @BAZO_EINVAL:       Invalid argument.
 * @BAZO_ENOENT:       No such file or directory.
 * @BAZO_EEXIST:       File exists.
 * @BAZO_EACCES:       Permission denied.
 * @BAZO_ENOTDIR:      Not a directory.
 * @BAZO_EISDIR:       Is a directory.
 * @BAZO_ENOTEMPTY:    Directory not empty.
 * @BAZO_ENAMETOOLONG: File name too long.
 * @BAZO_ELOOP:        Too many levels of symbolic links.
 * @BAZO_EMFILE:       Too many open files.
 * @BAZO_ENOSPC:       No space left on device.
 * @BAZO_EROFS:        Read-only file system.
 * @BAZO_EXDEV:        Invalid cross-device link.
 * @BAZO_E2BIG:        Argument list too long.
 * @BAZO_ENOEXEC:      Exec format error.
 * @BAZO_EAGAIN:       Resource temporarily unavailable.
 * @BAZO_EIO:          Input/output error, also for a system error that has
 *                    no code of its own.
 *
 * A function returns 0 on success and one of these codes on failure. The
 * values are negative and the same on every system.
 */
enum bazo_error {
	BAZO_ENOMEM = -1,
	BAZO_EINVAL = -2,
	BAZO_ENOENT = -3,
	BAZO_EEXIST = -4,
	BAZO_EACCES = -5,
	BAZO_ENOTDIR = -6,
	BAZO_EISDIR = -7,
	BAZO_ENOTEMPTY = -8,
	BAZO_ENAMETOOLONG = -9,
	BAZO_ELOOP = -10,
	BAZO_EMFILE = -11,
	BAZO_ENOSPC = -12,
	BAZO_EROFS = -13,
	BAZO_EXDEV = -14,
	BAZO_E2BIG = -15,
	BAZO_ENOEXEC = -16,
	BAZO_EAGAIN = -17,
	BAZO_EIO = -18
};

/**
 * bazo_strerror() - Return the text of an error code.
 * @err: A BAZO_E* code.
 *
 * The texts are the ones that glibc's strerror() gives for the errno
 * value of the same name.
 *
 * Return: a constant string. "Success" for 0, and "Unknown error" for a
 * value that is not a code.
 */
const char *bazo_strerror(int err);

/**
 * bazo_error_from_errno() - Return the code for an errno value.
 * @errnum: The errno value, for example ENOENT.
 *
 * io and proc use it for the errors of C and POSIX functions.
 *
 * Return: the code of the same name, BAZO_EACCES for EPERM and BAZO_EMFILE
 * for ENFILE. BAZO_EIO for any other value, also for 0.
 */
int bazo_error_from_errno(int errnum);

/**
 * bazo_die() - Print a fatal error and exit.
 * @fmt: printf() format of the message.
 * @...: Arguments for @fmt.
 *
 * Writes "fatal: ", the message and a newline to stderr with one write,
 * and exits with EXIT_FAILURE. The text is formatted in a 1024-byte
 * buffer on the stack and is cut when it does not fit.
 */
BAZO_NORETURN void bazo_die(const char *fmt, ...) BAZO_PRINTF(1, 2);

/**
 * BAZO_BUG() - Report a bug in ilaro and abort.
 * @...: printf() format of the message, then its arguments.
 *
 * Writes "BUG: ", the source file and line of the call, the message and
 * a newline to stderr with one write, and calls abort(). The text is cut
 * as in bazo_die().
 */
#define BAZO_BUG(...) bazo_bug_at(__FILE__, __LINE__, __VA_ARGS__)

/**
 * bazo_bug_at() - Do the work of BAZO_BUG().
 * @file: Source file of the call.
 * @line: Line of the call.
 * @fmt:  printf() format of the message.
 * @...:  Arguments for @fmt.
 *
 * Do not call it directly. Use BAZO_BUG(), which fills in @file and @line.
 */
BAZO_NORETURN void bazo_bug_at(const char *file, int line, const char *fmt, ...)
	BAZO_PRINTF(3, 4);

#endif
