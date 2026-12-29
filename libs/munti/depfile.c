#include <string.h>

#include "bazo/io/io.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/internal.h"

/* Is c between two names? The 0 byte at the end of the text is too. */
static int is_space(char c)
{
	return strchr(" \t\r\n", c) != NULL;
}

/*
 * A depfile is a makefile with rules such as `log.o: log.c log.h`. The names
 * after the ':' are the ones that count.
 */
int munti_read_depfile(const char *path, struct bazo_svec *names)
{
	struct bazo_sbuf text = BAZO_SBUF_INIT;
	struct bazo_sbuf name = BAZO_SBUF_INIT;
	int is_dep = 0;
	char *p;
	int err;

	err = bazo_read_file(path, &text);
	/* A line that ends with '\' goes on in the next line. */
	for (p = text.buf; (p = strchr(p, '\\')); p++)
		if (p[1] == '\n' || (p[1] == '\r' && p[2] == '\n')) {
			while (*p != '\n')
				*p++ = ' ';
			*p = ' ';
		}
	for (p = text.buf; !err; p++) {
		if (*p == ':' && !is_dep && is_space(p[1])) {
			/* The name before it is the output. */
			bazo_sbuf_setlen(&name, 0);
			is_dep = 1;
		} else if (!is_space(*p)) {
			/* GCC writes `\ `, `\#`, `\:` and `$$`. */
			if ((*p == '\\' && p[1] && strchr(" \t#:", p[1])) ||
			    (*p == '$' && p[1] == '$'))
				p++;
			err = bazo_sbuf_addch(&name, *p);
		} else {
			if (is_dep && name.len)
				err = bazo_svec_push(names, name.buf);
			bazo_sbuf_setlen(&name, 0);
			if (*p == '\n')
				is_dep = 0;
			if (!*p)
				break;
		}
	}
	bazo_sbuf_release(&text);
	bazo_sbuf_release(&name);
	return err;
}
