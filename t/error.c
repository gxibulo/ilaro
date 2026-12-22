#include <errno.h>
#include <string.h>

#include "bazo/error/error.h"
#include "test.h"

static void text(void)
{
	int err;

	for (err = BAZO_EIO; err < 0; err++)
		check(strcmp(bazo_strerror(err), "Unknown error"));
	check(!strcmp(bazo_strerror(0), "Success"));
	/* BAZO_EIO is the last code, so the value after it has no text. */
	check(!strcmp(bazo_strerror(BAZO_EIO - 1), "Unknown error"));
}

static void from_errno(void)
{
	check(bazo_error_from_errno(ENOMEM) == BAZO_ENOMEM);
	check(bazo_error_from_errno(EINVAL) == BAZO_EINVAL);
	check(bazo_error_from_errno(ENOENT) == BAZO_ENOENT);
	check(bazo_error_from_errno(EEXIST) == BAZO_EEXIST);
	check(bazo_error_from_errno(EACCES) == BAZO_EACCES);
	check(bazo_error_from_errno(EPERM) == BAZO_EACCES);
	check(bazo_error_from_errno(ENOTDIR) == BAZO_ENOTDIR);
	check(bazo_error_from_errno(EISDIR) == BAZO_EISDIR);
	check(bazo_error_from_errno(ENOTEMPTY) == BAZO_ENOTEMPTY);
	check(bazo_error_from_errno(ENAMETOOLONG) == BAZO_ENAMETOOLONG);
	check(bazo_error_from_errno(ELOOP) == BAZO_ELOOP);
	check(bazo_error_from_errno(EMFILE) == BAZO_EMFILE);
	check(bazo_error_from_errno(ENFILE) == BAZO_EMFILE);
	check(bazo_error_from_errno(ENOSPC) == BAZO_ENOSPC);
	check(bazo_error_from_errno(EROFS) == BAZO_EROFS);
	check(bazo_error_from_errno(EXDEV) == BAZO_EXDEV);
	check(bazo_error_from_errno(E2BIG) == BAZO_E2BIG);
	check(bazo_error_from_errno(ENOEXEC) == BAZO_ENOEXEC);
	check(bazo_error_from_errno(EAGAIN) == BAZO_EAGAIN);
	check(bazo_error_from_errno(EIO) == BAZO_EIO);
	check(bazo_error_from_errno(0) == BAZO_EIO);
}

void test_error(void)
{
	test("error/text", text);
	test("error/from_errno", from_errno);
}
