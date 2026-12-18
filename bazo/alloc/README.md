# alloc

Memory allocation. ilaro code calls these functions instead of
`malloc()`, `calloc()`, `realloc()` and `strdup()`. They return NULL
when memory runs out, and the caller passes `BAZO_ENOMEM` up. Free the
memory with `free()`.

## Use

```c
#include "bazo/alloc/alloc.h"

struct node *node = bazo_calloc(1, sizeof(*node));

if (!node)
	return BAZO_ENOMEM;
```

An array that grows by one element at a time:

```c
struct line *lines = NULL;
size_t nr = 0;
size_t alloc = 0;

if (BAZO_ALLOC_GROW(lines, nr + 1, alloc))
	return BAZO_ENOMEM;
lines[nr++] = line;
```

## Size 0

A size of 0 allocates 1 byte. So NULL means only that memory ran out.
The C library may return NULL for a size of 0 (C99 7.20.3). glibc and
musl return NULL for `realloc(p, 0)`, and glibc frees `p` then.

## Errors

- `bazo_realloc()` returns NULL and leaves the old memory as it was, as
  `realloc()` does. So keep the old pointer until the call succeeds:
  ```c
  q = bazo_realloc(p, size);
  if (!q)
  	return BAZO_ENOMEM;
  p = q;
  ```
- `BAZO_ALLOC_GROW()` gives 0 or `BAZO_ENOMEM`. On an error, the array
  and `alloc` stay as they were.
- GCC and Clang warn when a caller ignores the result of a function
  here (`BAZO_MUST_CHECK`).

## Arrays

`BAZO_ALLOC_GROW()` grows an array to `alloc + alloc / 2 + 16` elements,
or to `nr` when that is more. So adding 1,000,000 elements one at a time
calls `realloc()` 26 times.

`alloc` must be a `size_t` variable. With another type, the compiler
reports an incompatible pointer type.

When the size of an array in bytes does not fit in `size_t`,
`bazo_calloc()` returns NULL and `BAZO_ALLOC_GROW()` gives
`BAZO_ENOMEM`, the same as when memory runs out.

## Files

| File | Contents |
|---|---|
| `heap.c` | `bazo_malloc()`, `bazo_calloc()` and `bazo_realloc()` |
| `alloc.c` | `bazo_strdup()` and `bazo_alloc_grow()` |

In alloc, only `heap.c` calls `malloc()`, `calloc()` and `realloc()`.
The tests link their own `heap.c`, which can make an allocation fail.
See `t/README.md`.

## API

See `alloc.h`:

- `bazo_malloc()`
- `bazo_calloc()`
- `bazo_realloc()`
- `bazo_strdup()`
- `BAZO_ALLOC_GROW()`

## Uses

- compiler
- error
