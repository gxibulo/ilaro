#ifndef BAZO_ERROR_INTERNAL_H
#define BAZO_ERROR_INTERNAL_H

#include <stddef.h>

/* Helpers of the error module. They are not part of the API. */

/**
 * bazo_error_write() - Write a message to stderr with one write.
 * @buf: The message in UTF-8, with its newline.
 * @len: Length of @buf in bytes, at most 1024.
 *
 * On a Windows console, the message is converted to UTF-16 and written
 * with WriteConsoleW(). Write errors are ignored, because the caller
 * stops the program next.
 */
void bazo_error_write(const char *buf, size_t len);

#endif
