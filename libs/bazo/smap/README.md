# smap

A hash map from a string to a pointer. The map stores a copy of each
key. The values belong to the caller, and the map never frees them.

## Use

```c
#include "bazo/smap/smap.h"

struct bazo_smap m = BAZO_SMAP_INIT;
int err;

err = bazo_smap_put(&m, "FREERTOS_HZ", node, NULL);
if (err)
	return err;
node = bazo_smap_get(&m, "FREERTOS_HZ");
bazo_smap_release(&m);
```

All keys and values:

```c
const char *key;
size_t it = 0;
void *val;

while (bazo_smap_iter(&m, &it, &key, &val))
	use(key, val);
```

## Rules

- `bazo_smap_get()` returns NULL for a key that is not in the map. So a
  NULL value cannot be told apart from a missing key.
- The iteration goes in the order of the slots, which depends on the
  hash. Sort the keys when the order matters, for example in output.
- The map must not change during an iteration.

## Errors

- `bazo_smap_put()` returns 0 or `BAZO_ENOMEM`. On an error, the keys
  and values in the map do not change. Only a new key needs memory, so a
  new value for a key that is already in the map never fails.
- GCC and Clang warn when a caller ignores the result
  (`BAZO_MUST_CHECK`).

## How it works

- The hash of a key is FNV-1a, 32 bits, over its bytes.
- All slots are in one array. A key goes into the slot of its hash, or
  into the next empty slot after it.
- The map starts with 16 slots and doubles them when more than 70% of
  them are used.
- When a key is removed, the keys after it, up to the next empty slot,
  are inserted again. So no slot is marked as deleted, and a search
  stops at the first empty slot.

## API

See `smap.h`:

- `BAZO_SMAP_INIT`
- `bazo_smap_init()`
- `bazo_smap_release()`
- `bazo_smap_put()`
- `bazo_smap_get()`
- `bazo_smap_remove()`
- `bazo_smap_iter()`

## Uses

- alloc
- compiler
- error
