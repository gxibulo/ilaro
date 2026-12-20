# sbuf

A string buffer that grows. It holds bytes, and after the last byte
there is always a 0 byte, so `buf` can be used as a C string.

## Use

```c
#include "bazo/sbuf/sbuf.h"

struct bazo_sbuf sb = BAZO_SBUF_INIT;
int err;

err = bazo_sbuf_addf(&sb, "%s/%s.arbo", dir, name);
if (err)
	return err;
use(sb.buf);
bazo_sbuf_release(&sb);
```

To use a buffer again, cut it with `bazo_sbuf_setlen(&sb, 0)`. It keeps
its memory.

## Rules

- `buf` is never NULL. In an empty buffer it points to
  `bazo_sbuf_empty`, a static empty string, and `alloc` is 0. So an
  empty buffer needs no memory. All empty buffers in all threads share
  it, so do not write to `buf` while `alloc` is 0.
- The bytes may contain 0 bytes. Then `buf` as a C string ends at the
  first one, and only `len` gives the real length.
- When the buffer grows, `buf` may move. So pointers into `buf` become
  invalid, and the bytes that you add must not come from the same
  buffer.
- `bazo_sbuf_detach()` gives the memory to the caller, who frees it with
  `free()`.

## Errors

- The functions that add bytes return 0 or a `BAZO_E*` code:
  `BAZO_ENOMEM` when memory runs out, and `BAZO_EINVAL` when
  `vsnprintf()` fails in `bazo_sbuf_addf()`. On an error, the bytes and
  the length of the buffer do not change.
- `bazo_sbuf_detach()` returns NULL when memory runs out.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).
- A length past the end in `bazo_sbuf_setlen()` is a bug in the caller,
  so it calls `BAZO_BUG()`.

## API

See `sbuf.h`:

- `BAZO_SBUF_INIT`
- `bazo_sbuf_init()`
- `bazo_sbuf_release()`
- `bazo_sbuf_detach()`
- `bazo_sbuf_grow()`
- `bazo_sbuf_setlen()`
- `bazo_sbuf_addch()`
- `bazo_sbuf_add()`
- `bazo_sbuf_addstr()`
- `bazo_sbuf_addf()`
- `bazo_sbuf_vaddf()`

## Uses

- alloc
- compiler
- error
