#ifndef PIC_BGRA_DEC_SHOW_H
#define PIC_BGRA_DEC_SHOW_H

#include <stdint.h>
#include <sys/time.h>

#include <ffplayer.h>

struct pic_bgra_dec_show_ctx {
	void *img;
	void *img_dsc;
	void *pending_img_dsc;
	HCPicDecData *data;
	HCPicDecData *pending_data;
	volatile int *stop_flag;
	int screen_w;
	int screen_h;
	int dst_w;
	int dst_h;
	struct timeval start_tv;
	int start_marked;
};

int pic_bgra_dec_show_open(struct pic_bgra_dec_show_ctx *ctx);
void pic_bgra_dec_show_mark_start(struct pic_bgra_dec_show_ctx *ctx);
void pic_bgra_dec_show_wait_until_ms(struct pic_bgra_dec_show_ctx *ctx, int target_ms);
int pic_bgra_dec_show_frame(struct pic_bgra_dec_show_ctx *ctx,
			    HCPicDecData *data, int width, int height, int pitch,
			    int pts_ms);
void pic_bgra_dec_show_close(struct pic_bgra_dec_show_ctx *ctx);

#endif
