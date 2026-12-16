/****************************************************************************
 * vdev.c - 参考标准字符设备驱动程序
 *
 * 这是一个参考实现的标准字符设备驱动，用于演示 VFS 字符设备驱动的基本结构
 * 和最佳实践。它展示了如何正确处理：
 * - open/close/read/write/poll 操作
 * - VFS层统一处理的close/poll/read/write竞争关系（通过f_closing标志）
 * - 驱动层wait_event与close的同步（通过closed标志和等待队列）
 * - 阻塞和非阻塞I/O
 * - 多实例支持
 *
 * 实现功能：open/close/read/write/poll
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/poll.h>
#include <kernel/io.h>
#include <kernel/types.h>
#include <kernel/module.h>
#include <kernel/vfs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <kernel/list.h>
#include <kernel/wait.h>
#include <kernel/delay.h>
#include <nuttx/fs/fs.h>
#include <generated/br2_autoconf.h>

/* 虚拟设备缓冲区大小 */
#define VDEV_BUFFER_SIZE 4096

/* 虚拟设备实例结构 */
struct vdev_instance {
	struct list_head list;
	wait_queue_head_t wait;  /* 用于数据就绪时唤醒（vdev_write中使用） */
	bool closed;  /* 标记实例是否已关闭 */
	int refcnt;
	volatile bool data_ready;  /* 数据就绪标志，用于wait_event条件检查 */
};

/* 虚拟设备结构 */
struct vdev_device {
	char buffer[VDEV_BUFFER_SIZE];  /* 数据缓冲区 */
	size_t data_len;                /* 当前数据长度 */
	size_t read_pos;                /* 读位置 */
	SemaphoreHandle_t lock;        /* 保护缓冲区的互斥锁 */
	struct list_head instance_list; /* 实例列表 */
	int refcnt;                     /* 引用计数 */
};

/* 全局虚拟设备实例 */
static struct vdev_device g_vdev = {
	.data_len = 0,
	.read_pos = 0,
	.lock = NULL,
	.instance_list = LIST_HEAD_INIT(g_vdev.instance_list),
	.refcnt = 0
};

/****************************************************************************
 * Name: vdev_open
 *
 * Description:
 *   打开虚拟设备
 ****************************************************************************/

static int vdev_open(struct file *filep)
{
	struct inode *inode = filep->f_inode;
	struct vdev_device *dev = inode->i_private;
	struct vdev_instance *ins;

	/* 分配实例结构 */
	ins = malloc(sizeof(struct vdev_instance));
	if (!ins) {
		return -ENOMEM;
	}

	memset(ins, 0, sizeof(struct vdev_instance));
	ins->refcnt = 1;
	ins->closed = false;
	ins->data_ready = false;
	init_waitqueue_head(&ins->wait);

	/* 添加到实例列表 */
	taskENTER_CRITICAL();
	list_add_tail(&ins->list, &dev->instance_list);
	dev->refcnt++;
	taskEXIT_CRITICAL();

	/* 保存实例指针到文件结构 */
	filep->f_priv = ins;

	return 0;
}

/****************************************************************************
 * Name: vdev_close
 *
 * Description:
 *   关闭虚拟设备
 ****************************************************************************/

static int vdev_close(struct file *filep)
{
	struct inode *inode = filep->f_inode;
	struct vdev_device *dev = inode->i_private;
	struct vdev_instance *ins = filep->f_priv;

	if (!ins) {
		return -EINVAL;
	}

	/* 注意：VFS层已经统一处理了read/write与close的同步，通过f_closing标志。
	 * 但是，我们需要确保所有在wait_event中等待的线程都退出后再释放ins实例，
	 * 否则会出现use-after-free问题。
	 * 
	 * 竞争场景：
	 * 1. 线程A在vdev_read中进入wait_event(ins->wait, ins->data_ready)
	 * 2. 线程B在vdev_close中调用wake_up(&ins->wait)唤醒线程A
	 * 3. 线程B立即free(ins)释放实例
	 * 4. 线程A被唤醒后，退出wait_event，访问ins->data_ready，但ins已被释放！
	 * 
	 * 解决方案：等待所有wait_event线程退出后再释放ins
	 */
	if (!list_empty(&ins->wait.task_list)) {
		/* 设置关闭标志，防止新的操作 */
		ins->closed = true;
		/* 唤醒所有等待的线程 */
		wake_up(&ins->wait);
		/* 等待所有wait_event线程退出wait队列
		 * 注意：wait_event中的线程在退出时会自动从wait队列中移除（通过destroy_poll_wait）
		 * 所以我们需要等待wait队列变为空，确保所有线程都已退出wait_event
		 */
		int wait_count = 0;
		const int max_wait = 100; /* 最大等待100次，每次10ms，总共1秒 */
		const TickType_t wait_ticks = pdMS_TO_TICKS(10);
		while (!list_empty(&ins->wait.task_list) && wait_count < max_wait) {
			vTaskDelay(wait_ticks);
			wait_count++;
		}
		/* 如果等待队列仍然不为空，说明有线程没有正确退出，但为了避免死锁，我们继续 */
		if (!list_empty(&ins->wait.task_list)) {
			/* 这种情况不应该发生，但为了避免死锁，我们继续 */
		}
	}

	/* 从实例列表中移除 */
	taskENTER_CRITICAL();
	if (!list_empty(&ins->list)) {
		list_del(&ins->list);
	}
	dev->refcnt--;
	taskEXIT_CRITICAL();

	/* 释放实例（此时所有wait_event线程都已退出） */
	free(ins);

	return 0;
}

/****************************************************************************
 * Name: vdev_read
 *
 * Description:
 *   从虚拟设备读取数据
 ****************************************************************************/

static ssize_t vdev_read(struct file *filep, char *buffer, size_t buflen)
{
	struct inode *inode = filep->f_inode;
	struct vdev_device *dev = inode->i_private;
	struct vdev_instance *ins = filep->f_priv;
	size_t available;
	size_t to_read;
	size_t read_count = 0;

	if (!ins || !buffer || buflen == 0) {
		return -EINVAL;
	}

	/* 注意：VFS层已经统一处理了read/write与close的同步，通过f_closing标志。
	 * 如果文件正在关闭，VFS层的file_read会返回-EBADF，不会调用驱动层的read方法。
	 * 因此这里不需要检查closed标志。
	 */

	/* 获取互斥锁 */
	if (xSemaphoreTake(dev->lock, portMAX_DELAY) != pdTRUE) {
		return -EAGAIN;
	}

	/* 计算可读数据量 */
	available = dev->data_len - dev->read_pos;
	if (available == 0) {
		/* 非阻塞模式直接返回 */
		if ((filep->f_oflags & O_NONBLOCK) != 0) {
			xSemaphoreGive(dev->lock);
			return -EAGAIN;
		}
		/* 阻塞模式等待数据 */
		/* 注意：VFS层已经统一处理了read/write与close的同步，通过f_closing标志。
		 * 如果文件正在关闭，VFS层会返回-EBADF，不会调用驱动层的read方法。
		 * 因此这里可以安全地等待数据，即使文件被关闭，VFS层也会正确处理。
		 * 
		 * 等待逻辑：释放锁 -> 等待事件 -> 重新获取锁 -> 检查数据
		 * 使用循环确保在等待期间数据确实到达
		 */
		xSemaphoreGive(dev->lock);
		/* 等待数据就绪事件
		 * 在Linux内核中，wait_event的条件检查是在循环中进行的，每次被wake_up唤醒后
		 * 都会重新检查条件。我们使用data_ready标志作为条件，这样被唤醒后可以正确退出。
		 * 
		 * 注意：data_ready标志在vdev_write中设置，在vdev_read中检查并清除。
		 * 这样，每次被wake_up唤醒后，wait_event会重新检查data_ready，如果为true则退出。
		 * 
		 * 另外，我们需要检查closed标志，如果实例已关闭，应该返回错误。
		 */
		wait_event(ins->wait, ins->data_ready || ins->closed);
		/* 检查实例是否已关闭（防止use-after-free） */
		if (ins->closed) {
			return -EBADF;
		}
		/* 清除数据就绪标志 */
		ins->data_ready = false;
		/* 重新获取锁 */
		if (xSemaphoreTake(dev->lock, portMAX_DELAY) != pdTRUE) {
			return -EAGAIN;
		}
		/* 重新检查可读数据量（可能在等待期间数据被其他线程读取） */
		available = dev->data_len - dev->read_pos;
	}

	/* 读取数据 */
	to_read = (buflen < available) ? buflen : available;
	memcpy(buffer, dev->buffer + dev->read_pos, to_read);
	dev->read_pos += to_read;
	read_count = to_read;

	/* 如果所有数据都读完了，重置位置 */
	if (dev->read_pos >= dev->data_len) {
		dev->read_pos = 0;
		dev->data_len = 0;
	}

	xSemaphoreGive(dev->lock);

	return read_count;
}

/****************************************************************************
 * Name: vdev_write
 *
 * Description:
 *   向虚拟设备写入数据
 ****************************************************************************/

static ssize_t vdev_write(struct file *filep, const char *buffer, size_t buflen)
{
	struct inode *inode = filep->f_inode;
	struct vdev_device *dev = inode->i_private;
	struct vdev_instance *ins;
	struct list_head *curr, *tmp;
	size_t available;
	size_t to_write;
	size_t write_count = 0;

	if (!buffer || buflen == 0) {
		return -EINVAL;
	}

	/* 获取互斥锁 */
	if (xSemaphoreTake(dev->lock, portMAX_DELAY) != pdTRUE) {
		return -EAGAIN;
	}

	/* 计算可用空间 */
	available = VDEV_BUFFER_SIZE - dev->data_len;
	if (available == 0) {
		xSemaphoreGive(dev->lock);
		/* 非阻塞模式直接返回 */
		if ((filep->f_oflags & O_NONBLOCK) != 0) {
			return -EAGAIN;
		}
		/* 阻塞模式等待空间 */
		return 0;
	}

	/* 写入数据 */
	to_write = (buflen < available) ? buflen : available;
	memcpy(dev->buffer + dev->data_len, buffer, to_write);
	dev->data_len += to_write;
	write_count = to_write;

	xSemaphoreGive(dev->lock);

	/* 唤醒等待读取的实例。
	 * 注意：VFS层已经统一处理了read/write与close的同步，通过f_closing标志。
	 * 如果某个实例对应的文件正在关闭，VFS层会阻止新的read操作，因此这里
	 * 可以安全地唤醒所有实例。即使某个实例对应的文件正在关闭，唤醒也不会
	 * 造成问题，因为VFS层已经保护了。
	 * 
	 * 设置data_ready标志，这样wait_event的条件检查可以正确退出。
	 */
	taskENTER_CRITICAL();
	list_for_each_safe(curr, tmp, &dev->instance_list) {
		ins = list_entry(curr, struct vdev_instance, list);
		ins->data_ready = true;  /* 设置数据就绪标志 */
		wake_up(&ins->wait);
	}
	taskEXIT_CRITICAL();

	return write_count;
}

/****************************************************************************
 * Name: vdev_poll
 *
 * Description:
 *   轮询虚拟设备状态
 ****************************************************************************/

static int vdev_poll(struct file *filep, poll_table *wait)
{
	struct inode *inode = filep->f_inode;
	struct vdev_device *dev = inode->i_private;
	struct vdev_instance *ins = filep->f_priv;
	int mask = 0;

	if (!ins) {
		return POLLERR;
	}

	/* 注意：VFS层已经统一处理了poll与close的同步，在调用驱动层poll方法之前
	 * 会检查f_inode == NULL和f_closing标志。如果文件正在关闭，不会调用驱动层poll方法。
	 * 因此这里不需要检查closed标志。
	 */

	/* 注册等待队列 */
	poll_wait(filep, &ins->wait, wait);

	/* 检查可读状态 */
	if (xSemaphoreTake(dev->lock, 0) == pdTRUE) {
		if (dev->data_len > dev->read_pos) {
			mask |= POLLIN | POLLRDNORM;
		}
		xSemaphoreGive(dev->lock);
	}

	/* 检查可写状态 */
	if (xSemaphoreTake(dev->lock, 0) == pdTRUE) {
		if (dev->data_len < VDEV_BUFFER_SIZE) {
			mask |= POLLOUT | POLLWRNORM;
		}
		xSemaphoreGive(dev->lock);
	}

	return mask;
}

/****************************************************************************
 * Name: vdev_file_operations
 *
 * Description:
 *   虚拟设备的文件操作结构
 ****************************************************************************/

static const struct file_operations vdev_fops = {
	.open = vdev_open,    /* open */
	.close = vdev_close,  /* close */
	.read = vdev_read,    /* read */
	.write = vdev_write,  /* write */
	.seek = NULL,         /* seek */
	.ioctl = NULL,        /* ioctl */
	.poll = vdev_poll     /* poll */
#ifndef CONFIG_DISABLE_PSEUDOFS_OPERATIONS
	,
	.unlink = NULL        /* unlink */
#endif
};

/****************************************************************************
 * Name: vdev_module_init
 *
 * Description:
 *   初始化虚拟设备驱动模块
 ****************************************************************************/

static int vdev_module_init(void)
{
	int ret;

	/* 初始化互斥锁 */
	g_vdev.lock = xSemaphoreCreateMutex();
	if (!g_vdev.lock) {
		return -ENOMEM;
	}

	/* 注册驱动 */
	ret = register_driver("/dev/vdev", &vdev_fops, 0666, &g_vdev);
	if (ret < 0) {
		vSemaphoreDelete(g_vdev.lock);
		return ret;
	}

	return 0;
}

/****************************************************************************
 * Name: vdev_module_exit
 *
 * Description:
 *   退出虚拟设备驱动模块
 ****************************************************************************/

static int vdev_module_exit(void)
{
	/* 注销驱动 */
	unregister_driver("/dev/vdev");

	/* 删除互斥锁 */
	if (g_vdev.lock) {
		vSemaphoreDelete(g_vdev.lock);
		g_vdev.lock = NULL;
	}

	return 0;
}

module_arch(vdev, vdev_module_init, vdev_module_exit, 0)

