/* Before any #include, so that the C library declares the POSIX functions. */
#define _POSIX_C_SOURCE 200809L

#include "bazo/os/os.h"

int main(int argc, char **argv)
{
	return bazo_main(argc, argv);
}
