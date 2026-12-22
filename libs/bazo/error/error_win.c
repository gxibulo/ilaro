#include <stdint.h>
#include <stdio.h>

#include <io.h>
#include <windows.h>

#include "bazo/error/error.h"
#include "bazo/error/error_win.h"
#include "bazo/error/internal.h"
#include "bazo/utf16/utf16.h"

int bazo_error_from_win32(DWORD err)
{
	switch (err) {
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
	case ERROR_INVALID_DRIVE:
	case ERROR_BAD_NETPATH:
	case ERROR_BAD_NET_NAME:
	case ERROR_INVALID_NAME:
	case ERROR_BAD_PATHNAME:
		return BAZO_ENOENT;
	case ERROR_ACCESS_DENIED:
	case ERROR_SHARING_VIOLATION:
	case ERROR_LOCK_VIOLATION:
	case ERROR_CANT_ACCESS_FILE:
	case ERROR_ELEVATION_REQUIRED:
		return BAZO_EACCES;
	case ERROR_ALREADY_EXISTS:
	case ERROR_FILE_EXISTS:
		return BAZO_EEXIST;
	case ERROR_DIRECTORY:
		return BAZO_ENOTDIR;
	case ERROR_DIR_NOT_EMPTY:
		return BAZO_ENOTEMPTY;
	case ERROR_FILENAME_EXCED_RANGE:
		return BAZO_ENAMETOOLONG;
	case ERROR_CANT_RESOLVE_FILENAME:
		return BAZO_ELOOP;
	case ERROR_TOO_MANY_OPEN_FILES:
		return BAZO_EMFILE;
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:
	case ERROR_COMMITMENT_LIMIT:
		return BAZO_ENOMEM;
	case ERROR_DISK_FULL:
	case ERROR_HANDLE_DISK_FULL:
		return BAZO_ENOSPC;
	case ERROR_WRITE_PROTECT:
		return BAZO_EROFS;
	case ERROR_NOT_SAME_DEVICE:
		return BAZO_EXDEV;
	case ERROR_BAD_EXE_FORMAT:
	case ERROR_EXE_MACHINE_TYPE_MISMATCH:
		return BAZO_ENOEXEC;
	case ERROR_NO_PROC_SLOTS:
	case ERROR_NOT_ENOUGH_QUOTA:
		return BAZO_EAGAIN;
	case ERROR_INVALID_PARAMETER:
		return BAZO_EINVAL;
	default:
		return BAZO_EIO;
	}
}

void bazo_error_write(const char *buf, size_t len)
{
	uint16_t w[1024];
	int fd = _fileno(stderr);
	HANDLE h = fd < 0 ? NULL : (HANDLE)_get_osfhandle(fd);
	DWORD mode;
	DWORD done;
	size_t n;

	fflush(stderr);
	/* len bytes give at most len units, so 1024 bytes fit in w. */
	n = bazo_utf16_from_utf8(w, sizeof(w) / sizeof(*w), buf, len);
	if (GetConsoleMode(h, &mode) && n <= sizeof(w) / sizeof(*w)) {
		WriteConsoleW(h, w, (DWORD)n, &done, NULL);
		return;
	}
	fwrite(buf, 1, len, stderr);
	fflush(stderr);
}
