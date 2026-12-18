#ifndef BAZO_COMPILER_H
#define BAZO_COMPILER_H

/**
 * define BAZO_NORETURN - Mark a function that never returns.
 *
 * Put it at the start of a function declaration. The compiler then does
 * not warn about a missing return value after a call to the function.
 */
#if defined(__GNUC__)
#define BAZO_NORETURN __attribute__((noreturn))
#elif defined(_MSC_VER)
#define BAZO_NORETURN __declspec(noreturn)
#else
#define BAZO_NORETURN
#endif

/**
 * BAZO_PRINTF() - Mark a function that takes a printf() format.
 * @fmt:  Number of the parameter that holds the format, counted from 1.
 * @args: Number of the first variable argument, or 0 when the function
 *        takes a va_list.
 *
 * Put it after the parameter list of a function declaration. GCC and
 * Clang then check the arguments of each call against the format. Other
 * compilers do not check.
 */
#if defined(__GNUC__)
#define BAZO_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
#define BAZO_PRINTF(fmt, args)
#endif

/**
 * define BAZO_MUST_CHECK - Mark a function whose result must be used.
 *
 * Put it after the parameter list of a function declaration. GCC and
 * Clang then warn when a call ignores the result. GCC warns also for a
 * call cast to void. Other compilers do not check.
 */
#if defined(__GNUC__)
#define BAZO_MUST_CHECK __attribute__((warn_unused_result))
#else
#define BAZO_MUST_CHECK
#endif

#endif
