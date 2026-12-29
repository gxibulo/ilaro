#ifndef BAZO_PROC_INTERNAL_H
#define BAZO_PROC_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "bazo/compiler/compiler.h"
#include "bazo/proc/proc.h"
#include "bazo/svec/svec.h"

/* What differs between the systems. It is not part of the API. */

/* The byte between two directories in PATH: ':', or ';' on Windows. */
extern const char bazo_proc_path_sep;

/*
 * What to add to the name of a program to get its file, followed by NULL. The
 * first one that gives a program wins: "", or on Windows ".exe" and then "".
 */
extern const char *const bazo_proc_endings[];

/**
 * bazo_proc_can_run() - Test if a file can be a program.
 * @path: Path of a regular file, in UTF-8.
 *
 * Return: 1 when the caller has the right to run the file, or on Windows,
 * when its name ends with ".exe" or ".com". 0 when not.
 */
int bazo_proc_can_run(const char *path);

/**
 * bazo_proc_environ() - Get the environment of the caller.
 * @env: Gets the variables, as "NAME=value".
 *
 * Return: 0, or BAZO_ENOMEM.
 */
int bazo_proc_environ(struct bazo_svec *env) BAZO_MUST_CHECK;

/**
 * bazo_proc_env_cmp() - Compare the names of two variables.
 * @a: "NAME=value" or "NAME".
 * @b: "NAME=value" or "NAME".
 *
 * On Windows, the case of ASCII letters does not matter.
 *
 * Return: a number as from strcmp(): 0 when the names are the same.
 */
int bazo_proc_env_cmp(const char *a, const char *b);

/**
 * bazo_proc_spawn() - Start a program file.
 * @proc: The program. The function does not search for it.
 * @file: Path of the file. A relative path starts at @proc->dir.
 * @env:  The whole environment. The function can change the order.
 * @ends: Three streams, all NULL. For a BAZO_PROC_PIPE, set to the end of
 *        the caller: 0 is for stdin, 1 for stdout and 2 for stderr. The
 *        caller closes them, also on an error.
 * @id:   Set to the number of the process on POSIX, or to its handle on
 *        Windows. It is never 0.
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_proc_spawn(const struct bazo_proc *proc, const char *file,
		    struct bazo_svec *env, FILE **ends, intptr_t *id)
	BAZO_MUST_CHECK;

/**
 * bazo_proc_find_ended() - Wait until one of several programs has ended.
 * @procs: The programs. At least one of them runs.
 * @nr:    Number of elements in @procs.
 *
 * The program still needs a bazo_proc_reap().
 *
 * Return: the index of the program. When the system cannot tell which one has
 * ended, it is the index of any program that runs.
 */
size_t bazo_proc_find_ended(const struct bazo_proc *procs, size_t nr);

/**
 * bazo_proc_reap() - Wait for the end of a process.
 * @id:     From bazo_proc_spawn(). It is not valid after the call.
 * @status: Set as in bazo_proc_wait().
 *
 * Return: 0, or a BAZO_E* code.
 */
int bazo_proc_reap(intptr_t id, int *status) BAZO_MUST_CHECK;

#endif
