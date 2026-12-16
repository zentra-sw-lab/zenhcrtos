#include <linux/compiler.h>
#include <linux/types.h>
#include <linux/printk.h>
#include <linux/bug.h>
#include <linux/slab.h>
#include <linux/skbuff.h>
#include <linux/mm.h>
#include <errno.h>
#include <linux/atomic.h>

atomic_t skb_alloc_cnts;

static void skb_panic(struct sk_buff *skb, unsigned int sz, void *addr,
		      const char msg[])
{
	pr_emerg(
		"%s: text:%p len:%d put:%d head:%p data:%p tail:%#lx end:%#lx dev:%s\n",
		msg, addr, skb->len, sz, skb->head, skb->data,
		(unsigned long)skb->tail, (unsigned long)skb->end,
		"<NULL>");
	BUG();
}

static void skb_over_panic(struct sk_buff *skb, unsigned int sz, void *addr)
{
	skb_panic(skb, sz, addr, __func__);
}

static void skb_under_panic(struct sk_buff *skb, unsigned int sz, void *addr)
{
	skb_panic(skb, sz, addr, __func__);
}

static void skb_free_expand_buffer(struct sk_buff *skb)
{
	if (skb->custom_free_opaque)
		kfree(skb->custom_free_opaque);
	skb->custom_free_opaque = NULL;
	kfree(skb);
}

void __kfree_skb(struct sk_buff *skb)
{
	if (skb) {
		if (skb->flags & SKBUF_FLAG_IS_HCLONE) {
			struct sk_buff_hclones *hclones = (struct sk_buff_hclones *)skb;
			hclones->pskb2->hclone_free_function(hclones->pskb2);
		}

		if (skb->flags & SKBUF_FLAG_IS_CUSTOM) {
			skb->custom_free_function(skb);
		} else {
			if (atomic_read(&skb->users) == 1 || atomic_read(&skb->users) == 0) {
			} else if (!atomic_dec_and_test(&skb->users))
				return;
			kfree(skb);
		}
		atomic_dec(&skb_alloc_cnts);
	}
}

void consume_skb(struct sk_buff *skb)
{
	__kfree_skb(skb);
}

void dev_kfree_skb_any(struct sk_buff *skb)
{
	dev_kfree_skb(skb);
}

struct sk_buff *alloc_skb(unsigned int size, gfp_t priority)
{
#ifdef CONFIG_NET_SKB_HEAD_RESERVE
	size_t alloc_size = sizeof(struct sk_buff) + size + 3 * ARCH_DMA_MINALIGN;
#else
	size_t alloc_size = sizeof(struct sk_buff) + size + 2 * ARCH_DMA_MINALIGN;
#endif
	struct sk_buff *skb = (void *)malloc(alloc_size);

	if (skb == NULL) {
		return NULL;
	}

	memset(skb, 0, sizeof(struct sk_buff));
	skb->head = skb->data = (unsigned char *)skb + ALIGN(sizeof(struct sk_buff), ARCH_DMA_MINALIGN);
	skb_reset_tail_pointer(skb);
	skb->end = (uint8_t *)skb + alloc_size;
	skb->truesize = skb->end - skb->head;

#ifdef CONFIG_NET_SKB_HEAD_RESERVE
	/* reserve ARCH_DMA_MINALIGN to save head in monitor case */
	skb_reserve(skb, ARCH_DMA_MINALIGN * 2);
#endif

	atomic_set(&skb->users, 1);
	atomic_inc(&skb_alloc_cnts);

	return skb;
}

struct sk_buff *__netdev_alloc_skb(struct net_device *dev,
				   unsigned int length, gfp_t gfp_mask)
{
	struct sk_buff *skb;
	skb = alloc_skb(length, gfp_mask);
	if (likely(skb))
		skb->dev = dev;
	return skb;
}

unsigned char *skb_put(struct sk_buff *skb, unsigned int len)
{
	unsigned char *tmp = skb_tail_pointer(skb);
	skb->tail += len;
	skb->len += len;
	if (unlikely(skb->tail > skb->end))
		skb_over_panic(skb, len, __builtin_return_address(0));
	return tmp;
}

void *skb_put_zero(struct sk_buff *skb, unsigned int len)
{
	void *tmp = skb_put(skb, len);

	memset(tmp, 0, len);

	return tmp;
}

struct sk_buff *skb_dequeue(struct sk_buff_head *list)
{
	unsigned long flags = 0;
	struct sk_buff *result;

	spin_lock_irqsave(&list->lock, flags);
	result = __skb_dequeue(list);
	spin_unlock_irqrestore(&list->lock, flags);
	return result;
}

struct sk_buff *skb_copy(const struct sk_buff *skb, gfp_t priority)
{
	int headerlen = skb->data - skb->head;
	/*
	 *      Allocate the copy buffer
	 */
	struct sk_buff *n;

	n = alloc_skb(skb->end - skb->head, 0);
	if (!n)
		return NULL;

	/* Set the data pointer */
	n->tail = n->data = n->head + headerlen;

	/* Set the tail pointer and length */
	skb_put(n, skb->len);

	memcpy(n->head, skb->head, skb->end - skb->head);
	memcpy(n->cb, skb->cb, sizeof(skb->cb));
	n->dev = skb->dev;

	return n;
}

struct sk_buff *skb_clone(struct sk_buff *skb, gfp_t priority)
{
	return skb_copy(skb, priority);
}

struct sk_buff *skb_hclone_with_headroom(struct sk_buff *skb, void *pdata,
					 unsigned int len, unsigned int headroom)
{
	struct sk_buff *skb1;
	struct sk_buff_hclones *hclones;
	unsigned char *data = (unsigned char *)pdata;

	if (!skb || !data)
		return NULL;

	/* headroom must stay inside the parent buffer (USB RX URB). */
	if (headroom && data < skb->data + headroom)
		return NULL;

	skb1 = (void *)malloc(sizeof(struct sk_buff_hclones));
	hclones = (struct sk_buff_hclones *)skb1;
	if (skb1 == NULL)
		return NULL;

	memset(skb1, 0, sizeof(struct sk_buff_hclones));
	skb1->head = data - headroom;
	skb1->data = data;
	skb_reset_tail_pointer(skb1);
	skb1->end = data + len;
	skb1->len = skb1->data_len = len;
	/*
	 * Cover head..end so radiotap skb_push (Monitor/AWDL) keeps
	 * len <= truesize for convert_skb_to_pbuf_custom.
	 */
	skb1->truesize = (unsigned int)(skb1->end - skb1->head);
	hclones->pskb2 = skb;
	skb1->flags |= SKBUF_FLAG_IS_HCLONE;

	taskENTER_CRITICAL();
	skb->hclone_ref++;
	taskEXIT_CRITICAL();

	return skb1;
}

struct sk_buff *skb_hclone(struct sk_buff *skb, void *pdata, unsigned int len)
{
	struct sk_buff *skb1 = (void *)malloc(sizeof(struct sk_buff_hclones));
	struct sk_buff_hclones *hclones = (struct sk_buff_hclones *)skb1;

	if (skb1 == NULL) {
		return NULL;
	}

	memset(skb1, 0, sizeof(struct sk_buff_hclones));
	skb1->head = skb1->data = (unsigned char *)pdata;
	skb_reset_tail_pointer(skb1);
	skb1->end = (uint8_t *)pdata + len;
	skb1->truesize = skb1->len = skb1->data_len = len;
	hclones->pskb2 = skb;
	skb1->flags |= SKBUF_FLAG_IS_HCLONE;

	taskENTER_CRITICAL();
	skb->hclone_ref++;
	taskEXIT_CRITICAL();

	return skb1;
}

/**
 * pskb_copy - create copy of an sk_buff (partial copy)
 * @skb: buffer to copy
 * @gfp_mask: allocation priority
 *
 * Make a copy of both an &sk_buff and its data. This is used when the
 * caller wishes to modify the data and needs a private copy of the
 * data to alter. Returns NULL on failure or the pointer to the buffer
 * on success. The returned buffer has a reference count of 1.
 *
 * For RTOS, we implement it similar to skb_copy since we don't have
 * fragmented skb support.
 */
struct sk_buff *pskb_copy(struct sk_buff *skb, gfp_t gfp_mask)
{
	int headerlen = skb->data - skb->head;
	struct sk_buff *n;

	/* Allocate the copy buffer */
	n = alloc_skb(skb->end - skb->head, gfp_mask);
	if (!n)
	return NULL;

	/* Set the data pointer */
	n->tail = n->data = n->head + headerlen;

	/* Set the tail pointer and length */
	skb_put(n, skb->len);

	/* Copy the entire buffer including headroom and data */
	memcpy(n->head, skb->head, skb->end - skb->head);

	/* Copy control buffer */
	memcpy(n->cb, skb->cb, sizeof(skb->cb));

	/* Copy other important fields */
	n->dev = skb->dev;
	n->protocol = skb->protocol;
	n->pkt_type = skb->pkt_type;
	n->priority = skb->priority;
	n->mac_header = skb->mac_header - skb->data + n->data;

	return n;
}

unsigned char *skb_push(struct sk_buff *skb, unsigned int len)
{
	skb->data -= len;
	skb->len += len;
	if (unlikely(skb->data < skb->head))
		skb_under_panic(skb, len, __builtin_return_address(0));
	return skb->data;
}

unsigned char *skb_pull(struct sk_buff *skb, unsigned int len)
{
	return skb_pull_inline(skb, len);
}

void skb_queue_tail(struct sk_buff_head *list, struct sk_buff *newsk)
{
	unsigned long flags = 0;

	spin_lock_irqsave(&list->lock, flags);
	__skb_queue_tail(list, newsk);
	spin_unlock_irqrestore(&list->lock, flags);
}

int skb_copy_bits(const struct sk_buff *skb, int offset, void *to, int length)
{
	int copy;

	if (offset > (int)skb->len - length)
		return -EFAULT;

	copy = skb->len - offset;
	if (copy > length)
		memcpy(to, skb->data + offset, length);
	else
		memcpy(to, skb->data + offset, copy);

	return 0;
}

/**
 *	skb_trim - remove end from a buffer
 *	@skb: buffer to alter
 *	@len: new length
 *
 *	Cut the length of a buffer down by removing data from the tail. If
 *	the buffer is already under the length specified it is not modified.
 *	The skb must be linear.
 */
void skb_trim(struct sk_buff *skb, unsigned int len)
{
	if (skb->len > len)
		__skb_trim(skb, len);
}
 
void skb_put_data(struct sk_buff *skb, const void *data, unsigned int len)
{
	if (unlikely(skb_tailroom(skb) < (int)len)) {
		printk(KERN_ERR "Not enough tailroom in sk_buff\n");
		return;
	}

	memcpy(skb_put(skb, len), data, len);
}

struct sk_buff *skb_realloc_headroom(struct sk_buff *skb, unsigned int headroom)
{
	int delta;

	if (headroom <= skb_headroom(skb))
		return skb;

	delta = (int)headroom - (int)skb_headroom(skb);
	if (pskb_expand_head(skb, delta, 0, GFP_ATOMIC))
		return NULL;

	return skb;
}

int pskb_expand_head(struct sk_buff *skb, int nhead, int ntail, gfp_t gfp_mask)
{
	unsigned char *new_head;
	unsigned char *old_custom = NULL;
	unsigned int old_size;
	unsigned int new_size;
	unsigned int data_off;
	unsigned int tail_off;
	int mac_off = 0;

	(void)gfp_mask;

	if (nhead < 0 || ntail < 0)
		return -EINVAL;

	if (skb_shared(skb))
		return -EINVAL;

	/*
	 * We cannot replace the skb pointer itself from this API, so for the
	 * expanded layout attach a standalone data buffer and keep skb in-place.
	 */
	if (skb->flags & SKBUF_FLAG_IS_HCLONE)
		return -EINVAL;
	if (skb->flags & SKBUF_FLAG_IS_CUSTOM) {
		if (skb->custom_free_function != skb_free_expand_buffer)
			return -EINVAL;
		old_custom = skb->custom_free_opaque;
	}

	old_size = skb_end_offset(skb);
	new_size = SKB_DATA_ALIGN(old_size + nhead + ntail);

	new_head = malloc(new_size);
	if (!new_head)
		return -ENOMEM;

	data_off = skb->data - skb->head;
	tail_off = skb->tail - skb->head;
	if (skb->mac_header)
		mac_off = skb->mac_header - skb->data;

	memcpy(new_head + nhead, skb->head, old_size);

	skb->head = new_head;
	skb->data = new_head + data_off + nhead;
	skb->tail = new_head + tail_off + nhead;
	skb->end = new_head + new_size;
	skb->truesize = new_size;
	if (skb->mac_header)
		skb->mac_header = skb->data + mac_off;
	else
		skb->mac_header = NULL;

	skb->flags |= SKBUF_FLAG_IS_CUSTOM;
	skb->flags &= ~SKBUF_FLAG_IS_DRIVER_ALLOC;
	skb->custom_free_function = skb_free_expand_buffer;
	skb->custom_free_opaque = new_head;
	if (old_custom)
		kfree(old_custom);

	return 0;
}

struct sk_buff *skb_expand_head(struct sk_buff *skb, int nhead, int ntail,
				gfp_t gfp_mask)
{
	if (!nhead && !ntail && !skb_cloned(skb))
		return skb;

	if (pskb_expand_head(skb, nhead, ntail, gfp_mask))
		return NULL;

	return skb;
}

struct sk_buff *skb_copy_expand(struct sk_buff *skb, int newheadroom, int newtailroom, gfp_t priority)
{
	struct sk_buff *n;
	unsigned int size;
	unsigned int oldheadroom;
	unsigned int head_copy_len;
	int mac_off = 0;

	if (newheadroom < 0 || newtailroom < 0)
		return NULL;

	size = SKB_DATA_ALIGN(newheadroom + skb->len + newtailroom);
	n = alloc_skb(size, priority);
	if (!n)
		return NULL;

	oldheadroom = skb_headroom(skb);
	head_copy_len = oldheadroom < (unsigned int)newheadroom ?
			oldheadroom : (unsigned int)newheadroom;

	skb_reserve(n, newheadroom);
	skb_put(n, skb->len);

	if (head_copy_len)
		memcpy(n->data - head_copy_len, skb->data - head_copy_len, head_copy_len);
	memcpy(n->data, skb->data, skb->len);

	memcpy(n->cb, skb->cb, sizeof(skb->cb));
	n->dev = skb->dev;
	n->protocol = skb->protocol;
	n->pkt_type = skb->pkt_type;
	n->priority = skb->priority;
	n->queue_mapping = skb->queue_mapping;

	if (skb->mac_header) {
		mac_off = skb->mac_header - skb->data;
		n->mac_header = n->data + mac_off;
	}

	return n;
}

/**
 *  skb_append  -   append a buffer
 *  @old: buffer to insert after
 *  @newsk: buffer to insert
 *  @list: list to use
 *  
 *  Place a packet after a given packet in a list. The list locks are taken
 *  and this function is atomic with respect to other list locked calls.
 *  A buffer cannot be placed on two lists at the same time.
 *  */
void skb_append(struct sk_buff *old, struct sk_buff *newsk, struct sk_buff_head *list)
{
	unsigned long flags;

	spin_lock_irqsave(&list->lock, flags);
	__skb_queue_after(list, old, newsk);
	spin_unlock_irqrestore(&list->lock, flags);
}

/**
 *  skb_queue_head - queue a buffer at the list head
 *  @list: list to use
 *  @newsk: buffer to queue
 *  
 *  Queue a buffer at the start of the list. This function takes the
 *  list lock and can be used safely with other locking &sk_buff functions
 *  safely.
 *  
 *  A buffer cannot be placed on two lists at the same time.
 *  */
void skb_queue_head(struct sk_buff_head *list, struct sk_buff *newsk)
{
	unsigned long flags;

	spin_lock_irqsave(&list->lock, flags);
	__skb_queue_head(list, newsk);
	spin_unlock_irqrestore(&list->lock, flags);
}

/**
 *  skb_unlink  -   remove a buffer from a list
 *  @skb: buffer to remove
 *  @list: list to use
 *  
 *  Remove a packet from a list. The list locks are taken and this
 *  function is atomic with respect to other list locked calls
 *  
 *  You must know what list the SKB is on.
 *  */
void skb_unlink(struct sk_buff *skb, struct sk_buff_head *list)
{
	unsigned long flags;

	spin_lock_irqsave(&list->lock, flags);
	__skb_unlink(skb, list);
	spin_unlock_irqrestore(&list->lock, flags);
}   

/** 
 *  skb_dequeue_tail - remove from the tail of the queue
 *  @list: list to dequeue from
 *  
 *  Remove the tail of the list. The list lock is taken so the function
 *  may be used safely with other locking list functions. The tail item is
 *  returned or %NULL if the list is empty.
 *  */ 
struct sk_buff *skb_dequeue_tail(struct sk_buff_head *list)
{
	unsigned long flags;
	struct sk_buff *result;

	spin_lock_irqsave(&list->lock, flags);
	result = __skb_dequeue_tail(list);
	spin_unlock_irqrestore(&list->lock, flags);
	return result;
}   
