# utf16

Conversion between UTF-8 and UTF-16. ilaro works with UTF-8 and Windows
works with UTF-16, so the code that talks to Windows uses this module.

## Use

```c
#include "bazo/utf16/utf16.h"

size_t len = strlen(path);
size_t n = bazo_utf16_from_utf8(NULL, 0, path, len);
uint16_t *w = malloc((n + 1) * sizeof(*w));

bazo_utf16_from_utf8(w, n, path, len);
w[n] = 0;
```

## WTF-8

The UTF-8 side follows the WTF-8 rules. WTF-8 is UTF-8 with one
addition. A UTF-16 unit from D800 to DFFF without its partner (an
unpaired surrogate) is written as the 3-byte sequence that UTF-8 would
use for that number: from `ED A0 80` for D800 to `ED BF BF` for DFFF.
Windows allows such units in file names. With WTF-8, every UTF-16
string converts to UTF-8 and back without any change.

A valid surrogate pair is always written as one 4-byte sequence, as in
UTF-8. So for valid text, WTF-8 and UTF-8 are the same bytes.

## Buffers

Both functions work like `snprintf()`. They write at most `n` units or
bytes to `dst` and return the length that the whole result needs. If the
return value is larger than `n`, the result did not fit: `dst` then holds
only a part of it, and the caller must not use it. To get the exact size,
call the function with `dst` set to `NULL` and `n` set to 0, as in the
example above.

They do not add a terminating 0, and they do not allocate memory.

### Upper bounds

The result is never longer than:

- `len` units for `bazo_utf16_from_utf8()`. Each byte gives at most one
  unit: a 4-byte sequence gives 2 units, and an invalid part gives 1
  unit.
- `3 * len` bytes for `bazo_utf16_to_utf8()`. One unit gives at most 3
  bytes, and a surrogate pair (2 units) gives 4 bytes.

With these bounds, a caller can allocate once and convert in one pass,
without the size call. The buffer can then be larger than needed.

```c
uint16_t *w = malloc((len + 1) * sizeof(*w));
size_t n = bazo_utf16_from_utf8(w, len, path, len);

w[n] = 0;
```

## Windows

In C on Windows, `wchar_t` and `uint16_t` are the same type, so a
`uint16_t` buffer can be passed to the wide-char functions without a
cast.

## API

See `utf16.h`:

- `bazo_utf16_from_utf8()`
- `bazo_utf16_to_utf8()`

## Uses

Nothing.
