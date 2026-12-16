#pragma once

#include <stdint.h>

enum hsvc_hnd_jenc_rdo_op {
	HSVC_HND_JENC_RDO_OP_KEEP,
	HSVC_HND_JENC_RDO_OP_REDUCE_BITRATE,
	HSVC_HND_JENC_RDO_OP_INCREASE_BITRATE,
};

struct hsvc_hnd_jenc_rdo_q {
	uint8_t idx;
	uint8_t max;
	int8_t cnt;
	int8_t thr;
};

struct hsvc_hnd_jenc_rdo {
	struct hsvc_hnd_jenc_rdo_q *last_q;
	struct hsvc_hnd_jenc_rdo_q y_q;
	struct hsvc_hnd_jenc_rdo_q c_q;
	int c_y_q_diff;
};

void hsvc_hnd_jenc_rdo_init(struct hsvc_hnd_jenc_rdo *rdo,
	unsigned y_q_tbl_size, unsigned y_q_tbl_idx, unsigned y_op_cntr_thr,
	unsigned c_q_tbl_size, unsigned c_q_tbl_idx, unsigned c_op_cntr_thr);
void hsvc_hnd_jenc_rdo_rate_control(struct hsvc_hnd_jenc_rdo *rdo, enum hsvc_hnd_jenc_rdo_op op);

static inline int hsvc_hnd_jenc_rdo_y_q_index(const struct hsvc_hnd_jenc_rdo *rdo)
{
	return rdo->y_q.idx;
}

static inline int hsvc_hnd_jenc_rdo_c_q_index(const struct hsvc_hnd_jenc_rdo *rdo)
{
	return rdo->c_q.idx;
}
