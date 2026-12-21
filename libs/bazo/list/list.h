#ifndef BAZO_LIST_H
#define BAZO_LIST_H

#include <stddef.h>

/**
 * struct bazo_list - A link of a circular doubly linked list.
 * @next: The link after this one.
 * @prev: The link before this one.
 *
 * An entry of a list is a struct that has a link as a member. One more
 * link is the head of the list: it stands for the list and is in no entry.
 * @next of the last entry and @prev of the first entry point to the head.
 * In an empty list, @next and @prev of the head point to the head.
 */
struct bazo_list {
	struct bazo_list *next;
	struct bazo_list *prev;
};

/**
 * BAZO_LIST_INIT() - Initializer for the head of an empty list.
 * @name: The variable or the member that is the head.
 */
#define BAZO_LIST_INIT(name) { &(name), &(name) }

/**
 * bazo_list_init() - Make a link the head of an empty list.
 * @head: The head.
 *
 * Same as BAZO_LIST_INIT(), for a head that cannot use an initializer.
 * It does not touch the entries that the head had before.
 */
static inline void bazo_list_init(struct bazo_list *head)
{
	head->next = head;
	head->prev = head;
}

/**
 * bazo_list_empty() - Test if a list has no entry.
 * @head: The head of the list.
 *
 * Return: 1 when the list has no entry, or 0.
 */
static inline int bazo_list_empty(const struct bazo_list *head)
{
	return head->next == head;
}

/**
 * bazo_list_is_first() - Test if an entry is the first one of its list.
 * @link: The link of the entry.
 * @head: The head of the list.
 *
 * Return: 1 when the entry is the first one, or 0.
 */
static inline int bazo_list_is_first(const struct bazo_list *link,
				     const struct bazo_list *head)
{
	return link->prev == head;
}

/**
 * bazo_list_is_last() - Test if an entry is the last one of its list.
 * @link: The link of the entry.
 * @head: The head of the list.
 *
 * Return: 1 when the entry is the last one, or 0.
 */
static inline int bazo_list_is_last(const struct bazo_list *link,
				    const struct bazo_list *head)
{
	return link->next == head;
}

/**
 * bazo_list_add() - Add an entry after a link.
 * @link: The link of the new entry. It is in no list.
 * @head: The head of a list, or the link of an entry in a list.
 *
 * With a head, the new entry is the first one of the list. With the link
 * of an entry, the new entry is the next one after that entry.
 */
static inline void bazo_list_add(struct bazo_list *link,
				 struct bazo_list *head)
{
	link->next = head->next;
	link->prev = head;
	head->next->prev = link;
	head->next = link;
}

/**
 * bazo_list_add_tail() - Add an entry before a link.
 * @link: The link of the new entry. It is in no list.
 * @head: The head of a list, or the link of an entry in a list.
 *
 * With a head, the new entry is the last one of the list. With the link
 * of an entry, the new entry is the one right before that entry.
 */
static inline void bazo_list_add_tail(struct bazo_list *link,
				      struct bazo_list *head)
{
	link->next = head;
	link->prev = head->prev;
	head->prev->next = link;
	head->prev = link;
}

/**
 * bazo_list_del() - Take an entry out of its list.
 * @link: The link of the entry.
 *
 * It sets @link->next and @link->prev to NULL. It does not free the entry.
 */
static inline void bazo_list_del(struct bazo_list *link)
{
	link->next->prev = link->prev;
	link->prev->next = link->next;
	link->next = NULL;
	link->prev = NULL;
}

/**
 * bazo_list_splice() - Move all entries of a list after a link.
 * @list: The head of the list to move. The list is empty after the call.
 * @head: The head of another list, or the link of an entry in another
 *        list.
 *
 * The entries keep their order. With a head, they are the first entries
 * of its list. With the link of an entry, they follow that entry.
 */
static inline void bazo_list_splice(struct bazo_list *list,
				    struct bazo_list *head)
{
	if (bazo_list_empty(list))
		return;
	list->next->prev = head;
	list->prev->next = head->next;
	head->next->prev = list->prev;
	head->next = list->next;
	bazo_list_init(list);
}

/**
 * bazo_list_splice_tail() - Move all entries of a list before a link.
 * @list: The head of the list to move. The list is empty after the call.
 * @head: The head of another list, or the link of an entry in another
 *        list.
 *
 * The entries keep their order. With a head, they are the last entries of
 * its list. With the link of an entry, they are right before that entry.
 */
static inline void bazo_list_splice_tail(struct bazo_list *list,
					 struct bazo_list *head)
{
	if (bazo_list_empty(list))
		return;
	list->next->prev = head->prev;
	list->prev->next = head;
	head->prev->next = list->next;
	head->prev = list->prev;
	bazo_list_init(list);
}

/**
 * BAZO_LIST_ENTRY() - Get the entry that holds a link.
 * @ptr:    Pointer to the link of an entry. It must not be a head.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * The compiler warns when @ptr does not point to the type of @member:
 * the two sides of the `?:` then have different pointer types.
 *
 * Return: a pointer to the entry, as `type *`.
 */
#define BAZO_LIST_ENTRY(ptr, type, member) \
	((type *)((char *)(1 ? (ptr) : &((type *)0)->member) - \
		  offsetof(type, member)))

/**
 * BAZO_LIST_ENTRY_OR_NULL() - Get the entry that holds a link of a list.
 * @ptr:    Pointer to a link of the list: of an entry, or the head.
 * @head:   The head of the list.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * Return: a pointer to the entry, as `type *`, or NULL when @ptr is @head.
 */
#define BAZO_LIST_ENTRY_OR_NULL(ptr, head, type, member) \
	((ptr) == (head) ? NULL : BAZO_LIST_ENTRY(ptr, type, member))

/**
 * BAZO_LIST_FIRST_ENTRY() - Get the first entry of a list.
 * @head:   The head of the list.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * Return: a pointer to the entry, as `type *`, or NULL when the list is
 * empty.
 */
#define BAZO_LIST_FIRST_ENTRY(head, type, member) \
	BAZO_LIST_ENTRY_OR_NULL((head)->next, head, type, member)

/**
 * BAZO_LIST_LAST_ENTRY() - Get the last entry of a list.
 * @head:   The head of the list.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * Return: a pointer to the entry, as `type *`, or NULL when the list is
 * empty.
 */
#define BAZO_LIST_LAST_ENTRY(head, type, member) \
	BAZO_LIST_ENTRY_OR_NULL((head)->prev, head, type, member)

/**
 * BAZO_LIST_NEXT_ENTRY() - Get the entry after an entry.
 * @pos:    The entry.
 * @head:   The head of the list of @pos.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * Return: a pointer to the next entry, as `type *`, or NULL when @pos is
 * the last entry.
 */
#define BAZO_LIST_NEXT_ENTRY(pos, head, type, member) \
	BAZO_LIST_ENTRY_OR_NULL((pos)->member.next, head, type, member)

/**
 * BAZO_LIST_PREV_ENTRY() - Get the entry before an entry.
 * @pos:    The entry.
 * @head:   The head of the list of @pos.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * Return: a pointer to the previous entry, as `type *`, or NULL when @pos
 * is the first entry.
 */
#define BAZO_LIST_PREV_ENTRY(pos, head, type, member) \
	BAZO_LIST_ENTRY_OR_NULL((pos)->member.prev, head, type, member)

/**
 * BAZO_LIST_FOR_EACH_ENTRY() - Loop over the entries of a list.
 * @pos:    Variable of the type `type *`. It is the entry in each round.
 * @head:   The head of the list.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * The body must not take @pos out of the list. When the loop ends without
 * a break, @pos is NULL.
 */
#define BAZO_LIST_FOR_EACH_ENTRY(pos, head, type, member) \
	for ((pos) = BAZO_LIST_FIRST_ENTRY(head, type, member); (pos); \
	     (pos) = BAZO_LIST_NEXT_ENTRY(pos, head, type, member))

/**
 * BAZO_LIST_FOR_EACH_ENTRY_REVERSE() - Loop over the entries, last first.
 * @pos:    Variable of the type `type *`. It is the entry in each round.
 * @head:   The head of the list.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * The body must not take @pos out of the list. When the loop ends without
 * a break, @pos is NULL.
 */
#define BAZO_LIST_FOR_EACH_ENTRY_REVERSE(pos, head, type, member) \
	for ((pos) = BAZO_LIST_LAST_ENTRY(head, type, member); (pos); \
	     (pos) = BAZO_LIST_PREV_ENTRY(pos, head, type, member))

/**
 * BAZO_LIST_FOR_EACH_ENTRY_SAFE() - Loop over entries that the body removes.
 * @pos:    Variable of the type `type *`. It is the entry in each round.
 * @tmp:    Variable of the type `type *`. The loop keeps the next entry
 *          in it.
 * @head:   The head of the list.
 * @type:   Type of the entry.
 * @member: Name of the link in @type.
 *
 * The body can take @pos out of the list and free it. It must not take
 * out the entry after @pos. When the loop ends without a break, @pos is
 * NULL.
 */
#define BAZO_LIST_FOR_EACH_ENTRY_SAFE(pos, tmp, head, type, member) \
	for ((pos) = BAZO_LIST_FIRST_ENTRY(head, type, member); \
	     (pos) && \
	     ((tmp) = BAZO_LIST_NEXT_ENTRY(pos, head, type, member), 1); \
	     (pos) = (tmp))

#endif
