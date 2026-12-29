#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bazo/io/io.h"
#include "bazo/os/os.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/munti.h"

static const char usage[] =
	"usage: munti [-f FILE] [-j N] [NAME=VALUE]... [TARGET]...\n";

/* Read a number from 1. Return 0 when the text is something else. */
static size_t read_nr(const char *s)
{
	return s[strspn(s, "0123456789")] ? 0 : strtoul(s, NULL, 10);
}

int bazo_main(int argc, char **argv)
{
	struct munti_opts opts = MUNTI_OPTS_INIT;
	struct bazo_svec targets = BAZO_SVEC_INIT;
	struct bazo_svec values = BAZO_SVEC_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const char *path = "build.arbo";
	const char *val;
	char opt;
	int is_wrong = 0;
	int err = 0;
	int i;

	for (i = 1; !err && !is_wrong && i < argc; i++) {
		if (argv[i][0] != '-') {
			err = bazo_svec_push(strchr(argv[i], '=') ? &values :
								    &targets,
					     argv[i]);
			continue;
		}
		/* The value is in the same argument, or it is the next one. */
		opt = argv[i][1];
		val = opt && argv[i][2] ? argv[i] + 2 : argv[++i];
		if (opt == 'f' && val) {
			path = val;
		} else if (opt == 'j' && val) {
			opts.jobs = read_nr(val);
			is_wrong = !opts.jobs;
		} else {
			is_wrong = 1;
		}
	}
	opts.targets = targets.v;
	opts.values = values.v;
	opts.out = stdout;
	if (!err && !is_wrong)
		err = munti_build_file(path, &opts, &msg);
	if (is_wrong)
		bazo_fputs(stderr, usage);
	if (err)
		bazo_fprintf(stderr, "fatal: %s\n",
			     msg.len ? msg.buf : munti_strerror(err));
	bazo_svec_release(&targets);
	bazo_svec_release(&values);
	bazo_sbuf_release(&msg);
	return err || is_wrong ? 1 : 0;
}
