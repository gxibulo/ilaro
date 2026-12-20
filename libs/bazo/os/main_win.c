#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

#include "bazo/alloc/alloc.h"
#include "bazo/error/error.h"
#include "bazo/os/os.h"
#include "bazo/utf16/utf16.h"

/* Return w in UTF-8, with a 0 at the end, or NULL. */
static char *narrow(const uint16_t *w)
{
	size_t len = wcslen(w);
	size_t n = bazo_utf16_to_utf8(NULL, 0, w, len);
	char *s = bazo_malloc(n + 1);

	if (!s)
		return NULL;
	bazo_utf16_to_utf8(s, n, w, len);
	s[n] = '\0';
	return s;
}

int wmain(int argc, wchar_t **wargv)
{
	char **argv = bazo_calloc((size_t)argc + 1, sizeof(*argv));
	int i;

	/* Write "\n" to a file or a pipe as it is, not as "\r\n". */
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
	_setmode(_fileno(stderr), _O_BINARY);
	if (!argv)
		goto fail;
	for (i = 0; i < argc; i++) {
		argv[i] = narrow(wargv[i]);
		if (!argv[i])
			goto fail;
	}
	return bazo_main(argc, argv);
fail:
	/* No caller can take an error code from wmain(). */
	bazo_die("cannot convert the arguments to UTF-8: %s",
		bazo_strerror(BAZO_ENOMEM));
}
