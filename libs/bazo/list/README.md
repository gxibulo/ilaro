# list

A circular doubly linked list, modelled on `include/linux/list.h` of
the Linux kernel. The links are members of the entries. So the list
needs no memory of its own, and it adds or removes an entry in constant
time.

## Use

```c
#include "bazo/list/list.h"

struct job {
	const char *name;
	struct bazo_list link;
};

struct bazo_list jobs = BAZO_LIST_INIT(jobs);
struct job a = { .name = "a" };
struct job b = { .name = "b" };
struct job *job;

bazo_list_add_tail(&a.link, &jobs);
bazo_list_add_tail(&b.link, &jobs);
BAZO_LIST_FOR_EACH_ENTRY(job, &jobs, struct job, link)
	use(job->name);		/* "a", then "b" */
bazo_list_del(&a.link);
```

Remove and free all entries:

```c
struct job *job;
struct job *tmp;

BAZO_LIST_FOR_EACH_ENTRY_SAFE(job, tmp, &jobs, struct job, link) {
	bazo_list_del(&job->link);
	free(job);
}
```

## Rules

- A `struct bazo_list` is a link. An entry is a struct that has a link
  as a member. One more link is the head: it stands for the list and
  is in no entry.
- A head is valid only after `BAZO_LIST_INIT()` or `bazo_list_init()`.
  A head with only zero bytes is not an empty list.
- The list does not own its entries. The caller makes and frees them.
- The links point to each other. So a head must not move in memory
  while its list has entries, and an entry must not move while it is in
  a list. For example, do not copy a struct with such a head.
- An entry can be in more lists at the same time. It has one link for
  each list.
- `bazo_list_del()` sets the two pointers of the link to NULL. So a
  link with NULL pointers is in no list. A link in new memory from
  `bazo_calloc()` is such a link.

## Places

The argument `head` of a function can also be the link of an entry.
So `bazo_list_add()` and `bazo_list_add_tail()` add an entry at each
place of a list. Here `list` is a head, and `pos` is an entry:

| Call | Place of the new entry |
|---|---|
| `bazo_list_add(&new->link, &list)` | The first one |
| `bazo_list_add_tail(&new->link, &list)` | The last one |
| `bazo_list_add(&new->link, &pos->link)` | After `pos` |
| `bazo_list_add_tail(&new->link, &pos->link)` | Before `pos` |

`bazo_list_splice()` and `bazo_list_splice_tail()` move all entries of
another list to the same places.

## Loops

- `BAZO_LIST_FOR_EACH_ENTRY()` and `BAZO_LIST_FOR_EACH_ENTRY_REVERSE()`
  read the links of the current entry after the body. So the body must
  not remove this entry.
- `BAZO_LIST_FOR_EACH_ENTRY_SAFE()` reads these links before the body.
  So the body can remove the current entry and free it.
- When a loop ends without a `break`, its variable is NULL.
- A macro can use an argument more than once. So an argument must not
  change anything, as `i++` does.
- For a `const` head, give a `const` type:
  `BAZO_LIST_FOR_EACH_ENTRY(job, head, const struct job, link)`.

## Differences from the kernel

- C99 has no `typeof`. So each macro for entries takes the type of the
  entry: `list_for_each_entry(pos, head, member)` of the kernel is
  `BAZO_LIST_FOR_EACH_ENTRY(pos, head, type, member)` here.
- The macros give NULL where there is no entry: the first entry of an
  empty list, the entry after the last one, and the variable of a loop
  at its end. So `BAZO_LIST_NEXT_ENTRY()` and `BAZO_LIST_PREV_ENTRY()`
  take the head too. The macros of the kernel make a pointer from the
  head in these cases, and UBSan reports the use of such a pointer.
- `bazo_list_del()` sets the pointers to NULL. The kernel sets them to
  poison values.
- `bazo_list_splice()` and `bazo_list_splice_tail()` leave the moved
  list empty, as `list_splice_init()` and `list_splice_tail_init()` of
  the kernel do.
- There are only the functions and macros of the API section.

## API

See `list.h`:

- `struct bazo_list`
- `BAZO_LIST_INIT()`
- `bazo_list_init()`
- `bazo_list_empty()`
- `bazo_list_is_first()`
- `bazo_list_is_last()`
- `bazo_list_add()`
- `bazo_list_add_tail()`
- `bazo_list_del()`
- `bazo_list_splice()`
- `bazo_list_splice_tail()`
- `BAZO_LIST_ENTRY()`
- `BAZO_LIST_ENTRY_OR_NULL()`
- `BAZO_LIST_FIRST_ENTRY()`
- `BAZO_LIST_LAST_ENTRY()`
- `BAZO_LIST_NEXT_ENTRY()`
- `BAZO_LIST_PREV_ENTRY()`
- `BAZO_LIST_FOR_EACH_ENTRY()`
- `BAZO_LIST_FOR_EACH_ENTRY_REVERSE()`
- `BAZO_LIST_FOR_EACH_ENTRY_SAFE()`

## Uses

Nothing.
