#ifndef T_TEST_H
#define T_TEST_H

/**
 * check() - Check that an expression is true.
 * @expr: The expression.
 *
 * When @expr is false, print the file, the line and @expr, and mark the
 * running test as failed. The test goes on.
 */
#define check(expr) \
	((expr) ? (void)0 : test_check_failed(__FILE__, __LINE__, #expr))

/**
 * test_check_failed() - Report a failed check. Use check() instead.
 * @file: File of the check.
 * @line: Line of the check.
 * @expr: Text of the expression.
 */
void test_check_failed(const char *file, int line, const char *expr);

/**
 * test() - Run one test.
 * @name: Name of the test: the module, "/" and the case, as "sbuf/add".
 * @fn:   The test.
 *
 * Runs @fn when the command line selects @name, and prints "ok N - name"
 * or "not ok N - name". After @fn, it turns test_fail_alloc() off.
 */
void test(const char *name, void (*fn)(void));

/**
 * test_fail_alloc() - Make an allocation fail.
 * @n: The @n-th call of bazo_malloc(), bazo_calloc() or bazo_realloc() from
 *     now returns NULL. 0 turns it off.
 *
 * Return: 0 when the call that was chosen before has failed, or when it was
 *         off. Else the number of calls that were left.
 */
int test_fail_alloc(int n);

/* The path of the test program: argv[0]. */
extern const char *test_program;

/**
 * test_proc_child() - Be a program that the tests of proc start.
 * @argc: Number of arguments after "--child".
 * @argv: The arguments after "--child", followed by NULL.
 *
 * Return: the exit code of the program.
 */
int test_proc_child(int argc, char **argv);

/**
 * test_signal_child() - Be a program that the tests of signal start.
 * @argc: Number of arguments after "--signal".
 * @argv: The arguments after "--signal", followed by NULL.
 *
 * Return: the exit code of the program.
 */
int test_signal_child(int argc, char **argv);

/**
 * test_munti_child() - Be a program that the tests of munti run as a command.
 * @argc: Number of arguments after "--munti".
 * @argv: The arguments after "--munti", followed by NULL.
 *
 * Return: the exit code of the program.
 */
int test_munti_child(int argc, char **argv);

/* The tests of each module of bazo, of arbo and of munti. */
void test_alloc(void);
void test_arbo(void);
void test_error(void);
void test_io(void);
void test_list(void);
void test_munti(void);
void test_path(void);
void test_pool(void);
void test_proc(void);
void test_sbuf(void);
void test_signal(void);
void test_smap(void);
void test_svec(void);
void test_utf16(void);

#endif
