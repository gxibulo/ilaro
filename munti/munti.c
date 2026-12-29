#include <stdio.h>
#include <string.h>

#include "bazo/io/io.h"
#include "bazo/os/os.h"
#include "bazo/sbuf/sbuf.h"
#include "bazo/svec/svec.h"
#include "munti/munti.h"

static const char usage[] =
	"usage: munti [-f FILE] [NAME=VALUE]... [TARGET]...\n";

int bazo_main(int argc, char **argv)
{
	struct munti_opts opts = MUNTI_OPTS_INIT;
	struct bazo_svec targets = BAZO_SVEC_INIT;
	struct bazo_svec values = BAZO_SVEC_INIT;
	struct bazo_sbuf msg = BAZO_SBUF_INIT;
	const char *path = "build.arbo";
	int is_wrong;
	int err = 0;
	int i;

	for (i = 1; !err && i < argc; i++) {
		if (!strcmp(argv[i], "-f") && i + 1 < argc)
			path = argv[++i];
		else if (argv[i][0] == '-')
			break;
		else if (strchr(argv[i], '='))
			err = bazo_svec_push(&values, argv[i]);
		else
			err = bazo_svec_push(&targets, argv[i]);
	}
	/* The loop stops at an option that munti does not have. */
	is_wrong = !err && i < argc;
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
