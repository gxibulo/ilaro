#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/error/error_win.h"
#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/utf16/utf16.h"

/* Return s in UTF-16, with a 0 at the end, or NULL. Free it with free(). */
static uint16_t *wide(const char *s)
{
	size_t len = strlen(s);
	uint16_t *w = bazo_calloc(len + 1, sizeof(*w));

	/* len bytes give at most len units, and calloc() wrote the 0. */
	if (w)
		bazo_utf16_from_utf8(w, len, s, len);
	return w;
}

int bazo_fopen(FILE **fp, const char *path, const char *mode)
{
	uint16_t wmode[8];
	uint16_t *w;
	size_t i;
	size_t n = 2;
	FILE *f;
	int err = 0;

	if (strlen(mode) > 5)
		return BAZO_EINVAL;
	/* Put 'b' after the first letter: "r" gives "rb", "w+" gives "wb+". */
	wmode[0] = (unsigned char)mode[0];
	wmode[1] = 'b';
	for (i = 1; mode[0] && mode[i]; i++)
		if (mode[i] != 'b')
			wmode[n++] = (unsigned char)mode[i];
	wmode[n] = 0;
	w = wide(path);
	if (!w)
		return BAZO_ENOMEM;
	errno = 0;
	f = _wfopen(w, wmode);
	if (f)
		*fp = f;
	else
		err = bazo_error_from_errno(errno);
	free(w);
	return err;
}

/*
 * Open a file or a directory, only to get data about it. For a link, this
 * opens the target of the link.
 */
static HANDLE open_info(const uint16_t *w)
{
	return CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE |
			   FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
			   FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

int bazo_stat(const char *path, struct bazo_stat *st)
{
	uint16_t *w = wide(path);
	WIN32_FILE_ATTRIBUTE_DATA a;
	BY_HANDLE_FILE_INFORMATION h;
	HANDLE fh;
	DWORD err = 0;
	uint64_t t;

	if (!w)
		return BAZO_ENOMEM;
	if (!GetFileAttributesExW(w, GetFileExInfoStandard, &a)) {
		err = GetLastError();
	} else if (a.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
		/* A link. The data is about the link, so open its target. */
		fh = open_info(w);
		if (fh == INVALID_HANDLE_VALUE ||
		    !GetFileInformationByHandle(fh, &h)) {
			err = GetLastError();
		} else {
			a.dwFileAttributes = h.dwFileAttributes;
			a.ftLastWriteTime = h.ftLastWriteTime;
			a.nFileSizeHigh = h.nFileSizeHigh;
			a.nFileSizeLow = h.nFileSizeLow;
		}
		if (fh != INVALID_HANDLE_VALUE)
			CloseHandle(fh);
	}
	free(w);
	if (err)
		return bazo_error_from_win32(err);
	st->type = a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ?
		   BAZO_STAT_DIR : BAZO_STAT_FILE;
	st->size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
	/*
	 * 100 ns units since 1601-01-01, which is 11644473600 s before 1970.
	 * t is unsigned, so t % 10000000 is not negative before 1970 either.
	 */
	t = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 |
	    a.ftLastWriteTime.dwLowDateTime;
	st->mtime.sec = (int64_t)(t / 10000000) - 11644473600LL;
	st->mtime.nsec = (long)(t % 10000000) * 100;
	return 0;
}

/* Get the id of an open file: its volume, and its number there. */
static DWORD get_id(HANDLE fh, FILE_ID_INFO *id)
{
	BY_HANDLE_FILE_INFORMATION h;
	DWORD err;

	if (GetFileInformationByHandleEx(fh, FileIdInfo, id, sizeof(*id)))
		return 0;
	err = GetLastError();
	if (err != ERROR_NOT_SUPPORTED && err != ERROR_INVALID_PARAMETER)
		return err;
	/* Not every file system has numbers of 128 bits. */
	if (!GetFileInformationByHandle(fh, &h))
		return GetLastError();
	memset(id, 0, sizeof(*id));
	id->VolumeSerialNumber = h.dwVolumeSerialNumber;
	memcpy(id->FileId.Identifier, &h.nFileIndexHigh, 4);
	memcpy(id->FileId.Identifier + 4, &h.nFileIndexLow, 4);
	return 0;
}

/* Open a path and get the id of its file. The caller closes *fh. */
static int open_id(const char *path, HANDLE *fh, FILE_ID_INFO *id)
{
	uint16_t *w = wide(path);
	DWORD err;

	if (!w)
		return BAZO_ENOMEM;
	*fh = open_info(w);
	err = *fh == INVALID_HANDLE_VALUE ? GetLastError() : get_id(*fh, id);
	free(w);
	return err ? bazo_error_from_win32(err) : 0;
}

int bazo_same_file(const char *a, const char *b, int *same)
{
	HANDLE fa = INVALID_HANDLE_VALUE;
	HANDLE fb = INVALID_HANDLE_VALUE;
	FILE_ID_INFO ia;
	FILE_ID_INFO ib;
	int err;

	/*
	 * Both files stay open until the ids are compared. Windows can give
	 * the id of a file that is not open to another file.
	 */
	err = open_id(a, &fa, &ia);
	if (!err)
		err = open_id(b, &fb, &ib);
	if (!err)
		*same = !memcmp(&ia, &ib, sizeof(ia));
	if (fa != INVALID_HANDLE_VALUE)
		CloseHandle(fa);
	if (fb != INVALID_HANDLE_VALUE)
		CloseHandle(fb);
	return err;
}

int bazo_file_id(const char *path, struct bazo_sbuf *sb)
{
	HANDLE fh = INVALID_HANDLE_VALUE;
	size_t len = sb->len;
	FILE_ID_INFO id;
	size_t i;
	int err;

	err = open_id(path, &fh, &id);
	if (fh != INVALID_HANDLE_VALUE)
		CloseHandle(fh);
	for (i = 0; !err && i < sizeof(id); i++)
		err = bazo_sbuf_addf(sb, "%02x",
				     (unsigned)((unsigned char *)&id)[i]);
	if (err)
		bazo_sbuf_setlen(sb, len);
	return err;
}

int bazo_mkdir(const char *path)
{
	uint16_t *w = wide(path);
	DWORD err = 0;

	if (!w)
		return BAZO_ENOMEM;
	if (!CreateDirectoryW(w, NULL))
		err = GetLastError();
	free(w);
	return err ? bazo_error_from_win32(err) : 0;
}

int bazo_remove(const char *path)
{
	uint16_t *w = wide(path);
	DWORD err = 0;
	DWORD a;

	if (!w)
		return BAZO_ENOMEM;
	a = GetFileAttributesW(w);
	if (a == INVALID_FILE_ATTRIBUTES) {
		err = GetLastError();
	} else {
		/* Windows does not remove a read-only file, but POSIX does. */
		if (a & FILE_ATTRIBUTE_READONLY)
			SetFileAttributesW(w, FILE_ATTRIBUTE_NORMAL);
		/* A link to a directory has this attribute too. */
		if (!(a & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryW(w) :
						     DeleteFileW(w)))
			err = GetLastError();
	}
	free(w);
	return err ? bazo_error_from_win32(err) : 0;
}
