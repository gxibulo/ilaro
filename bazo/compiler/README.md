# compiler

Macros for compiler features that C99 does not have. GCC and Clang
get `__attribute__`, MSVC gets `__declspec`, and other compilers get
nothing.

## Use

```c
#include "bazo/compiler/compiler.h"

BAZO_NORETURN void bazo_die(const char *fmt, ...) BAZO_PRINTF(1, 2);
int bazo_stat(const char *path, struct bazo_stat *st) BAZO_MUST_CHECK;
```

## API

See `compiler.h`:

- `BAZO_NORETURN`
- `BAZO_PRINTF()`
- `BAZO_MUST_CHECK`

## Uses

Nothing.
