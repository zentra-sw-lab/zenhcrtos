#include <stdio.h>
#include "jenc_rdo.h"

static inline void hsvc_hnd_jenc_rdo_q_init(struct hsvc_hnd_jenc_rdo_q *q,
                     unsigned idx, unsigned size, unsigned thr)
{
	q->idx = (uint8_t)idx;
	q->max = (uint8_t)(size - 1);
	q->cnt = 0;
	q->thr = (int8_t)thr;
}

enum hsvc_hnd_jenc_rdo_q_op_result {
	HSVC_HND_JENC_RDO_Q_OP_RESULT_FAILED,
	HSVC_HND_JENC_RDO_Q_OP_RESULT_OK,
	HSVC_HND_JENC_RDO_Q_OP_RESULT_THR_REACHED,
};

static inline enum hsvc_hnd_jenc_rdo_q_op_result hsvc_hnd_jenc_rdo_q_step_down(struct hsvc_hnd_jenc_rdo_q *q)
{
	if (q->idx > 0) {
#if 0
		q->idx--;
#else
		if(q->idx < 2)
			q->idx--;
		else
			q->idx -= q->idx/2;
#endif
		return --q->cnt > -q->thr ? HSVC_HND_JENC_RDO_Q_OP_RESULT_OK
			: HSVC_HND_JENC_RDO_Q_OP_RESULT_THR_REACHED;
	} else
		return HSVC_HND_JENC_RDO_Q_OP_RESULT_FAILED;
}

static inline enum hsvc_hnd_jenc_rdo_q_op_result hsvc_hnd_jenc_rdo_q_step_up(struct hsvc_hnd_jenc_rdo_q *q)
{
	if (q->idx < q->max) {
#if 0
		uint8_t inc = q->max - q->idx;
		(void)inc;
#else
		q->idx++;
#endif
		return ++q->cnt < q->thr ? HSVC_HND_JENC_RDO_Q_OP_RESULT_OK
			: HSVC_HND_JENC_RDO_Q_OP_RESULT_THR_REACHED;
	} else
		return HSVC_HND_JENC_RDO_Q_OP_RESULT_FAILED;
}

static inline void hsvc_hnd_jenc_rdo_q_reset_cnt(struct hsvc_hnd_jenc_rdo_q *q)
{
	q->cnt = 0;
}

void hsvc_hnd_jenc_rdo_init(struct hsvc_hnd_jenc_rdo *rdo,
	unsigned y_q_tbl_size, unsigned y_q_tbl_idx, unsigned y_op_cntr_thr,
	unsigned c_q_tbl_size, unsigned c_q_tbl_idx, unsigned c_op_cntr_thr)
{
	rdo->last_q = NULL;
	hsvc_hnd_jenc_rdo_q_init(&rdo->y_q, y_q_tbl_idx, y_q_tbl_size, y_op_cntr_thr);
	hsvc_hnd_jenc_rdo_q_init(&rdo->c_q, c_q_tbl_idx, c_q_tbl_size, c_op_cntr_thr);
	rdo->c_y_q_diff = (int)c_q_tbl_idx - (int)y_q_tbl_idx;
}

static inline struct hsvc_hnd_jenc_rdo_q *hsvc_hnd_jenc_rdo_switch_component(struct hsvc_hnd_jenc_rdo *rdo)
{
	struct hsvc_hnd_jenc_rdo_q *q = rdo->last_q == &rdo->y_q ? &rdo->c_q
		: &rdo->y_q;
	hsvc_hnd_jenc_rdo_q_reset_cnt(rdo->last_q);
	rdo->last_q = q;
	return q;
}

typedef enum hsvc_hnd_jenc_rdo_q_op_result (*hsvc_hnd_jenc_op_func)(struct hsvc_hnd_jenc_rdo_q *q);

void hsvc_hnd_jenc_rdo_rate_control(struct hsvc_hnd_jenc_rdo *rdo, enum hsvc_hnd_jenc_rdo_op op)
{
	hsvc_hnd_jenc_op_func op_func = NULL;
	if (op == HSVC_HND_JENC_RDO_OP_INCREASE_BITRATE) {
		if (rdo->last_q == NULL ||
			rdo->y_q.idx >= rdo->c_q.idx - rdo->c_y_q_diff)
			rdo->last_q = &rdo->y_q;
		op_func = hsvc_hnd_jenc_rdo_q_step_down;
	} else if (op == HSVC_HND_JENC_RDO_OP_REDUCE_BITRATE) {
		if (rdo->last_q == NULL ||
			rdo->y_q.idx >= rdo->c_q.idx - rdo->c_y_q_diff)
			rdo->last_q = &rdo->c_q;
		op_func = hsvc_hnd_jenc_rdo_q_step_up;
	}
	if (op_func) {
		int op_res = op_func(rdo->last_q);
		if (op_res == HSVC_HND_JENC_RDO_Q_OP_RESULT_FAILED) {
			struct hsvc_hnd_jenc_rdo_q *q = hsvc_hnd_jenc_rdo_switch_component(rdo);
			op_res = op_func(q);
		} else if (op_res == HSVC_HND_JENC_RDO_Q_OP_RESULT_THR_REACHED) {
			hsvc_hnd_jenc_rdo_switch_component(rdo);
		}
	}
}
