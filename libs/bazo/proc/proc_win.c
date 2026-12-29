#include <fcntl.h>
#include <io.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/error/error_win.h"
#include "bazo/path/path.h"
#include "bazo/proc/internal.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "bazo/utf16/utf16.h"

/* The longest command line that Windows takes, with the 0 at its end. */
#define MAX_LINE 32767

const char bazo_proc_path_sep = ';';
const char *const bazo_proc_endings[] = { ".exe", "", NULL };

int bazo_proc_can_run(const char *path)
{
	size_t len = strlen(path);

	return len >= 4 && (!_stricmp(path + len - 4, ".exe") ||
			    !_stricmp(path + len - 4, ".com"));
}

/* Return len bytes of s in UTF-16, with a 0 at the end, or NULL. */
static uint16_t *wide(const char *s, size_t len)
{
	uint16_t *w = bazo_calloc(len + 1, sizeof(*w));

	/* len bytes give at most len units, and calloc() wrote the 0. */
	if (w)
		bazo_utf16_from_utf8(w, len, s, len);
	return w;
}

int bazo_proc_environ(struct bazo_svec *env)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	uint16_t *all = GetEnvironmentStringsW();
	uint16_t *w;
	size_t len;
	size_t n;
	int err = all ? 0 : BAZO_ENOMEM;

	for (w = all; !err && *w; w += len + 1) {
		len = wcslen(w);
		n = bazo_utf16_to_utf8(NULL, 0, w, len);
		err = bazo_sbuf_grow(&sb, n);
		if (!err) {
			bazo_utf16_to_utf8(sb.buf, n, w, len);
			bazo_sbuf_setlen(&sb, n);
			err = bazo_svec_push(env, sb.buf);
		}
	}
	if (all)
		FreeEnvironmentStringsW(all);
	bazo_sbuf_release(&sb);
	return err;
}

/* Get byte i of a name in upper case, or 0 after its end. */
static int name_byte(const char *s, size_t i)
{
	/* Windows has variables such as "=C:", so a name can start with "=". */
	if (s[i] == '=' && i)
		return 0;
	return s[i] >= 'a' && s[i] <= 'z' ? s[i] - 'a' + 'A' :
					    (unsigned char)s[i];
}

int bazo_proc_env_cmp(const char *a, const char *b)
{
	size_t i = 0;

	while (name_byte(a, i) && name_byte(a, i) == name_byte(b, i))
		i++;
	return name_byte(a, i) - name_byte(b, i);
}

static int cmp_vars(const void *a, const void *b)
{
	return bazo_proc_env_cmp(*(const char *const *)a,
				 *(const char *const *)b);
}

/* Get the environment block: each string and its 0, and a 0 at the end. */
static int make_block(uint16_t **block, struct bazo_svec *env)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	size_t i;
	int err = 0;

	/* Windows wants the variables sorted by their names. */
	if (env->nr)
		qsort(env->v, env->nr, sizeof(*env->v), cmp_vars);
	for (i = 0; !err && i < env->nr; i++)
		err = bazo_sbuf_add(&sb, env->v[i], strlen(env->v[i]) + 1);
	/* An empty block needs two. wide() adds one more. */
	if (!err)
		err = bazo_sbuf_addch(&sb, '\0');
	if (!err) {
		*block = wide(sb.buf, sb.len);
		err = *block ? 0 : BAZO_ENOMEM;
	}
	bazo_sbuf_release(&sb);
	return err;
}

/*
 * Add an argument to a command line. The new program splits the line itself.
 * Almost all programs do it as the C library of Microsoft: a '"' starts and
 * ends a part where a space does not split, and '\' is special only before a
 * '"'. So a '"' becomes '\"', and each '\' before it becomes two.
 */
static int add_arg(struct bazo_sbuf *sb, const char *arg)
{
	/* Some programs replace "*" and "?" with files, but not in quotes. */
	int quote = !*arg || strpbrk(arg, " \t\r\n\v\f*?{'") != NULL;
	size_t n = 0;
	int err = sb->len ? bazo_sbuf_addch(sb, ' ') : 0;

	if (!err && quote)
		err = bazo_sbuf_addch(sb, '"');
	for (; !err && *arg; arg++) {
		if (*arg == '"')
			for (n++; !err && n; n--)
				err = bazo_sbuf_addch(sb, '\\');
		n = *arg == '\\' ? n + 1 : 0;
		if (!err)
			err = bazo_sbuf_addch(sb, *arg);
	}
	if (!quote)
		return err;
	for (; !err && n; n--)
		err = bazo_sbuf_addch(sb, '\\');
	return err ? err : bazo_sbuf_addch(sb, '"');
}

static int make_line(uint16_t **line, const char *const *argv)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	int err = 0;

	for (; !err && *argv; argv++)
		err = add_arg(&sb, *argv);
	if (!err) {
		*line = wide(sb.buf, sb.len);
		err = *line ? 0 : BAZO_ENOMEM;
	}
	if (!err && wcslen(*line) >= MAX_LINE)
		err = BAZO_E2BIG;
	bazo_sbuf_release(&sb);
	return err;
}

/*
 * Get the full path of path in dir, which can be NULL. CreateProcessW() does
 * not look for the program in the new current directory, and it wants the
 * full path of that directory.
 */
static int full_path(uint16_t **full, const char *dir, const char *path)
{
	struct bazo_sbuf sb = BAZO_SBUF_INIT;
	uint16_t *w = NULL;
	DWORD n;
	int err = dir ? bazo_sbuf_addstr(&sb, dir) : 0;

	if (!err)
		err = bazo_path_join(&sb, path);
	if (!err) {
		w = wide(sb.buf, sb.len);
		err = w ? 0 : BAZO_ENOMEM;
	}
	if (!err) {
		/* First only the size, with the 0 at the end. */
		n = GetFullPathNameW(w, 0, NULL, NULL);
		*full = bazo_calloc(n, sizeof(**full));
		if (!*full)
			err = BAZO_ENOMEM;
		else if (!GetFullPathNameW(w, n, *full, NULL))
			err = bazo_error_from_win32(GetLastError());
	}
	free(w);
	bazo_sbuf_release(&sb);
	return err;
}

/* Make a pipe: *h is for the program, and *end for the caller. */
static int open_pipe(int i, HANDLE *h, FILE **end)
{
	HANDLE p[2];
	int fd;

	/* As large as on Linux. No program can inherit the two handles yet. */
	if (!CreatePipe(&p[0], &p[1], NULL, 65536))
		return bazo_error_from_win32(GetLastError());
	/* The program reads from stdin, and writes to the other two. */
	fd = _open_osfhandle((intptr_t)p[i == 0], _O_BINARY | _O_NOINHERIT);
	if (fd >= 0) {
		*end = _fdopen(fd, i ? "rb" : "wb");
		if (*end) {
			*h = p[i != 0];
			SetHandleInformation(*h, HANDLE_FLAG_INHERIT,
					     HANDLE_FLAG_INHERIT);
			return 0;
		}
		_close(fd);
	} else {
		CloseHandle(p[i == 0]);
	}
	CloseHandle(p[i != 0]);
	return BAZO_EMFILE;
}

/*
 * Get a handle for stream i of the program, which it can inherit. The handles
 * of the streams before i are in h already.
 */
static int open_stream(FILE *fp, int i, HANDLE *h, FILE **end)
{
	static const DWORD ids[3] = {
		STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE
	};
	SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
	HANDLE me = GetCurrentProcess();
	HANDLE from;

	if (fp == BAZO_PROC_PIPE)
		return open_pipe(i, &h[i], end);
	if (fp == BAZO_PROC_DEVNULL) {
		from = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
				   FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
				   OPEN_EXISTING, 0, NULL);
		if (from == INVALID_HANDLE_VALUE)
			return bazo_error_from_win32(GetLastError());
		h[i] = from;
		return 0;
	}
	if (!fp) {
		from = GetStdHandle(ids[i]);
	} else if (fp == BAZO_PROC_STDOUT) {
		from = h[1];
	} else {
		if (i)
			fflush(fp);
		from = (HANDLE)_get_osfhandle(_fileno(fp));
	}
	/*
	 * 0 and negative values are not files. DuplicateHandle() would take
	 * -1, because this value also means "this process".
	 */
	if ((intptr_t)from > 0 &&
	    DuplicateHandle(me, from, me, &h[i], 0, TRUE,
			    DUPLICATE_SAME_ACCESS))
		return 0;
	h[i] = NULL;
	/* A caller without a console can have no stdin, stdout and stderr. */
	return fp && fp != BAZO_PROC_STDOUT ? BAZO_EINVAL : 0;
}

/* Start a program. It gets the handles in h, and no other handle. */
static int create(const uint16_t *file, uint16_t *line, uint16_t *block,
		  const uint16_t *dir, const HANDLE *h, intptr_t *id)
{
	STARTUPINFOEXW si;
	PROCESS_INFORMATION pi;
	HANDLE list[3];
	SIZE_T size = 0;
	size_t n = 0;
	int i;
	int err = 0;

	for (i = 0; i < 3; i++)
		if (h[i])
			list[n++] = h[i];
	InitializeProcThreadAttributeList(NULL, 1, 0, &size);
	memset(&si, 0, sizeof(si));
	si.StartupInfo.cb = sizeof(si);
	si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput = h[0];
	si.StartupInfo.hStdOutput = h[1];
	si.StartupInfo.hStdError = h[2];
	si.lpAttributeList = bazo_malloc(size);
	if (!si.lpAttributeList)
		return BAZO_ENOMEM;
	if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0,
					       &size)) {
		err = bazo_error_from_win32(GetLastError());
		free(si.lpAttributeList);
		return err;
	}
	if ((n && !UpdateProcThreadAttribute(si.lpAttributeList, 0,
					     PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
					     list, n * sizeof(*list), NULL,
					     NULL)) ||
	    !CreateProcessW(file, line, NULL, NULL, n > 0,
			    CREATE_UNICODE_ENVIRONMENT |
			    EXTENDED_STARTUPINFO_PRESENT,
			    block, dir, &si.StartupInfo, &pi)) {
		err = bazo_error_from_win32(GetLastError());
	} else {
		CloseHandle(pi.hThread);
		*id = (intptr_t)pi.hProcess;
	}
	DeleteProcThreadAttributeList(si.lpAttributeList);
	free(si.lpAttributeList);
	return err;
}

/* Test if a file is a script of cmd.exe. */
static int is_batch(const uint16_t *file)
{
	size_t len = wcslen(file);

	return len >= 4 && (!_wcsicmp(file + len - 4, L".bat") ||
			    !_wcsicmp(file + len - 4, L".cmd"));
}

int bazo_proc_spawn(const struct bazo_proc *proc, const char *file,
		    struct bazo_svec *env, FILE **ends, intptr_t *id)
{
	FILE *const std[3] = { proc->in, proc->out, proc->err };
	HANDLE h[3] = { NULL, NULL, NULL };
	uint16_t *wfile = NULL;
	uint16_t *line = NULL;
	uint16_t *block = NULL;
	uint16_t *dir = NULL;
	int i;
	int err;

	if ((err = full_path(&wfile, proc->dir, file)) ||
	    (err = make_line(&line, proc->argv)) ||
	    (err = make_block(&block, env)) ||
	    (proc->dir && (err = full_path(&dir, NULL, proc->dir))))
		goto out;
	/* Windows would run cmd.exe, which splits the line in its own way. */
	if (is_batch(wfile)) {
		err = GetFileAttributesW(wfile) == INVALID_FILE_ATTRIBUTES ?
		      bazo_error_from_win32(GetLastError()) : BAZO_ENOEXEC;
		goto out;
	}
	for (i = 0; !err && i < 3; i++)
		err = open_stream(std[i], i, h, &ends[i]);
	if (!err)
		err = create(wfile, line, block, dir, h, id);
	for (i = 0; i < 3; i++)
		if (h[i])
			CloseHandle(h[i]);
out:
	free(dir);
	free(block);
	free(line);
	free(wfile);
	return err;
}

size_t bazo_proc_find_ended(const struct bazo_proc *procs, size_t nr)
{
	HANDLE h[MAXIMUM_WAIT_OBJECTS];
	size_t which[MAXIMUM_WAIT_OBJECTS];
	size_t i = 0;
	DWORD time = INFINITE;
	DWORD ret;
	DWORD n;

	for (;;) {
		for (n = 0; i < nr && n < MAXIMUM_WAIT_OBJECTS; i++) {
			if (procs[i].id) {
				which[n] = i;
				h[n++] = (HANDLE)procs[i].id;
			}
		}
		/*
		 * One call takes at most 64 processes. When there are more,
		 * each call waits only 10 ms, and then the next ones have their
		 * turn.
		 */
		if (i < nr)
			time = 10;
		if (n) {
			ret = WaitForMultipleObjects(n, h, FALSE, time);
			if (ret < WAIT_OBJECT_0 + n)
				return which[ret - WAIT_OBJECT_0];
			if (ret == WAIT_FAILED)
				return which[0];
		}
		if (i == nr)
			i = 0;
	}
}

int bazo_proc_reap(intptr_t id, int *status)
{
	HANDLE h = (HANDLE)id;
	DWORD code;
	int err = 0;

	if (WaitForSingleObject(h, INFINITE) == WAIT_FAILED ||
	    !GetExitCodeProcess(h, &code))
		err = bazo_error_from_win32(GetLastError());
	else
		*status = (int)code;
	CloseHandle(h);
	return err;
}

size_t bazo_proc_nr_cpus(void)
{
	DWORD nr = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);

	return nr ? nr : 1;
}
