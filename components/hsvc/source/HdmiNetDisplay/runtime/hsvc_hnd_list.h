/* Derived from Linux list.h; names prefixed for HSVC HdmiNetDisplay runtime. */

#ifndef __HSVC_HND_LIST_H__
#define __HSVC_HND_LIST_H__

struct hsvc_hnd_list_head {
	struct hsvc_hnd_list_head *next, *prev;
};

#define HSVC_HND_LIST_HEAD_INIT(name) { &(name), &(name) }

#define HSVC_HND_LIST_HEAD(name) \
	struct hsvc_hnd_list_head name = HSVC_HND_LIST_HEAD_INIT(name)

#define HSVC_HND_INIT_LIST_HEAD(ptr) do { \
	(ptr)->next = (ptr); (ptr)->prev = (ptr); \
	} while (0)

static inline void hsvc_hnd___list_add(struct hsvc_hnd_list_head *new,
			      struct hsvc_hnd_list_head *prev,
			      struct hsvc_hnd_list_head *next)
{
	next->prev = new;
	new->next = next;
	new->prev = prev;
	prev->next = new;
}

static inline void hsvc_hnd_list_add(struct hsvc_hnd_list_head *new, struct hsvc_hnd_list_head *head)
{
	hsvc_hnd___list_add(new, head, head->next);
}

static inline void hsvc_hnd_list_add_tail(struct hsvc_hnd_list_head *new, struct hsvc_hnd_list_head *head)
{
	hsvc_hnd___list_add(new, head->prev, head);
}

static inline void hsvc_hnd___list_del(struct hsvc_hnd_list_head *prev, struct hsvc_hnd_list_head *next)
{
	next->prev = prev;
	prev->next = next;
}

static inline void hsvc_hnd_list_del(struct hsvc_hnd_list_head *entry)
{
	hsvc_hnd___list_del(entry->prev, entry->next);
	entry->next = (void *) 0;
	entry->prev = (void *) 0;
}

static inline void hsvc_hnd_list_del_init(struct hsvc_hnd_list_head *entry)
{
	hsvc_hnd___list_del(entry->prev, entry->next);
	HSVC_HND_INIT_LIST_HEAD(entry);
}

static inline void hsvc_hnd_list_move(struct hsvc_hnd_list_head *list, struct hsvc_hnd_list_head *head)
{
	hsvc_hnd___list_del(list->prev, list->next);
	hsvc_hnd_list_add(list, head);
}

static inline void hsvc_hnd_list_move_tail(struct hsvc_hnd_list_head *list,
				  struct hsvc_hnd_list_head *head)
{
	hsvc_hnd___list_del(list->prev, list->next);
	hsvc_hnd_list_add_tail(list, head);
}

static inline int hsvc_hnd_list_empty(struct hsvc_hnd_list_head *head)
{
	return head->next == head;
}

static inline void hsvc_hnd___list_splice(struct hsvc_hnd_list_head *list,
				 struct hsvc_hnd_list_head *head)
{
	struct hsvc_hnd_list_head *first = list->next;
	struct hsvc_hnd_list_head *last = list->prev;
	struct hsvc_hnd_list_head *at = head->next;

	first->prev = head;
	head->next = first;

	last->next = at;
	at->prev = last;
}

static inline void hsvc_hnd_list_splice(struct hsvc_hnd_list_head *list, struct hsvc_hnd_list_head *head)
{
	if (!hsvc_hnd_list_empty(list))
		hsvc_hnd___list_splice(list, head);
}

static inline void hsvc_hnd_list_splice_init(struct hsvc_hnd_list_head *list,
				    struct hsvc_hnd_list_head *head)
{
	if (!hsvc_hnd_list_empty(list)) {
		hsvc_hnd___list_splice(list, head);
		HSVC_HND_INIT_LIST_HEAD(list);
	}
}

#define hsvc_hnd_list_entry(ptr, type, member) \
	((type *)((char *)(ptr)-(unsigned long)(&((type *)0)->member)))

#define hsvc_hnd_list_for_each(pos, head) \
	for (pos = (head)->next; pos != (head); \
	 pos = pos->next)

#define hsvc_hnd_list_for_each_prev(pos, head) \
	for (pos = (head)->prev; pos != (head); \
	 pos = pos->prev)

#define hsvc_hnd_list_for_each_safe(pos, n, head) \
	for (pos = (head)->next, n = pos->next; pos != (head); \
	 pos = n, n = pos->next)

#define hsvc_hnd_list_for_each_entry(pos, head, member)\
	for (pos = hsvc_hnd_list_entry((head)->next, typeof(*pos), member);\
	&pos->member != (head); \
	 pos = hsvc_hnd_list_entry(pos->member.next, typeof(*pos), member))

#define hsvc_hnd_list_for_each_entry_safe(pos, n, head, member)\
	for (pos = hsvc_hnd_list_entry((head)->next, typeof(*pos), member),\
		   n = hsvc_hnd_list_entry(pos->member.next, typeof(*pos), member);\
	&pos->member != (head); \
	 pos = n, n = hsvc_hnd_list_entry(n->member.next, typeof(*n), member))

#endif /* __HSVC_HND_LIST_H__ */
