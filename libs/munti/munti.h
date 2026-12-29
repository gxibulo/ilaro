#ifndef MUNTI_H
#define MUNTI_H

#include <stddef.h>
#include <stdio.h>

#include "bazo/compiler/compiler.h"
#include "bazo/error/error.h"
#include "bazo/sbuf/sbuf.h"

/**
 * enum munti_error - Error codes of munti functions.
 * @MUNTI_ENOMEM:       Cannot allocate memory.
 * @MUNTI_EINVAL:       Invalid argument.
 * @MUNTI_ENOENT:       No such file or directory.
 * @MUNTI_EEXIST:       File exists.
 * @MUNTI_EACCES:       Permission denied.
 * @MUNTI_ENOTDIR:      Not a directory.
 * @MUNTI_EISDIR:       Is a directory.
 * @MUNTI_ENOTEMPTY:    Directory not empty.
 * @MUNTI_ENAMETOOLONG: File name too long.
 * @MUNTI_ELOOP:        Too many levels of symbolic links.
 * @MUNTI_EMFILE:       Too many open files.
 * @MUNTI_ENOSPC:       No space left on device.
 * @MUNTI_EROFS:        Read-only file system.
 * @MUNTI_EXDEV:        Invalid cross-device link.
 * @MUNTI_E2BIG:        Argument list too long.
 * @MUNTI_ENOEXEC:      Exec format error.
 * @MUNTI_EAGAIN:       Resource temporarily unavailable.
 * @MUNTI_EIO:          Input/output error.
 * @MUNTI_EDATA:        Invalid data: an error in an arbo file, in a rule or in
 *                     a value.
 * @MUNTI_ECMD:         Command failed: a command cannot run, it fails, or it
 *                     does not make its file.
 *
 * A function returns 0 on success and one of these codes on failure. The
 * values are negative and the same on every system.
 *
 * MUNTI_EDATA and MUNTI_ECMD are the only codes that bazo does not have.
 * Every other code has the value and the meaning of the bazo code with the
 * same name, and MUNTI_EDATA is the same as ARBO_EDATA. So munti passes on
 * the code of a bazo or arbo function as it is. MUNTI_ECMD is -200, so that
 * it stays apart from the codes that they get later.
 */
enum munti_error {
	MUNTI_ENOMEM = BAZO_ENOMEM,
	MUNTI_EINVAL = BAZO_EINVAL,
	MUNTI_ENOENT = BAZO_ENOENT,
	MUNTI_EEXIST = BAZO_EEXIST,
	MUNTI_EACCES = BAZO_EACCES,
	MUNTI_ENOTDIR = BAZO_ENOTDIR,
	MUNTI_EISDIR = BAZO_EISDIR,
	MUNTI_ENOTEMPTY = BAZO_ENOTEMPTY,
	MUNTI_ENAMETOOLONG = BAZO_ENAMETOOLONG,
	MUNTI_ELOOP = BAZO_ELOOP,
	MUNTI_EMFILE = BAZO_EMFILE,
	MUNTI_ENOSPC = BAZO_ENOSPC,
	MUNTI_EROFS = BAZO_EROFS,
	MUNTI_EXDEV = BAZO_EXDEV,
	MUNTI_E2BIG = BAZO_E2BIG,
	MUNTI_ENOEXEC = BAZO_ENOEXEC,
	MUNTI_EAGAIN = BAZO_EAGAIN,
	MUNTI_EIO = BAZO_EIO,
	MUNTI_EDATA = -100,
	MUNTI_ECMD = -200
};

/**
 * munti_strerror() - Return the text of an error code.
 * @err: A MUNTI_E* code.
 *
 * Return: a constant string. "Command failed" for MUNTI_ECMD, "Invalid data"
 * for MUNTI_EDATA, and the text of bazo_strerror() for every other value.
 */
const char *munti_strerror(int err);

/**
 * struct munti_opts - Options of a build.
 * @targets: The targets to build, followed by NULL: files, as
 *           "build/log/liblog.a", or names of rules, as "app.log". Without a
 *           target, munti builds the first rule in the project file.
 * @values:  Values that take the place of the ones in the files, followed by
 *           NULL: "NAME=VALUE", as "CC=clang" or "app.CFLAGS=-O0 -g". VALUE
 *           is written as in an arbo file.
 * @jobs:    How many commands can run at the same time. 0 is the number of
 *           CPUs, see bazo_proc_nr_cpus().
 * @out:     Gets each command before it runs.
 *
 * Start with MUNTI_OPTS_INIT. A field that is NULL is an option without a
 * value: no targets, no values, and munti writes nothing.
 */
struct munti_opts {
	const char *const *targets;
	const char *const *values;
	size_t jobs;
	FILE *out;
};

/**
 * define MUNTI_OPTS_INIT - Initializer for a struct munti_opts.
 */
#define MUNTI_OPTS_INIT \
	{ .targets = NULL, .values = NULL, .jobs = 0, .out = NULL }

/**
 * munti_build_file() - Build the targets of a project file.
 * @path: Path of the project file, for example "build.arbo".
 * @opts: The options, or NULL for a build without options.
 * @msg:  Gets the message of an error at its end. Every error has a message,
 *        except MUNTI_ENOMEM. It may be NULL.
 *
 * Runs the commands of each rule that is not up to date, in the current
 * directory. All paths start there. The commands have the stdin, stdout and
 * stderr of the caller.
 *
 * Several rules can run at the same time, see @jobs of struct munti_opts. A
 * rule starts when all files in its `dep` are made. Its own commands run one
 * after the other.
 *
 * After the first error, munti starts no new command. It waits for the ones
 * that run, and then it returns this error.
 *
 * Return: 0 when all targets are up to date, or a MUNTI_E* code.
 */
int munti_build_file(const char *path, const struct munti_opts *opts,
		     struct bazo_sbuf *msg) BAZO_MUST_CHECK;

/**
 * munti_build_text() - Build the targets of the text of a project file.
 * @name: Name of the file, for the messages. The paths in `include` lines
 *        start at its directory, and `${S}` is this directory.
 * @buf:  The text. It may be NULL when @len is 0.
 * @len:  Number of bytes in @buf.
 * @opts: As in munti_build_file().
 * @msg:  As in munti_build_file().
 *
 * Same as munti_build_file(), but the program has the text already.
 *
 * Return: as munti_build_file().
 */
int munti_build_text(const char *name, const char *buf, size_t len,
		     const struct munti_opts *opts, struct bazo_sbuf *msg)
	BAZO_MUST_CHECK;

#endif
