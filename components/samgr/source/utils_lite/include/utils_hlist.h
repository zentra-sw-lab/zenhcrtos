#ifndef _SAMGR_HLIST_H
#define _SAMGR_HLIST_H

#include <stddef.h>

/*
 * Simple doubly linked list implementation borrowed from Linux kernel.
 *
 * Some of the internal functions ("__xxx") are useful when
 * manipulating whole lists rather than single entries, as
 * sometimes we already know the next/prev entries and we can
 * generate better code by using them directly rather than
 * using the generic single-entry routines.
 */

struct hlist_head {
	struct hlist_head *next, *prev;
};

/*
 * These are non-NULL pointers that will result in page faults
 * under normal circumstances, used to verify that nobody uses
 * non-initialized list entries.
 */
#define HLIST_POISON1  ((struct hlist_head *) 0xDEAD0100)
#define HLIST_POISON2  ((struct hlist_head *) 0xDEAD0200)

/* #define offsetof(TYPE, MEMBER) ((size_t) &((TYPE *)0)->MEMBER) */

/**
 * hcontainer_of - cast a member of a structure out to the containing structure
 * @ptr:	the pointer to the member.
 * @type:	the type of the container struct this is embedded in.
 * @member:	the name of the member within the struct.
 *
 */
#define hcontainer_of(ptr, type, member) ({			\
	const typeof(((type *)0)->member)*__mptr = (ptr);	\
	(type *)((char *)__mptr - offsetof(type, member)); })

#define HLIST_HEAD_INIT(name) { &(name), &(name) }

#define HLIST_HEAD(name) \
	struct hlist_head name = HLIST_HEAD_INIT(name)

static inline void INIT_HLIST_HEAD(struct hlist_head *list)
{
	list->next = list;
	list->prev = list;
}

/*
 * Insert a new entry between two known consecutive entries.
 *
 * This is only for internal list manipulation where we know
 * the prev/next entries already!
 */
static inline void __hlist_add(struct hlist_head *_new,
			      struct hlist_head *prev,
			      struct hlist_head *next)
{
	next->prev = _new;
	_new->next = next;
	_new->prev = prev;
	prev->next = _new;
}

/**
 * hlist_add - add a new entry
 * @new: new entry to be added
 * @head: list head to add it after
 *
 * Insert a new entry after the specified head.
 * This is good for implementing stacks.
 */
static inline void hlist_add(struct hlist_head *_new, struct hlist_head *head)
{
	__hlist_add(_new, head, head->next);
}


/**
 * hlist_add_tail - add a new entry
 * @new: new entry to be added
 * @head: list head to add it before
 *
 * Insert a new entry before the specified head.
 * This is useful for implementing queues.
 */
static inline void hlist_add_tail(struct hlist_head *_new, struct hlist_head *head)
{
	__hlist_add(_new, head->prev, head);
}

/*
 * Delete a list entry by making the prev/next entries
 * point to each other.
 *
 * This is only for internal list manipulation where we know
 * the prev/next entries already!
 */
static inline void __hlist_del(struct hlist_head *prev, struct hlist_head *next)
{
	next->prev = prev;
	prev->next = next;
}

/**
 * hlist_del - deletes entry from list.
 * @entry: the element to delete from the list.
 * Note: hlist_empty() on entry does not return true after this, the entry is
 * in an undefined state.
 */
static inline void __hlist_del_entry(struct hlist_head *entry)
{
	__hlist_del(entry->prev, entry->next);
}

static inline void hlist_del(struct hlist_head *entry)
{
	__hlist_del(entry->prev, entry->next);
	entry->next = HLIST_POISON1;
	entry->prev = HLIST_POISON2;
}

/**
 * hlist_replace - replace old entry by new one
 * @old : the element to be replaced
 * @new : the new element to insert
 *
 * If @old was empty, it will be overwritten.
 */
static inline void hlist_replace(struct hlist_head *old,
				struct hlist_head *_new)
{
	_new->next = old->next;
	_new->next->prev = _new;
	_new->prev = old->prev;
	_new->prev->next = _new;
}

static inline void hlist_replace_init(struct hlist_head *old,
					struct hlist_head *_new)
{
	hlist_replace(old, _new);
	INIT_HLIST_HEAD(old);
}

/**
 * hlist_del_init - deletes entry from list and reinitialize it.
 * @entry: the element to delete from the list.
 */
static inline void hlist_del_init(struct hlist_head *entry)
{
	__hlist_del_entry(entry);
	INIT_HLIST_HEAD(entry);
}

/**
 * hlist_move - delete from one list and add as another's head
 * @list: the entry to move
 * @head: the head that will precede our entry
 */
static inline void hlist_move(struct hlist_head *list, struct hlist_head *head)
{
	__hlist_del_entry(list);
	hlist_add(list, head);
}

/**
 * hlist_move_tail - delete from one list and add as another's tail
 * @list: the entry to move
 * @head: the head that will follow our entry
 */
static inline void hlist_move_tail(struct hlist_head *list,
				  struct hlist_head *head)
{
	__hlist_del_entry(list);
	hlist_add_tail(list, head);
}

/**
 * hlist_is_last - tests whether @list is the last entry in list @head
 * @list: the entry to test
 * @head: the head of the list
 */
static inline int hlist_is_last(const struct hlist_head *list,
				const struct hlist_head *head)
{
	return list->next == head;
}

/**
 * hlist_empty - tests whether a list is empty
 * @head: the list to test.
 */
static inline int hlist_empty(const struct hlist_head *head)
{
	return head->next == head;
}

/**
 * hlist_empty_careful - tests whether a list is empty and not being modified
 * @head: the list to test
 *
 * Description:
 * tests whether a list is empty _and_ checks that no other CPU might be
 * in the process of modifying either member (next or prev)
 *
 * NOTE: using hlist_empty_careful() without synchronization
 * can only be safe if the only activity that can happen
 * to the list entry is hlist_del_init(). Eg. it cannot be used
 * if another CPU could re-list_add() it.
 */
static inline int hlist_empty_careful(const struct hlist_head *head)
{
	struct hlist_head *next = head->next;

	return (next == head) && (next == head->prev);
}

/**
 * hlist_rotate_left - rotate the list to the left
 * @head: the head of the list
 */
static inline void hlist_rotate_left(struct hlist_head *head)
{
	struct hlist_head *first;

	if (!hlist_empty(head)) {
		first = head->next;
		hlist_move_tail(first, head);
	}
}

/**
 * hlist_is_singular - tests whether a list has just one entry.
 * @head: the list to test.
 */
static inline int hlist_is_singular(const struct hlist_head *head)
{
	return !hlist_empty(head) && (head->next == head->prev);
}

static inline void __hlist_cut_position(struct hlist_head *list,
		struct hlist_head *head, struct hlist_head *entry)
{
	struct hlist_head *new_first = entry->next;

	list->next = head->next;
	list->next->prev = list;
	list->prev = entry;
	entry->next = list;
	head->next = new_first;
	new_first->prev = head;
}

/**
 * hlist_cut_position - cut a list into two
 * @list: a new list to add all removed entries
 * @head: a list with entries
 * @entry: an entry within head, could be the head itself
 *	and if so we won't cut the list
 *
 * This helper moves the initial part of @head, up to and
 * including @entry, from @head to @list. You should
 * pass on @entry an element you know is on @head. @list
 * should be an empty list or a list you do not care about
 * losing its data.
 *
 */
static inline void hlist_cut_position(struct hlist_head *list,
		struct hlist_head *head, struct hlist_head *entry)
{
	if (hlist_empty(head))
		return;
	if (hlist_is_singular(head) &&
		(head->next != entry && head != entry))
		return;
	if (entry == head)
		INIT_HLIST_HEAD(list);
	else
		__hlist_cut_position(list, head, entry);
}

static inline void __hlist_splice(const struct hlist_head *list,
				 struct hlist_head *prev,
				 struct hlist_head *next)
{
	struct hlist_head *first = list->next;
	struct hlist_head *last = list->prev;

	first->prev = prev;
	prev->next = first;

	last->next = next;
	next->prev = last;
}

/**
 * hlist_splice - join two lists, this is designed for stacks
 * @list: the new list to add.
 * @head: the place to add it in the first list.
 */
static inline void hlist_splice(const struct hlist_head *list,
				struct hlist_head *head)
{
	if (!hlist_empty(list))
		__hlist_splice(list, head, head->next);
}

/**
 * hlist_splice_tail - join two lists, each list being a queue
 * @list: the new list to add.
 * @head: the place to add it in the first list.
 */
static inline void hlist_splice_tail(struct hlist_head *list,
				struct hlist_head *head)
{
	if (!hlist_empty(list))
		__hlist_splice(list, head->prev, head);
}

/**
 * hlist_splice_init - join two lists and reinitialise the emptied list.
 * @list: the new list to add.
 * @head: the place to add it in the first list.
 *
 * The list at @list is reinitialised
 */
static inline void hlist_splice_init(struct hlist_head *list,
				    struct hlist_head *head)
{
	if (!hlist_empty(list)) {
		__hlist_splice(list, head, head->next);
		INIT_HLIST_HEAD(list);
	}
}

/**
 * hlist_splice_tail_init - join two lists and reinitialise the emptied list
 * @list: the new list to add.
 * @head: the place to add it in the first list.
 *
 * Each of the lists is a queue.
 * The list at @list is reinitialised
 */
static inline void hlist_splice_tail_init(struct hlist_head *list,
					 struct hlist_head *head)
{
	if (!hlist_empty(list)) {
		__hlist_splice(list, head->prev, head);
		INIT_HLIST_HEAD(list);
	}
}

/**
 * hlist_entry - get the struct for this entry
 * @ptr:	the &struct hlist_head pointer.
 * @type:	the type of the struct this is embedded in.
 * @member:	the name of the hlist_head within the struct.
 */
#define hlist_entry(ptr, type, member) \
	hcontainer_of(ptr, type, member)

/**
 * hlist_first_entry - get the first element from a list
 * @ptr:	the list head to take the element from.
 * @type:	the type of the struct this is embedded in.
 * @member:	the name of the hlist_head within the struct.
 *
 * Note, that list is expected to be not empty.
 */
#define hlist_first_entry(ptr, type, member) \
	hlist_entry((ptr)->next, type, member)

/**
 * hlist_last_entry - get the last element from a list
 * @ptr:	the list head to take the element from.
 * @type:	the type of the struct this is embedded in.
 * @member:	the name of the hlist_head within the struct.
 *
 * Note, that list is expected to be not empty.
 */
#define hlist_last_entry(ptr, type, member) \
	hlist_entry((ptr)->prev, type, member)

/**
 * hlist_first_entry_or_null - get the first element from a list
 * @ptr:	the list head to take the element from.
 * @type:	the type of the struct this is embedded in.
 * @member:	the name of the hlist_head within the struct.
 *
 * Note that if the list is empty, it returns NULL.
 */
#define hlist_first_entry_or_null(ptr, type, member) \
	(!hlist_empty(ptr) ? hlist_first_entry(ptr, type, member) : NULL)

/**
 * hlist_next_entry - get the next element in list
 * @pos:	the type * to cursor
 * @member:	the name of the hlist_head within the struct.
 */
#define hlist_next_entry(pos, member) \
	hlist_entry((pos)->member.next, typeof(*(pos)), member)

/**
 * hlist_prev_entry - get the prev element in list
 * @pos:	the type * to cursor
 * @member:	the name of the hlist_head within the struct.
 */
#define hlist_prev_entry(pos, member) \
	hlist_entry((pos)->member.prev, typeof(*(pos)), member)

/**
 * hlist_for_each	-	iterate over a list
 * @pos:	the &struct hlist_head to use as a loop cursor.
 * @head:	the head for your list.
 */
#define hlist_for_each(pos, head) \
	for (pos = (head)->next; pos != (head); pos = pos->next)

/**
 * hlist_for_each_prev	-	iterate over a list backwards
 * @pos:	the &struct hlist_head to use as a loop cursor.
 * @head:	the head for your list.
 */
#define hlist_for_each_prev(pos, head) \
	for (pos = (head)->prev; pos != (head); pos = pos->prev)

/**
 * hlist_for_each_safe - iterate over a list safe against removal of list entry
 * @pos:	the &struct hlist_head to use as a loop cursor.
 * @n:		another &struct hlist_head to use as temporary storage
 * @head:	the head for your list.
 */
#define hlist_for_each_safe(pos, n, head) \
	for (pos = (head)->next, n = pos->next; pos != (head); \
		pos = n, n = pos->next)

/**
 * hlist_for_each_prev_safe - iterate over a list backwards safe against removal of list entry
 * @pos:	the &struct hlist_head to use as a loop cursor.
 * @n:		another &struct hlist_head to use as temporary storage
 * @head:	the head for your list.
 */
#define hlist_for_each_prev_safe(pos, n, head) \
	for (pos = (head)->prev, n = pos->prev; \
	     pos != (head); \
	     pos = n, n = pos->prev)

/**
 * hlist_for_each_entry	-	iterate over list of given type
 * @pos:	the type * to use as a loop cursor.
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 */
#define hlist_for_each_entry(pos, head, member)				\
	for (pos = hlist_first_entry(head, typeof(*pos), member);	\
	     &pos->member != (head);					\
	     pos = hlist_next_entry(pos, member))

/**
 * hlist_for_each_entry_reverse - iterate backwards over list of given type.
 * @pos:	the type * to use as a loop cursor.
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 */
#define hlist_for_each_entry_reverse(pos, head, member)			\
	for (pos = hlist_last_entry(head, typeof(*pos), member);		\
	     &pos->member != (head);					\
	     pos = hlist_prev_entry(pos, member))

/**
 * hlist_prepare_entry - prepare a pos entry for use in hlist_for_each_entry_continue()
 * @pos:	the type * to use as a start point
 * @head:	the head of the list
 * @member:	the name of the hlist_head within the struct.
 *
 * Prepares a pos entry for use as a start point in
 * hlist_for_each_entry_continue().
 */
#define hlist_prepare_entry(pos, head, member) \
	((pos) ? : hlist_entry(head, typeof(*pos), member))

/**
 * hlist_for_each_entry_continue - continue iteration over list of given type
 * @pos:	the type * to use as a loop cursor.
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 *
 * Continue to iterate over list of given type, continuing after
 * the current position.
 */
#define hlist_for_each_entry_continue(pos, head, member)			\
	for (pos = hlist_next_entry(pos, member);			\
	     &pos->member != (head);					\
	     pos = hlist_next_entry(pos, member))

/**
 * hlist_for_each_entry_continue_reverse - iterate backwards from the given point
 * @pos:	the type * to use as a loop cursor.
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 *
 * Start to iterate over list of given type backwards, continuing after
 * the current position.
 */
#define hlist_for_each_entry_continue_reverse(pos, head, member)		\
	for (pos = hlist_prev_entry(pos, member);			\
	     &pos->member != (head);					\
	     pos = hlist_prev_entry(pos, member))

/**
 * hlist_for_each_entry_from - iterate over list of given type from the current point
 * @pos:	the type * to use as a loop cursor.
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 *
 * Iterate over list of given type, continuing from current position.
 */
#define hlist_for_each_entry_from(pos, head, member)			\
	for (; &pos->member != (head);					\
	     pos = hlist_next_entry(pos, member))

/**
 * hlist_for_each_entry_safe - iterate over list of given type safe against removal of list entry
 * @pos:	the type * to use as a loop cursor.
 * @n:		another type * to use as temporary storage
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 */
#define hlist_for_each_entry_safe(pos, n, head, member)			\
	for (pos = hlist_first_entry(head, typeof(*pos), member),	\
		n = hlist_next_entry(pos, member);			\
	     &pos->member != (head);					\
	     pos = n, n = hlist_next_entry(n, member))

/**
 * hlist_for_each_entry_safe_continue - continue list iteration safe against removal
 * @pos:	the type * to use as a loop cursor.
 * @n:		another type * to use as temporary storage
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 *
 * Iterate over list of given type, continuing after current point,
 * safe against removal of list entry.
 */
#define hlist_for_each_entry_safe_continue(pos, n, head, member)		\
	for (pos = hlist_next_entry(pos, member),			\
		n = hlist_next_entry(pos, member);			\
	     &pos->member != (head);					\
	     pos = n, n = hlist_next_entry(n, member))

/**
 * hlist_for_each_entry_safe_from - iterate over list from current point safe against removal
 * @pos:	the type * to use as a loop cursor.
 * @n:		another type * to use as temporary storage
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 *
 * Iterate over list of given type from current point, safe against
 * removal of list entry.
 */
#define hlist_for_each_entry_safe_from(pos, n, head, member)		\
	for (n = hlist_next_entry(pos, member);				\
	     &pos->member != (head);					\
	     pos = n, n = hlist_next_entry(n, member))

/**
 * hlist_for_each_entry_safe_reverse - iterate backwards over list safe against removal
 * @pos:	the type * to use as a loop cursor.
 * @n:		another type * to use as temporary storage
 * @head:	the head for your list.
 * @member:	the name of the hlist_head within the struct.
 *
 * Iterate backwards over list of given type, safe against removal
 * of list entry.
 */
#define hlist_for_each_entry_safe_reverse(pos, n, head, member)		\
	for (pos = hlist_last_entry(head, typeof(*pos), member),		\
		n = hlist_prev_entry(pos, member);			\
	     &pos->member != (head);					\
	     pos = n, n = hlist_prev_entry(n, member))

/**
 * hlist_safe_reset_next - reset a stale hlist_for_each_entry_safe loop
 * @pos:	the loop cursor used in the hlist_for_each_entry_safe loop
 * @n:		temporary storage used in hlist_for_each_entry_safe
 * @member:	the name of the hlist_head within the struct.
 *
 * hlist_safe_reset_next is not safe to use in general if the list may be
 * modified concurrently (eg. the lock is dropped in the loop body). An
 * exception to this is if the cursor element (pos) is pinned in the list,
 * and hlist_safe_reset_next is called after re-taking the lock and before
 * completing the current iteration of the loop body.
 */
#define hlist_safe_reset_next(pos, n, member)				\
	(n = hlist_next_entry(pos, member))

typedef struct hslist_node {
        struct hslist_node *next;                         /**< point to next node. */
} hslist_t;

#define hslist_first(head) ((head)->next)
#define hslist_next(elm) ((elm)->next)
#define hslist_entry(node, type, member) \
	hcontainer_of(node, type, member)

static inline hslist_t *hslist_remove(hslist_t *l, hslist_t *n)
{
	/* remove slist head */
	struct hslist_node *node = l;
	while (node->next && node->next != n) node = node->next;

	/* remove node */
	if (node->next != (hslist_t *)0) node->next = node->next->next;

	return l;
}

static inline void hslist_append(hslist_t *l, hslist_t *n)
{
	struct hslist_node *node;

	node = l;
	while (node->next) node = node->next;

	/* append the node to the tail */
	node->next = n;
	n->next = (struct hslist_node *)0;
}

static inline int hslist_isempty(hslist_t *l)
{
	return l->next == (struct hslist_node *)0;
}

static inline hslist_t *hslist_tail(hslist_t *l)
{
	while (l->next) l = l->next;
	return l;
}

static inline unsigned int hslist_len(const hslist_t *l)
{
	unsigned int len = 0;
	const hslist_t *list = l->next;
	while (list != (hslist_t *)0)
	{
		list = list->next;
		len ++;
	}

	return len;
}

static inline void hslist_insert(hslist_t *l, hslist_t *n)
{
	n->next = l->next;
	l->next = n;
}

static inline void hslist_init(hslist_t *l)
{
	l->next = (struct hslist_node *)0;
}

/**
 * hslist_for_each - iterate over a single list
 * @pos:    the hslist_t * to use as a loop cursor.
 * @head:   the head for your single list.
 */
#define hslist_for_each(pos, head) \
    for (pos = (head)->next; pos != (hslist_t *)0; pos = pos->next)

/**
 * hslist_for_each_entry  -   iterate over single list of given type
 * @pos:    the type * to use as a loop cursor.
 * @head:   the head for your single list.
 * @member: the name of the hlist_struct within the struct.
 */
#define hslist_for_each_entry(pos, head, member) \
    for (pos = hslist_entry((head)->next, typeof(*pos), member); \
         &pos->member != ((hslist_t *)0); \
         pos = hslist_entry(pos->member.next, typeof(*pos), member))

/**
 * hslist_first_entry - get the first element from a slist
 * @ptr:    the slist head to take the element from.
 * @type:   the type of the struct this is embedded in.
 * @member: the name of the hslist_struct within the struct.
 *
 * Note, that slist is expected to be not empty.
 */
#define hslist_first_entry(ptr, type, member) \
    hslist_entry((ptr)->next, type, member)

/**
 * hslist_tail_entry - get the tail element from a slist
 * @ptr:    the slist head to take the element from.
 * @type:   the type of the struct this is embedded in.
 * @member: the name of the hslist_struct within the struct.
 *
 * Note, that slist is expected to be not empty.
 */
#define hslist_tail_entry(ptr, type, member) \
    hslist_entry(hslist_tail(ptr), type, member)

void hlist_sort(void *priv, struct hlist_head *head,
		int (*cmp)(void *priv, struct hlist_head *a,
			struct hlist_head *b));
#endif
