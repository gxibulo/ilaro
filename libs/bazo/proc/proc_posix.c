/*
 * Before any #include. The C library then declares the POSIX functions, as
 * with _POSIX_C_SOURCE, and also posix_spawn_file_actions_addchdir_np() and
 * sched_getaffinity().
 */
#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "bazo/error/error.h"
#include "bazo/proc/internal.h"
#include "bazo/svec/svec.h"

/* The environment of the caller. In POSIX, no header declares it. */
extern char **environ;

const char bazo_proc_path_sep = ':';
const char *const bazo_proc_endings[] = { "", NULL };

int bazo_proc_can_run(const char *path)
{
	return !access(path, X_OK);
}

int bazo_proc_environ(struct bazo_svec *env)
{
	char **v;
	int err = 0;

	for (v = environ; !err && v && *v; v++)
		err = bazo_svec_push(env, *v);
	return err;
}

int bazo_proc_env_cmp(const char *a, const char *b)
{
	size_t n = strcspn(a, "=");
	size_t m = strcspn(b, "=");
	int ret = memcmp(a, b, n < m ? n : m);

	return ret ? ret : (n > m) - (n < m);
}

/*
 * Replace fd with one that is 3 or more, because 0, 1 and 2 are the streams
 * of the program. No program gets the new one by itself.
 */
static int move(int *fd)
{
	int old = *fd;
	int e = 0;

	*fd = fcntl(old, F_DUPFD_CLOEXEC, 3);
	if (*fd < 0)
		e = errno;
	close(old);
	return e;
}

/* Make a pipe: *fd is for the program, and *end for the caller. */
static int open_pipe(int i, int *fd, FILE **end)
{
	int p[2];
	int e;

	if (pipe(p))
		return errno;
	e = move(&p[0]);
	if (!e)
		e = move(&p[1]);
	/* The program reads from stdin, and writes to the other two. */
	if (!e) {
		*end = fdopen(p[i == 0], i ? "r" : "w");
		if (!*end)
			e = errno;
	}
	if (!e) {
		*fd = p[i != 0];
		return 0;
	}
	if (p[0] >= 0)
		close(p[0]);
	if (p[1] >= 0)
		close(p[1]);
	return e;
}

/* Get a file descriptor for stream i of the program. */
static int open_stream(FILE *fp, int i, int *fd, FILE **end)
{
	if (fp == BAZO_PROC_PIPE)
		return open_pipe(i, fd, end);
	if (fp == BAZO_PROC_DEVNULL) {
		*fd = open("/dev/null", O_RDWR | O_CLOEXEC);
		return *fd < 0 ? errno : move(fd);
	}
	if (i)
		fflush(fp);
	*fd = fcntl(fileno(fp), F_DUPFD_CLOEXEC, 3);
	return *fd < 0 ? errno : 0;
}

int bazo_proc_spawn(const struct bazo_proc *proc, const char *file,
		    struct bazo_svec *env, FILE **ends, intptr_t *id)
{
	FILE *const std[3] = { proc->in, proc->out, proc->err };
	int fd[3] = { -1, -1, -1 };
	posix_spawn_file_actions_t fa;
	pid_t pid;
	int i;
	int e = posix_spawn_file_actions_init(&fa);

	if (e)
		return bazo_error_from_errno(e);
	/* The program does these actions in this order, before it starts. */
	for (i = 0; !e && i < 3; i++) {
		if (std[i] == BAZO_PROC_STDOUT) {
			e = posix_spawn_file_actions_adddup2(&fa, 1, i);
		} else if (std[i]) {
			e = open_stream(std[i], i, &fd[i], &ends[i]);
			if (!e)
				e = posix_spawn_file_actions_adddup2(&fa,
								     fd[i], i);
		}
	}
	if (!e && proc->dir)
		e = posix_spawn_file_actions_addchdir_np(&fa, proc->dir);
	if (!e)
		e = posix_spawn(&pid, file, &fa, NULL,
				(char *const *)proc->argv,
				(char *const *)env->v);
	if (!e)
		*id = pid;
	posix_spawn_file_actions_destroy(&fa);
	for (i = 0; i < 3; i++)
		if (fd[i] >= 0)
			close(fd[i]);
	return e ? bazo_error_from_errno(e) : 0;
}

/*
 * The caller can have other children too, for example from another thread.
 * WNOWAIT leaves them, and their status, as they are.
 */
size_t bazo_proc_find_ended(const struct bazo_proc *procs, size_t nr)
{
	const struct timespec pause = { 0, 10000000 };
	siginfo_t info;
	int is_first;
	size_t i;

	for (is_first = 1;; is_first = 0) {
		for (i = 0; i < nr; i++) {
			if (!procs[i].id)
				continue;
			info.si_pid = 0;
			/* An error: the system has lost the status. */
			if (waitid(P_PID, (id_t)procs[i].id, &info,
				   WEXITED | WNOHANG | WNOWAIT) || info.si_pid)
				return i;
		}
		/*
		 * This waits until any child has ended. It returns at once as
		 * long as nobody has waited for another child that has ended.
		 */
		if (!is_first)
			nanosleep(&pause, NULL);
		waitid(P_ALL, 0, &info, WEXITED | WNOWAIT);
	}
}

int bazo_proc_reap(intptr_t id, int *status)
{
	int st;

	while (waitpid((pid_t)id, &st, 0) < 0)
		if (errno != EINTR)
			return bazo_error_from_errno(errno);
	*status = WIFSIGNALED(st) ? 128 + WTERMSIG(st) : WEXITSTATUS(st);
	return 0;
}

size_t bazo_proc_nr_cpus(void)
{
	long nr = 0;
#ifdef CPU_COUNT
	cpu_set_t set;

	/* Linux can let a program use only some of the CPUs. */
	if (!sched_getaffinity(0, sizeof(set), &set))
		nr = CPU_COUNT(&set);
#endif
	if (nr < 1)
		nr = sysconf(_SC_NPROCESSORS_ONLN);
	return nr < 1 ? 1 : (size_t)nr;
}
