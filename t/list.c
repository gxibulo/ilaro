#include <stdlib.h>
#include <string.h>

#include "bazo/list/list.h"
#include "test.h"

struct entry {
	char name;
	struct bazo_list link;
	struct bazo_list other;	/* for a second list with the same entries */
};

/*
 * Does the list hold the entries with the names in `want`, in this order?
 * It follows the next pointers and checks that each prev pointer points
 * back, so it does not need the macros that the tests check.
 */
static int has(const struct bazo_list *head, const char *want)
{
	const struct bazo_list *link = head;
	size_t len = strlen(want);
	size_t i;

	for (i = 0; i < len; i++) {
		if (link->next->prev != link)
			return 0;
		link = link->next;
		if (link == head)
			return 0;
		if (BAZO_LIST_ENTRY(link, const struct entry, link)->name !=
		    want[i])
			return 0;
	}
	return link->next == head && head->prev == link;
}

static void init(void)
{
	struct bazo_list a = BAZO_LIST_INIT(a);
	struct bazo_list b;

	check(a.next == &a && a.prev == &a);
	check(bazo_list_empty(&a) && has(&a, ""));
	bazo_list_init(&b);
	check(b.next == &b && b.prev == &b);
	check(bazo_list_empty(&b) && has(&b, ""));
}

static void add(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	struct entry a = { .name = 'a' };
	struct entry b = { .name = 'b' };
	struct entry c = { .name = 'c' };
	struct entry d = { .name = 'd' };

	/* After the head: at the start of the list. */
	bazo_list_add(&b.link, &list);
	check(has(&list, "b") && !bazo_list_empty(&list));
	bazo_list_add(&a.link, &list);
	check(has(&list, "ab"));

	/* After an entry: the last one, then the first one. */
	bazo_list_add(&c.link, &b.link);
	check(has(&list, "abc"));
	bazo_list_add(&d.link, &a.link);
	check(has(&list, "adbc"));
}

static void add_tail(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	struct entry a = { .name = 'a' };
	struct entry b = { .name = 'b' };
	struct entry c = { .name = 'c' };
	struct entry d = { .name = 'd' };

	/* Before the head: at the end of the list. */
	bazo_list_add_tail(&a.link, &list);
	check(has(&list, "a") && !bazo_list_empty(&list));
	bazo_list_add_tail(&c.link, &list);
	check(has(&list, "ac"));

	/* Before an entry: the last one, then the first one. */
	bazo_list_add_tail(&b.link, &c.link);
	check(has(&list, "abc"));
	bazo_list_add_tail(&d.link, &a.link);
	check(has(&list, "dabc"));
}

static void del(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	struct entry e[4] = {
		{ .name = 'a' }, { .name = 'b' }, { .name = 'c' },
		{ .name = 'd' },
	};
	size_t i;

	for (i = 0; i < 4; i++)
		bazo_list_add_tail(&e[i].link, &list);
	check(has(&list, "abcd"));

	/* From the middle, the start and the end. */
	bazo_list_del(&e[1].link);
	check(has(&list, "acd"));
	check(!e[1].link.next && !e[1].link.prev);
	bazo_list_del(&e[0].link);
	check(has(&list, "cd"));
	bazo_list_del(&e[3].link);
	check(has(&list, "c"));

	/* The only entry. */
	bazo_list_del(&e[2].link);
	check(has(&list, "") && bazo_list_empty(&list));
	check(!e[2].link.next && !e[2].link.prev);

	/* An entry that was removed can go into a list again. */
	bazo_list_add_tail(&e[1].link, &list);
	check(has(&list, "b"));
}

static void ends(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	struct entry a = { .name = 'a' };
	struct entry b = { .name = 'b' };
	struct entry c = { .name = 'c' };

	/* An empty list has no first entry and no last entry. */
	check(!BAZO_LIST_FIRST_ENTRY(&list, struct entry, link));
	check(!BAZO_LIST_LAST_ENTRY(&list, struct entry, link));
	check(!BAZO_LIST_ENTRY_OR_NULL(list.next, &list, struct entry, link));

	/* The only entry is the first one and the last one. */
	bazo_list_add_tail(&a.link, &list);
	check(bazo_list_is_first(&a.link, &list));
	check(bazo_list_is_last(&a.link, &list));
	check(BAZO_LIST_FIRST_ENTRY(&list, struct entry, link) == &a);
	check(BAZO_LIST_LAST_ENTRY(&list, struct entry, link) == &a);
	check(!BAZO_LIST_NEXT_ENTRY(&a, &list, struct entry, link));
	check(!BAZO_LIST_PREV_ENTRY(&a, &list, struct entry, link));

	bazo_list_add_tail(&b.link, &list);
	bazo_list_add_tail(&c.link, &list);
	check(bazo_list_is_first(&a.link, &list));
	check(!bazo_list_is_last(&a.link, &list));
	check(!bazo_list_is_first(&b.link, &list));
	check(!bazo_list_is_last(&b.link, &list));
	check(!bazo_list_is_first(&c.link, &list));
	check(bazo_list_is_last(&c.link, &list));

	check(BAZO_LIST_FIRST_ENTRY(&list, struct entry, link) == &a);
	check(BAZO_LIST_LAST_ENTRY(&list, struct entry, link) == &c);
	check(BAZO_LIST_NEXT_ENTRY(&a, &list, struct entry, link) == &b);
	check(BAZO_LIST_NEXT_ENTRY(&b, &list, struct entry, link) == &c);
	check(!BAZO_LIST_NEXT_ENTRY(&c, &list, struct entry, link));
	check(BAZO_LIST_PREV_ENTRY(&c, &list, struct entry, link) == &b);
	check(BAZO_LIST_PREV_ENTRY(&b, &list, struct entry, link) == &a);
	check(!BAZO_LIST_PREV_ENTRY(&a, &list, struct entry, link));

	check(BAZO_LIST_ENTRY(list.next, struct entry, link) == &a);
	check(BAZO_LIST_ENTRY_OR_NULL(list.next, &list, struct entry,
				      link) == &a);
	check(!BAZO_LIST_ENTRY_OR_NULL(c.link.next, &list, struct entry,
				       link));
}

/* Fill two lists: `list` with "ab" and `more` with "cd". */
static void fill(struct bazo_list *list, struct bazo_list *more,
		 struct entry *e)
{
	size_t i;

	bazo_list_init(list);
	bazo_list_init(more);
	for (i = 0; i < 4; i++) {
		e[i].name = (char)('a' + i);
		bazo_list_add_tail(&e[i].link, i < 2 ? list : more);
	}
}

static void splice(void)
{
	struct bazo_list list;
	struct bazo_list more;
	struct entry e[4];

	/* After the head: at the start of the list. */
	fill(&list, &more, e);
	bazo_list_splice(&more, &list);
	check(has(&list, "cdab") && has(&more, ""));

	/* An empty list changes nothing. */
	bazo_list_splice(&more, &list);
	check(has(&list, "cdab") && has(&more, ""));

	/* After an entry in the middle, and after the last one. */
	fill(&list, &more, e);
	bazo_list_splice(&more, &e[0].link);
	check(has(&list, "acdb") && has(&more, ""));
	fill(&list, &more, e);
	bazo_list_splice(&more, &e[1].link);
	check(has(&list, "abcd") && has(&more, ""));

	/* Into an empty list. */
	bazo_list_splice(&list, &more);
	check(has(&more, "abcd") && has(&list, ""));
}

static void splice_tail(void)
{
	struct bazo_list list;
	struct bazo_list more;
	struct entry e[4];

	/* Before the head: at the end of the list. */
	fill(&list, &more, e);
	bazo_list_splice_tail(&more, &list);
	check(has(&list, "abcd") && has(&more, ""));

	/* An empty list changes nothing. */
	bazo_list_splice_tail(&more, &list);
	check(has(&list, "abcd") && has(&more, ""));

	/* Before an entry in the middle, and before the first one. */
	fill(&list, &more, e);
	bazo_list_splice_tail(&more, &e[1].link);
	check(has(&list, "acdb") && has(&more, ""));
	fill(&list, &more, e);
	bazo_list_splice_tail(&more, &e[0].link);
	check(has(&list, "cdab") && has(&more, ""));

	/* Into an empty list. */
	bazo_list_splice_tail(&list, &more);
	check(has(&more, "cdab") && has(&list, ""));
}

static void for_each(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	const struct bazo_list *head = &list;
	struct entry e[3] = {
		{ .name = 'a' }, { .name = 'b' }, { .name = 'c' },
	};
	const struct entry *ce;
	struct entry *pos;
	char names[8];
	size_t n = 0;
	size_t i;

	/* An empty list: the body does not run. */
	pos = &e[0];
	BAZO_LIST_FOR_EACH_ENTRY(pos, &list, struct entry, link)
		n++;
	check(n == 0 && !pos);
	pos = &e[0];
	BAZO_LIST_FOR_EACH_ENTRY_REVERSE(pos, &list, struct entry, link)
		n++;
	check(n == 0 && !pos);

	for (i = 0; i < 3; i++)
		bazo_list_add_tail(&e[i].link, &list);

	/* After a loop over all entries, the variable is NULL. */
	BAZO_LIST_FOR_EACH_ENTRY(pos, &list, struct entry, link)
		names[n++] = pos->name;
	names[n] = '\0';
	check(!strcmp(names, "abc") && !pos);

	n = 0;
	BAZO_LIST_FOR_EACH_ENTRY_REVERSE(pos, &list, struct entry, link)
		names[n++] = pos->name;
	names[n] = '\0';
	check(!strcmp(names, "cba") && !pos);

	/* A const list, and a loop that stops at an entry. */
	n = 0;
	BAZO_LIST_FOR_EACH_ENTRY(ce, head, const struct entry, link) {
		if (ce->name == 'b')
			break;
		n++;
	}
	check(n == 1 && ce == &e[1]);
}

static void for_each_safe(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	struct entry *pos;
	struct entry *tmp;
	size_t n = 0;
	size_t i;

	/* An empty list: the body does not run. */
	BAZO_LIST_FOR_EACH_ENTRY_SAFE(pos, tmp, &list, struct entry, link)
		n++;
	check(n == 0 && !pos);

	for (i = 0; i < 5; i++) {
		pos = malloc(sizeof(*pos));
		check(pos != NULL);
		if (!pos)
			break;
		pos->name = (char)('a' + i);
		bazo_list_add_tail(&pos->link, &list);
	}
	check(has(&list, "abcde"));

	/* Remove and free some entries: the first, one inside, the last. */
	BAZO_LIST_FOR_EACH_ENTRY_SAFE(pos, tmp, &list, struct entry, link) {
		if (pos->name == 'b' || pos->name == 'd')
			continue;
		bazo_list_del(&pos->link);
		free(pos);
	}
	check(has(&list, "bd"));

	/* Remove and free all entries. */
	BAZO_LIST_FOR_EACH_ENTRY_SAFE(pos, tmp, &list, struct entry, link) {
		bazo_list_del(&pos->link);
		free(pos);
		n++;
	}
	check(n == 2 && !pos && bazo_list_empty(&list));
}

/* An entry is in two lists at the same time, with a link for each. */
static void two_lists(void)
{
	struct bazo_list list = BAZO_LIST_INIT(list);
	struct bazo_list others = BAZO_LIST_INIT(others);
	struct entry e[3] = {
		{ .name = 'a' }, { .name = 'b' }, { .name = 'c' },
	};
	struct entry *pos;
	char names[8];
	size_t n = 0;
	size_t i;

	for (i = 0; i < 3; i++) {
		bazo_list_add_tail(&e[i].link, &list);
		bazo_list_add(&e[i].other, &others);
	}
	check(has(&list, "abc"));
	BAZO_LIST_FOR_EACH_ENTRY(pos, &others, struct entry, other)
		names[n++] = pos->name;
	names[n] = '\0';
	check(!strcmp(names, "cba"));
	check(BAZO_LIST_FIRST_ENTRY(&others, struct entry, other) == &e[2]);

	/* One list does not change with the other one. */
	bazo_list_del(&e[1].other);
	check(has(&list, "abc"));
	n = 0;
	BAZO_LIST_FOR_EACH_ENTRY(pos, &others, struct entry, other)
		names[n++] = pos->name;
	names[n] = '\0';
	check(!strcmp(names, "ca"));
	bazo_list_del(&e[1].link);
	check(has(&list, "ac"));
}

void test_list(void)
{
	test("list/init", init);
	test("list/add", add);
	test("list/add_tail", add_tail);
	test("list/del", del);
	test("list/ends", ends);
	test("list/splice", splice);
	test("list/splice_tail", splice_tail);
	test("list/for_each", for_each);
	test("list/for_each_safe", for_each_safe);
	test("list/two_lists", two_lists);
}
