# pool

Memory that is freed all at once. A program takes many small pieces from a
pool, and frees them with one call.

## Use

```c
#include "bazo/pool/pool.h"

struct bazo_pool pool = BAZO_POOL_INIT;
struct node *node = bazo_pool_calloc(&pool, 1, sizeof(*node));

if (node)
	node->name = bazo_pool_strdup(&pool, "main");
if (!node || !node->name)
	err = BAZO_ENOMEM;
bazo_pool_release(&pool);
```

The call at the end frees `node` and its name, also after an error.

## Rules

- `free()` and `bazo_realloc()` do not work for memory from a pool. So an
  array that grows needs `BAZO_ALLOC_GROW()` from alloc.
- The memory has only zero bytes, as from `bazo_calloc()`.
- An address never changes while the pool has the memory.

## Errors

- The functions return NULL when memory runs out. The memory that the pool
  gave before stays valid.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).

## How it works

- The pool takes blocks of 64 KiB from `bazo_malloc()`, and gives the bytes
  of a block one after the other.
- When a piece does not fit in the newest block, the pool takes a new one.
  The rest of the old block is not used any more.
- A piece that is larger than a block gets a block of its own size.
- Each piece starts at a multiple of 16 bytes in its block.

## API

See `pool.h`:

- `struct bazo_pool`
- `BAZO_POOL_INIT`
- `bazo_pool_init()`
- `bazo_pool_release()`
- `bazo_pool_calloc()`
- `bazo_pool_strndup()`
- `bazo_pool_strdup()`

## Uses

- alloc
- compiler
