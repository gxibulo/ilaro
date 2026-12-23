/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include <signal.h>

#include "bazo/os/os.h"

int main(int argc, char **argv)
{
	/*
	 * When the caller of this program ignores SIGCHLD, this program does
	 * too. Then waitpid() cannot get the exit code of another program.
	 */
	signal(SIGCHLD, SIG_DFL);
	return bazo_main(argc, argv);
}
