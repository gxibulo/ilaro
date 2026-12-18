#ifndef BAZO_OS_H
#define BAZO_OS_H

/**
 * bazo_main() - The start of the program.
 * @argc: Number of arguments.
 * @argv: The arguments in UTF-8, followed by NULL.
 *
 * The program defines this function, not os. os defines main(), or
 * wmain() on Windows, which calls it.
 *
 * Return: the exit status of the program.
 */
int bazo_main(int argc, char **argv);

#endif
