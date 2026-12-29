#ifndef BAZO_PROC_H
#define BAZO_PROC_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "bazo/compiler/compiler.h"
#include "bazo/sbuf/sbuf.h"

/**
 * define BAZO_PROC_DEVNULL - The null device, as a stream of a program.
 *
 * The program reads nothing from it, and what it writes is lost.
 */
#define BAZO_PROC_DEVNULL ((FILE *)1)

/**
 * define BAZO_PROC_PIPE - A pipe to the caller, as a stream of a program.
 *
 * bazo_proc_start() replaces it with the end of the caller: a stream to
 * write to for stdin, and a stream to read from for stdout and stderr.
 */
#define BAZO_PROC_PIPE ((FILE *)2)

/**
 * define BAZO_PROC_STDOUT - As stderr: the same as the stdout of the program.
 */
#define BAZO_PROC_STDOUT ((FILE *)3)

/**
 * struct bazo_proc - A program to start.
 * @argv:  The program and its arguments, followed by NULL.
 * @env:   Changes of the environment, followed by NULL: "NAME=value" sets a
 *         variable, and "NAME" removes it.
 * @dir:   The current directory of the program.
 * @in:    The stdin of the program: an open stream, BAZO_PROC_DEVNULL or
 *         BAZO_PROC_PIPE.
 * @out:   The stdout of the program, as @in.
 * @err:   The stderr of the program, as @in, or BAZO_PROC_STDOUT.
 * @id:    Private.
 * @pipes: Private.
 *
 * Start with BAZO_PROC_INIT and set @argv. A field that is NULL changes
 * nothing: the program gets the same as the caller.
 */
struct bazo_proc {
	const char *const *argv;
	const char *const *env;
	const char *dir;
	FILE *in;
	FILE *out;
	FILE *err;
	intptr_t id;
	unsigned pipes;
};

/**
 * define BAZO_PROC_INIT - Initializer for a struct bazo_proc.
 */
#define BAZO_PROC_INIT { 0 }

/**
 * bazo_proc_start() - Start a program and do not wait for its end.
 * @proc: The program. A BAZO_PROC_PIPE in it becomes a stream of the caller.
 *        On an error, @proc does not change.
 *
 * A name without a directory, for example "cc", is searched in the PATH
 * that the program gets, and nowhere else. A relative path, for example
 * "./gen", starts at @proc->dir. On Windows, ".exe" can be left out.
 *
 * The buffers of stdout, stderr and the streams in @proc are written out
 * first. So the text of the caller comes before the text of the program.
 *
 * After the call, @proc->argv, @proc->env and @proc->dir are not used any
 * more. Every program that was started needs a bazo_proc_wait() or a
 * bazo_proc_wait_any().
 *
 * Return: 0, or a BAZO_E* code. BAZO_ENOENT when the program does not
 * exist, BAZO_ENOTDIR when @proc->dir is not a directory, BAZO_ENOEXEC when
 * the file is not a program, and BAZO_EINVAL when @proc has no program, runs
 * already, or has BAZO_PROC_STDOUT in a field other than @err.
 */
int bazo_proc_start(struct bazo_proc *proc) BAZO_MUST_CHECK;

/**
 * bazo_proc_wait() - Wait for the end of a program.
 * @proc:   A program from bazo_proc_start(). After the call, @proc is as
 *          before the start, so it can be started again.
 * @status: Set to the exit code of the program, or to 128 + N when signal N
 *          ended it, as $? in a shell. Not changed on an error.
 *
 * The pipes in @proc are closed first. So a program that reads stdin to its
 * end can end too. The caller must read the output of the program before,
 * because the program can fail when nobody reads it. When the caller closes
 * a pipe itself, it sets the field to NULL.
 *
 * Return: 0, or a BAZO_E* code. BAZO_EINVAL when @proc was not started. When
 * the program fails, this is not an error: only @status shows it.
 */
int bazo_proc_wait(struct bazo_proc *proc, int *status) BAZO_MUST_CHECK;

/**
 * bazo_proc_wait_any() - Wait until one of several programs has ended.
 * @procs:  The programs. Entries that do not run are skipped.
 * @nr:     Number of elements in @procs.
 * @which:  Set to the index of the program that has ended.
 * @status: Set as in bazo_proc_wait().
 *
 * After the call, this program is as after bazo_proc_wait(), and the other
 * ones still run. When several programs have ended, the function takes one of
 * them, and the next call takes another one.
 *
 * The pipes of a program stay open until it has ended. So the caller itself
 * must close a pipe to a program that reads stdin to its end.
 *
 * Return: 0, or a BAZO_E* code as in bazo_proc_wait(), for the program that
 * @which has. BAZO_EINVAL when no program in @procs runs. Then @which does not
 * change.
 */
int bazo_proc_wait_any(struct bazo_proc *procs, size_t nr, size_t *which,
		       int *status) BAZO_MUST_CHECK;

/**
 * bazo_proc_run() - Start a program and wait for its end.
 * @proc:   The program. On return, it is as before the call.
 * @status: Set as in bazo_proc_wait().
 *
 * Return: 0, or a BAZO_E* code as in bazo_proc_start(). Also BAZO_EINVAL
 * when @proc has a BAZO_PROC_PIPE, because nobody would use the pipe.
 */
int bazo_proc_run(struct bazo_proc *proc, int *status) BAZO_MUST_CHECK;

/**
 * bazo_proc_capture() - Run a program and get its stdout.
 * @proc:   The program, as in bazo_proc_run(). @proc->out is not used.
 * @sb:     Buffer. The stdout of the program is added at its end, and also
 *          the stderr when @proc->err is BAZO_PROC_STDOUT.
 * @status: Set as in bazo_proc_wait().
 *
 * On an error, @sb keeps its old length.
 *
 * Return: 0, or a BAZO_E* code as in bazo_proc_run().
 */
int bazo_proc_capture(struct bazo_proc *proc, struct bazo_sbuf *sb,
		      int *status) BAZO_MUST_CHECK;

/**
 * bazo_proc_nr_cpus() - Get the number of CPUs that the caller can use.
 *
 * This is a good number of programs to run at the same time.
 *
 * Return: the number, at least 1.
 */
size_t bazo_proc_nr_cpus(void);

#endif
