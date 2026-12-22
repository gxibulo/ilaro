#ifndef BAZO_ERROR_WIN_H
#define BAZO_ERROR_WIN_H

#include <windows.h>

/* The error API for Windows code. Only *_win.c files include it. */

/**
 * bazo_error_from_win32() - Return the code for a Windows error.
 * @err: The error, for example from GetLastError().
 *
 * io and proc use it for the errors of Windows API functions, for example
 * ERROR_FILE_NOT_FOUND gives BAZO_ENOENT and ERROR_SHARING_VIOLATION gives
 * BAZO_EACCES.
 *
 * Return: the closest code, or BAZO_EIO when there is none.
 */
int bazo_error_from_win32(DWORD err);

#endif
