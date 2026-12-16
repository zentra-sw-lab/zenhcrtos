#define ELOG_OUTPUT_LVL ELOG_LVL_ERROR

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <errno.h>
#include <poll.h>
#include <kernel/types.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <kernel/module.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <kernel/soc/soc_common.h>
#include <hcuapi/amprpc.h>
#include <hcuapi/standby.h>
#include <nuttx/wqueue.h>
#include <sys/mman.h>
#include <linux/kthread.h>
#include <linux/bug.h>
#include <linux/semaphore.h>
#include <asm-generic/param.h>
#include "mmbox_reg_struct.h"
#include "smbox_reg_struct.h"
#include "mmbox_reg.h"
#include "smbox_reg.h"

struct amprpc_data {
	int irq;
	mmbox_reg_t *mmbox[8];
	smbox_reg_t *smbox[8];
};

struct amprpc_data g_amprpc_data = { 0 };

#define AMPRPC_HPWORKNAMW_NAME	"amprpc"
#define CONFIG_AMPRPC_TIMEOUT (30000)
#define CONFIG_NMBOX 8
#define CONFIG_NMBOX_CALL 4

#if (CONFIG_RPCMSG_NUM) > 32
#	error (CONFIG_RPCMSG_NUM) > 32
#endif
#if (CONFIG_NMBOX) > 8
#	error (CONFIG_NMBOX) > 8
#endif

static void msg_other_core(uint32_t msg);
static void *msgs[CONFIG_RPCMSG_NUM] = { 0 };

static wait_queue_head_t msg_wq[CONFIG_RPCMSG_NUM];

static int msgbitmap = 0;
static uint8_t mboxbitmap = 0;
static DEFINE_SEMAPHORE(bitmap_locker);
static struct semaphore msgres;
static struct semaphore mboxres;

static mmbox_reg_t *mmbox[8] = {
	(mmbox_reg_t *)&MMBOX0,
	(mmbox_reg_t *)&MMBOX1,
	(mmbox_reg_t *)&MMBOX2,
	(mmbox_reg_t *)&MMBOX3,
	(mmbox_reg_t *)&MMBOX4,
	(mmbox_reg_t *)&MMBOX5,
	(mmbox_reg_t *)&MMBOX6,
	(mmbox_reg_t *)&MMBOX7,
};

static smbox_reg_t *smbox[8] = {
	(smbox_reg_t *)&SMBOX0,
	(smbox_reg_t *)&SMBOX1,
	(smbox_reg_t *)&SMBOX2,
	(smbox_reg_t *)&SMBOX3,
	(smbox_reg_t *)&SMBOX4,
	(smbox_reg_t *)&SMBOX5,
	(smbox_reg_t *)&SMBOX6,
	(smbox_reg_t *)&SMBOX7,
};

static inline void __lock_bitmap(void)
{
	down(&bitmap_locker);
}

static inline void __unlock_bitmap(void)
{
	up(&bitmap_locker);
}

static int ffs32(int word)
{
	int r = 31;

	if (!word)
		return -1;

	if (!(word & 0xffff0000u)) {
		word <<= 16;
		r -= 16;
	}

	if (!(word & 0xff000000u)) {
		word <<= 8;
		r -= 8;
	}

	if (!(word & 0xf0000000u)) {
		word <<= 4;
		r -= 4;
	}

	if (!(word & 0xc0000000u)) {
		word <<= 2;
		r -= 2;
	}

	if (!(word & 0x80000000u)) {
		word <<= 1;
		r -= 1;
	}

	return r;
}

static int ffs8(uint8_t byte)
{
	int r = 7;

	if (!byte)
		return -1;

	if (!(byte & 0xf0)) {
		byte <<= 4;
		r -= 4;
	}

	if (!(byte & 0xc0)) {
		byte <<= 2;
		r -= 2;
	}

	if (!(byte & 0x80)) {
		byte <<= 1;
		r -= 1;
	}

	return r;
}

static void __work_notifier_worker(worker2_t worker, void *args, unsigned long param)
{
	worker(args, param);
}

static int rpc_unknown_id_cnt = 0;
static int rpc_unknown_dir_cnt = 0;
static void do_msg(void *msg)
{
	rpc_arg_t *rpc;

	rpc = (rpc_arg_t *)msg;
	if (rpc->dir == RPC_RET_M2S && rpc->status == RPC_STATUS_RETURN) {
		wake_up((wait_queue_head_t *)rpc->priv);
		return;
	} else if (rpc->dir == RPC_CALL_S2M && rpc->status == RPC_STATUS_SETUP) {
		switch (rpc->id) {
		case RPC_WORK_NOTIFIER_WORKER: {
			notifier_worker_arg_t *arg = (notifier_worker_arg_t *)msg;
			int sz = _IOC_SIZE(arg->evtype);

			REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_DOING);
			if (sz > 0) {
				__work_notifier_worker(arg->worker, arg->arg, (unsigned long)arg->pparam);
			} else {
				__work_notifier_worker(arg->worker, arg->arg, arg->param);
			}

			REG32_WRITE_SYNC(&arg->rpc.dir, RPC_RET_S2M);
			REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_RETURN);
			msg_other_core((uint32_t)arg);
			break;
		}

		default: {
			rpc_unknown_id_cnt++;
			//asm volatile("nop; .word 0x1000ffff; nop; nop;");
			break;
		}
		}
	} else {
		rpc_unknown_dir_cnt++;
	}

	return;
}

static void msg_other_core(uint32_t msg)
{
	int i;

	down(&mboxres);

	__lock_bitmap();
	i = ffs8(mboxbitmap);
	WARN(i == -1, "Error check!\n");
	mboxbitmap &= ~BIT(i);
	__unlock_bitmap();

	g_amprpc_data.mmbox[i]->mbox_data0.data = msg;
	write_sync();
	if (g_amprpc_data.mmbox[i]->mbox_data0.data != msg) {
		asm volatile("nop; .word 0x1000ffff; nop; nop; nop;");
	}
	g_amprpc_data.mmbox[i]->mbox_int_trig.int_trig = 1;
}

static void do_mbox_release(void *param)
{
	int i = (int)param;

	__lock_bitmap();
	mboxbitmap |= BIT(i);
	__unlock_bitmap();

	up(&mboxres);
}

int avp_open(char *buf, int flags, int mode)
{
	open_arg_t *arg;
	int i, ret;
	int extsz = strlen(buf) + 1;

	if (sizeof(*arg) + extsz > CONFIG_RPCMSG_SIZE) {
		printf("Error parameters too large %ld, giveup\n", sizeof(*arg) + extsz);
		return -EFAULT;
	}

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_OPEN;
	arg->flags = flags;
	arg->mode = mode;
	memcpy(arg->buf, buf, extsz);

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

int avp_close(int fd)
{
	close_arg_t *arg;
	int i, ret;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_CLOSE;
	arg->fd = fd;
	arg->ret = -1;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

ssize_t avp_read(int fd, char *buf, size_t nbytes)
{
	read_arg_t *arg;
	ssize_t ret;
	int i;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_READ;
	arg->fd = fd;
	arg->nbytes = nbytes;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	if (ret > 0) {
		memcpy(buf, arg->buf, arg->ret);
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

ssize_t avp_read2(int fd, char *buf, size_t nbytes)
{
	read2_arg_t *arg;
	ssize_t ret;
	int i;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_READ2;
	arg->fd = fd;
	arg->buf = buf;
	arg->nbytes = nbytes;
	cache_flush_invalidate(buf, nbytes);

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

ssize_t avp_write(int fd, char *buf, size_t nbytes)
{
	write_arg_t *arg;
	ssize_t ret;
	int i;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_WRITE;
	arg->fd = fd;
	arg->nbytes = nbytes;
	memcpy(arg->buf, buf, nbytes);

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

ssize_t avp_write2(int fd, char *buf, size_t nbytes)
{
	write2_arg_t *arg;
	ssize_t ret;
	int i;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_WRITE2;
	arg->fd = fd;
	arg->nbytes = nbytes;
	arg->buf = buf;
	cache_flush(buf, nbytes);

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}


int avp_ioctl2(int fd, unsigned int cmd, unsigned long args, rpc_cache_action_t *cache_actions)
{
	ioctl_arg_t *arg;
	int i, ret = 0;
	int sz = _IOC_SIZE(cmd);
	int dir = _IOC_DIR(cmd);

	if (sizeof(*arg) + sz > CONFIG_RPCMSG_SIZE) {
		printf("Error parameters too large %ld, giveup\n", sizeof(*arg) + sz);
		return -EFAULT;
	}

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	memset(&arg->cache_actions[0], 0, sizeof(arg->cache_actions));
	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_IOCTL;
	arg->fd = fd;
	arg->cmd = cmd;
	if ((dir & _IOC_WRITE) && sz > 0) {
		memcpy((void *)arg->parg, (void *)args, sz);
	} else {
		arg->arg = args;
	}
	if (cache_actions) {
		memcpy(&arg->cache_actions[0], cache_actions, sizeof(arg->cache_actions));
	}

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	if (cmd == STANDBY_ENTER)
		taskENTER_CRITICAL();
	msg_other_core((uint32_t)arg);
	if (cmd == STANDBY_ENTER) {
		register volatile unsigned int r;
		register unsigned int v = STANDBY_BOOTUP_SLOT(STANDBY_BOOTUP_SLOT_NR_UNDEF, STANDBY_BOOTUP_SLOT_FEATURE_STR_RESUME);
		while ((r = *(unsigned char *)&SYS_BOOTUP_SLOT_REG) != v);
		*(unsigned char *)&SYS_BOOTUP_SLOT_REG = 0;
	}

	if (cmd != STANDBY_ENTER) {
		if (wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT) <= 0) {
			ret = -1;
		} else {
			ret = arg->ret;
			if ((dir & _IOC_READ) && sz > 0) {
				memcpy((void *)args, (void *)arg->parg, sz);
			}
		}
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

int avp_poll(struct pollfd *fds, unsigned int nfds, int timeout_msecs)
{
	poll_arg_t *arg;
	int i, ret;
	int sz = sizeof(struct pollfd) * nfds;

	if (sizeof(*arg) + sz > CONFIG_RPCMSG_SIZE) {
		printf("Error parameters too large %ld, giveup\n", sizeof(*arg) + sz);
		return -EFAULT;
	}

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_POLL;
	arg->nfds = nfds;
	arg->timeout_msecs = timeout_msecs;

	memcpy((void *)arg->fds, (void *)fds, sz);

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
		memcpy((void *)fds, (void *)arg->fds, sz);
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

int avp_fpoll(int fd, void *qualifier)
{
	fpoll_arg_t *arg;
	int i, ret;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_FPOLL;
	arg->fd = fd;
	arg->qualifier = qualifier;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = 0;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

void *avp_mmap(void *start, size_t length, int prot, int flags, int fd, long offset)
{
	mmap_arg_t *arg;
	int i;
	void *ret;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_MMAP;
	arg->start = start;
	arg->length = length;
	arg->prot = prot;
	arg->flags = flags;
	arg->fd = fd;
	arg->offset = offset;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = NULL;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

int avp_work_notifier_oneshot_setup_proxy2(unsigned int evtype, worker2_t worker, void *args, void *qualifier)
{
	work_notifier_setup_arg_t *arg;
	int i, ret;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_WORK_NOTIFIER_ONESHOT_SETUP_PROXY;
	arg->evtype = evtype;
	arg->worker = worker;
	arg->arg = args;
	arg->qualifier = qualifier;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

int avp_work_notifier_oneshot_setup_proxy(unsigned int evtype, worker2_t worker, void *args)
{
	return avp_work_notifier_oneshot_setup_proxy2(evtype, worker, args, NULL);
}

int avp_work_notifier_setup_proxy2(unsigned int evtype, worker2_t worker, void *args, void *qualifier)
{
	work_notifier_setup_arg_t *arg;
	int i, ret;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_WORK_NOTIFIER_SETUP_PROXY;
	arg->evtype = evtype;
	arg->worker = worker;
	arg->arg = args;
	arg->qualifier = qualifier;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}

int avp_work_notifier_setup_proxy(unsigned int evtype, worker2_t worker, void *args)
{
	return avp_work_notifier_setup_proxy2(evtype, worker, args, NULL);
}

int avp_work_notifier_teardown(int key)
{
	work_notifier_teardown_arg_t *arg;
	int i, ret;

	down(&msgres);

	__lock_bitmap();
	i = ffs32(msgbitmap);
	WARN(i == -1, "Error check!\n");
	msgbitmap &= ~BIT(i);
	__unlock_bitmap();

	arg = msgs[i];

	arg->rpc.priv = (unsigned int)&msg_wq[i];
	arg->rpc.dir = RPC_CALL_M2S;
	arg->rpc.id = RPC_WORK_NOTIFIER_TEARDOWN;
	arg->key = key;

	REG32_WRITE_SYNC(&arg->rpc.dir, RPC_CALL_M2S);
	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_SETUP);
	msg_other_core((uint32_t)arg);
	if (!wait_event_timeout(msg_wq[i], arg->rpc.dir == RPC_RET_M2S, CONFIG_AMPRPC_TIMEOUT)) {
		ret = -1;
	} else {
		ret = arg->ret;
	}

	REG32_WRITE_SYNC(&arg->rpc.status, RPC_STATUS_FINISHED);

	__lock_bitmap();
	msgbitmap |= BIT(i);
	__unlock_bitmap();

	up(&msgres);

	return ret;
}


static struct work_s *find_work(void)
{
	static struct work_s work[CONFIG_RPCWORK_NUM] = { 0 };
	int i;

	for (i = 0; i < CONFIG_RPCWORK_NUM; i++) {
		if (work_available(&work[i]))
			break;
	}

	if (i == CONFIG_RPCWORK_NUM) {
		/* Not enough works for RPC, all works are busy */
		printf("Not enough works for RPC, all works are busy\n");
	}

	return &work[i];
}

static void amprpc_mbox_isr(uint32_t param)
{
	int i;
	uint32_t val, msg;

	for (i = 0; i < CONFIG_NMBOX; i++) {
		val = g_amprpc_data.mmbox[i]->mbox_int_enst.val;
		if (val & F_MMBOX_0008_INT_CBK_STA) {
			if (i >= 4) {
				asm volatile("nop; .word 0x1000ffff; nop; nop;");
			}
			work_queue(RPCWORK, find_work(), do_mbox_release, (void *)i, 0);
			g_amprpc_data.mmbox[i]->mbox_int_enst.val =
				(val & (~F_MMBOX_0008_INT_REC_STA)) |
				F_MMBOX_0008_INT_CBK_STA;
			while (g_amprpc_data.mmbox[i]->mbox_int_enst.val & F_MMBOX_0008_INT_CBK_STA);
		}

		if (val & F_MMBOX_0008_INT_REC_STA) {
			if (i < 4) {
				asm volatile("nop; .word 0x1000ffff; nop; nop;");
			}
			msg = g_amprpc_data.smbox[i]->mbox_data0.data;
			g_amprpc_data.smbox[i]->mbox_data0.data = 0;
			while (g_amprpc_data.smbox[i]->mbox_data0.data != 0);
			work_queue(RPCWORK, find_work(), do_msg, (void *)msg, 0);

			/* First, clear interrupt status first */
			g_amprpc_data.mmbox[i]->mbox_int_enst.val =
				(val & (~F_MMBOX_0008_INT_CBK_STA)) |
				F_MMBOX_0008_INT_REC_STA;
			while (g_amprpc_data.mmbox[i]->mbox_int_enst.val & F_MMBOX_0008_INT_REC_STA);

			/* Second, inform other cpu to release mbox */
			g_amprpc_data.mmbox[i]->mbox_int_clr.val = 1;
		}
	}

	return;
}

static void amprpc_mbox_init(struct amprpc_data *priv)
{
	int i;

	/* setup interrupt for msg out */
	for (i = 0; i < 4; i++) {
		priv->mmbox[i]->mbox_int_enst.val = F_MMBOX_0008_INT_CBK_EN | F_MMBOX_0008_INT_CBK_STA;
	}

	/* setup interrupt for msg in */
	for (i = 4; i < 8; i++) {
		priv->mmbox[i]->mbox_int_enst.val = F_MMBOX_0008_INT_REC_EN | F_MMBOX_0008_INT_REC_STA;
	}

	xPortInterruptInstallISR((uint32_t)&MBOX_INTR, amprpc_mbox_isr, (uint32_t)NULL);
}

static void *arch_dma_set_uncached(void *addr, size_t size)
{
	return (void *)((0x1fffffff & ((uint32_t)addr)) + 0xA0000000);
}

static int amprpc_master_init(void)
{
	int i;
	struct amprpc_data *priv = &g_amprpc_data;

	msgs[0] = memalign(32, CONFIG_RPCMSG_SIZE * CONFIG_RPCMSG_NUM);
	if (msgs[0] == NULL) {
		return -ENOMEM;
	}

	cache_flush_invalidate(msgs[0], CONFIG_RPCMSG_SIZE * CONFIG_RPCMSG_NUM);

	msgs[0] = arch_dma_set_uncached(msgs[0], CONFIG_RPCMSG_SIZE * CONFIG_RPCMSG_NUM);
	for (i = 1; i < CONFIG_RPCMSG_NUM; i++) {
		msgs[i] = msgs[i - 1] + CONFIG_RPCMSG_SIZE;
	}

	msgbitmap = (1 << CONFIG_RPCMSG_NUM) - 1;
	mboxbitmap = (1 << CONFIG_NMBOX_CALL) - 1;

	for (i = 0; i < 8; i++) {
		priv->mmbox[i] = mmbox[i];
	}

	for (i = 0; i < 8; i++) {
		priv->smbox[i] = smbox[i];
	}

	for (i = 0; i <  CONFIG_RPCMSG_NUM; i++) {
		init_waitqueue_head(&msg_wq[i]);
	}

	sema_init(&msgres, CONFIG_RPCMSG_NUM);
	sema_init(&mboxres, CONFIG_NMBOX_CALL);

	amprpc_mbox_init(priv);

	return 0;
}

module_core(amprpc_master, amprpc_master_init, NULL, 0)
