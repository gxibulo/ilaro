# svec

An array of strings that grows. It owns a copy of each string, and after
the last string there is always a NULL, so `v` can be used as an argv
array.

## Use

```c
#include "bazo/svec/svec.h"

struct bazo_svec args = BAZO_SVEC_INIT;
int err;

if ((err = bazo_svec_push(&args, "gcc")) ||
    (err = bazo_svec_pushf(&args, "-I%s", dir)))
	goto out;
err = run(args.v);
out:
bazo_svec_release(&args);
return err;
```

## Rules

- `v` is never NULL. In an empty array it points to `bazo_svec_empty`, a
  static array with one NULL, and `alloc` is 0.
- `bazo_svec_push()` and `bazo_svec_pushf()` store new strings.
  `bazo_svec_pop()` and `bazo_svec_release()` free them.
- `bazo_svec_sort()` compares bytes, so the order does not depend on the
  locale. For example, `a`, `z`, `B` and `š` sort as `B a z š`: `B` is
  0x42, `a` is 0x61, `z` is 0x7A, and `š` starts with 0xC5.

## Errors

- `bazo_svec_push()` and `bazo_svec_pushf()` return 0 or a `BAZO_E*`
  code: `BAZO_ENOMEM` when memory runs out, and `BAZO_EINVAL` when
  `vsnprintf()` fails. On an error, the strings in the array do not
  change.
- `bazo_svec_detach()` returns NULL when memory runs out.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).

## API

See `svec.h`:

- `BAZO_SVEC_INIT`
- `bazo_svec_init()`
- `bazo_svec_release()`
- `bazo_svec_push()`
- `bazo_svec_pushf()`
- `bazo_svec_pop()`
- `bazo_svec_sort()`
- `bazo_svec_detach()`

## Uses

- alloc
- compiler
- error
- sbuf
