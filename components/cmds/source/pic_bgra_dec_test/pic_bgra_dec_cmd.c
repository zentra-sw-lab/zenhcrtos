#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <pthread.h>

#include <libavutil/error.h>
#include <libavutil/mem.h>

#include <ffplayer.h>
#include <kernel/lib/console.h>

#include "pic_bgra_dec_show.h"

#define PIC_BGRA_DEC_DST_W_DEFAULT	1920
#define PIC_BGRA_DEC_DST_H_DEFAULT	1080
#define PIC_BGRA_LAST_FRAME_HOLD_MS	3000
#define PIC_BGRA_DEC_MAX_PLAYLIST	4096
#define PIC_BGRA_DEC_PATH_MAX		1024

#define PIC_BGRA_CMD_NONE	0
#define PIC_BGRA_CMD_PREV	1
#define PIC_BGRA_CMD_NEXT	2

#define PIC_BGRA_RET_PREV	2
#define PIC_BGRA_RET_NEXT	3

#define PIC_BGRA_HOLD_OK	0
#define PIC_BGRA_HOLD_PREV	1
#define PIC_BGRA_HOLD_NEXT	2
#define PIC_BGRA_HOLD_STOP	3

static pthread_t g_play_thread;
static volatile int g_play_thread_active;
static int g_dst_w = PIC_BGRA_DEC_DST_W_DEFAULT;
static int g_dst_h = PIC_BGRA_DEC_DST_H_DEFAULT;

struct pic_bgra_play_ctrl {
	pthread_mutex_t lock;
	volatile int stop;
	volatile int paused;
	volatile int pending_cmd;
	volatile int current_index;
};

static struct pic_bgra_play_ctrl g_ctrl = {
	.lock = PTHREAD_MUTEX_INITIALIZER,
	.stop = 0,
	.paused = 0,
	.pending_cmd = PIC_BGRA_CMD_NONE,
	.current_index = 0,
};

struct pic_bgra_dec_play_job {
	char **paths;
	int path_count;
	int show;
	int crop;
	int playlist_loop;
	int dst_w;
	int dst_h;
	rotate_type_e rotate;
	mirror_type_e mirror;
};

static const char *pic_bgra_dec_image_exts[] = {
	".png", ".jpg", ".jpeg", ".gif", ".ico", ".tga",
	".tif", ".tiff", ".webp", ".bmp", NULL
};

static void pic_bgra_dec_fill_job_defaults(struct pic_bgra_dec_play_job *job)
{
	job->show = 1;
	job->crop = 0;
	job->dst_w = g_dst_w;
	job->dst_h = g_dst_h;
	job->rotate = ROTATE_TYPE_0;
	job->mirror = MIRROR_TYPE_NONE;
}

static void pic_bgra_dec_print_result(const char *path, HCPicDecArgs *args)
{
	printf("PIC_BGRA_DEC\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n",
		path, args->src_width, args->src_height,
		args->out_width, args->out_height, args->out_size,
		(int)args->exif_rotate, (int)args->exif_mirror,
		args->duration_ms, args->pts_ms);
}

static int pic_bgra_dec_is_dir(const char *path)
{
	struct stat st;

	if (!path || stat(path, &st) != 0)
		return 0;
	return S_ISDIR(st.st_mode);
}

static int pic_bgra_dec_match_image_ext(const char *name)
{
	const char *dot = strrchr(name, '.');
	int i;

	if (!dot)
		return 0;

	for (i = 0; pic_bgra_dec_image_exts[i]; i++) {
		if (!strcasecmp(dot, pic_bgra_dec_image_exts[i]))
			return 1;
	}
	return 0;
}

static int pic_bgra_dec_cmp_strptr(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void pic_bgra_dec_free_paths(char **paths, int count)
{
	int i;

	if (!paths)
		return;

	for (i = 0; i < count; i++)
		free(paths[i]);
	free(paths);
}

static int pic_bgra_dec_add_path(char ***paths, int *count, int *cap, const char *path)
{
	char **list;
	char *dup;
	int new_cap;

	if (*count >= PIC_BGRA_DEC_MAX_PLAYLIST) {
		fprintf(stderr, "playlist too large (max %d)\n", PIC_BGRA_DEC_MAX_PLAYLIST);
		return -1;
	}

	dup = strdup(path);
	if (!dup)
		return -1;

	if (*count >= *cap) {
		new_cap = *cap ? *cap * 2 : 32;
		list = realloc(*paths, (size_t)new_cap * sizeof(char *));
		if (!list) {
			free(dup);
			return -1;
		}
		*paths = list;
		*cap = new_cap;
	}

	(*paths)[*count] = dup;
	(*count)++;
	return 0;
}

static int pic_bgra_dec_collect_images_recurse(const char *dirpath,
					       char ***paths, int *count, int *cap)
{
	DIR *dir;
	struct dirent *entry;
	struct stat st;
	char full_path[PIC_BGRA_DEC_PATH_MAX];

	dir = opendir(dirpath);
	if (!dir)
		return -1;

	while ((entry = readdir(dir)) != NULL) {
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;

		if (snprintf(full_path, sizeof(full_path), "%s/%s",
			     dirpath, entry->d_name) >= (int)sizeof(full_path))
			continue;

		if (stat(full_path, &st) != 0)
			continue;

		if (S_ISDIR(st.st_mode)) {
			if (pic_bgra_dec_collect_images_recurse(full_path, paths, count, cap) != 0) {
				closedir(dir);
				return -1;
			}
			continue;
		}

		if (!S_ISREG(st.st_mode))
			continue;

		if (!pic_bgra_dec_match_image_ext(entry->d_name))
			continue;

		if (pic_bgra_dec_add_path(paths, count, cap, full_path) != 0) {
			closedir(dir);
			return -1;
		}
	}

	closedir(dir);
	return 0;
}

static int pic_bgra_dec_build_playlist(const char *input, char ***paths, int *count)
{
	char **list = NULL;
	int cap = 0;

	*paths = NULL;
	*count = 0;

	if (pic_bgra_dec_is_dir(input)) {
		if (pic_bgra_dec_collect_images_recurse(input, &list, count, &cap) != 0) {
			pic_bgra_dec_free_paths(list, *count);
			return -1;
		}
		if (*count == 0) {
			fprintf(stderr, "no image files found under %s\n", input);
			return -1;
		}
		if (*count > 1)
			qsort(list, (size_t)*count, sizeof(char *), pic_bgra_dec_cmp_strptr);
		*paths = list;
		return 0;
	}

	if (pic_bgra_dec_add_path(&list, count, &cap, input) != 0)
		return -1;
	*paths = list;
	return 0;
}

static int pic_bgra_dec_should_stop(void)
{
	return g_ctrl.stop;
}

static int pic_bgra_dec_take_step_cmd(void)
{
	int cmd;

	pthread_mutex_lock(&g_ctrl.lock);
	cmd = g_ctrl.pending_cmd;
	if (cmd == PIC_BGRA_CMD_PREV || cmd == PIC_BGRA_CMD_NEXT)
		g_ctrl.pending_cmd = PIC_BGRA_CMD_NONE;
	pthread_mutex_unlock(&g_ctrl.lock);
	return cmd;
}

static int pic_bgra_dec_hold_with_ctrl(void)
{
	int elapsed = 0;
	int cmd;
	int paused;

	while (elapsed < PIC_BGRA_LAST_FRAME_HOLD_MS && !g_ctrl.stop) {
		cmd = pic_bgra_dec_take_step_cmd();
		if (cmd == PIC_BGRA_CMD_PREV)
			return PIC_BGRA_HOLD_PREV;
		if (cmd == PIC_BGRA_CMD_NEXT)
			return PIC_BGRA_HOLD_NEXT;

		pthread_mutex_lock(&g_ctrl.lock);
		paused = g_ctrl.paused;
		pthread_mutex_unlock(&g_ctrl.lock);

		if (paused) {
			usleep(10000);
			continue;
		}

		{
			int chunk = PIC_BGRA_LAST_FRAME_HOLD_MS - elapsed;

			if (chunk > 100)
				chunk = 100;
			usleep((useconds_t)chunk * 1000);
			elapsed += chunk;
		}
	}

	return g_ctrl.stop ? PIC_BGRA_HOLD_STOP : PIC_BGRA_HOLD_OK;
}

static int pic_bgra_dec_hold_ret_to_play(int hold_ret)
{
	if (hold_ret == PIC_BGRA_HOLD_PREV)
		return PIC_BGRA_RET_PREV;
	if (hold_ret == PIC_BGRA_HOLD_NEXT)
		return PIC_BGRA_RET_NEXT;
	if (hold_ret == PIC_BGRA_HOLD_STOP || g_ctrl.stop)
		return -1;
	return 0;
}

static void pic_bgra_dec_wait_playback_done(void)
{
	if (!g_play_thread_active)
		return;

	g_ctrl.stop = 1;
	while (g_play_thread_active)
		usleep(10000);

	pthread_mutex_lock(&g_ctrl.lock);
	g_ctrl.stop = 0;
	g_ctrl.paused = 0;
	g_ctrl.pending_cmd = PIC_BGRA_CMD_NONE;
	g_ctrl.current_index = 0;
	pthread_mutex_unlock(&g_ctrl.lock);
}

static int pic_bgra_dec_show_one(struct pic_bgra_dec_show_ctx *show,
				 HCPicDecData *data, int out_w, int out_h, int out_pitch,
				 int pts_ms)
{
	int ret;
	int cmd;

	cmd = pic_bgra_dec_take_step_cmd();
	if (cmd == PIC_BGRA_CMD_PREV) {
		if (data)
			hcplayer_pic_dec_data_free(data);
		return PIC_BGRA_RET_PREV;
	}
	if (cmd == PIC_BGRA_CMD_NEXT) {
		if (data)
			hcplayer_pic_dec_data_free(data);
		return PIC_BGRA_RET_NEXT;
	}

	if (!data || g_ctrl.stop)
		return g_ctrl.stop ? -1 : 0;

	ret = pic_bgra_dec_show_frame(show, data, out_w, out_h, out_pitch, pts_ms);
	if (ret < 0)
		hcplayer_pic_dec_data_free(data);
	return ret;
}

static int pic_bgra_dec_show_all(HCPicDecArgs *dec_args)
{
	struct pic_bgra_dec_show_ctx show = { 0 };
	HCPicDecFrame frame;
	int out_w = dec_args->out_width;
	int out_h = dec_args->out_height;
	int out_pitch = dec_args->out_pitch > 0 ? dec_args->out_pitch : out_w * 4;
	int ret;
	int hold_ret;
	int last_pts_ms = dec_args->pts_ms;
	int last_duration_ms = dec_args->duration_ms > 0 ? dec_args->duration_ms : 0;
	int stream_played = 0;

	if (g_ctrl.stop)
		return -1;

	show.stop_flag = &g_ctrl.stop;
	if (pic_bgra_dec_show_open(&show) != 0)
		return -1;

	pic_bgra_dec_show_mark_start(&show);
	ret = pic_bgra_dec_show_one(&show, dec_args->data, out_w, out_h, out_pitch,
				    dec_args->pts_ms);
	dec_args->data = NULL;
	if (ret == PIC_BGRA_RET_PREV || ret == PIC_BGRA_RET_NEXT)
		goto out;
	if (ret < 0)
		goto out;

	if (!dec_args->stream || g_ctrl.stop) {
		ret = g_ctrl.stop ? -1 : 0;
		goto out;
	}

	stream_played = 1;
	while (!g_ctrl.stop) {
		memset(&frame, 0, sizeof(frame));
		ret = hcplayer_pic_dec_read(dec_args->stream, &frame);
		if (ret < 0) {
			fprintf(stderr, "hcplayer_pic_dec_read failed: %d\n", ret);
			break;
		}
		if (frame.eos)
			break;

		last_pts_ms = frame.pts_ms;
		if (frame.duration_ms > 0)
			last_duration_ms = frame.duration_ms;

		ret = pic_bgra_dec_show_one(&show, frame.data, out_w, out_h, out_pitch,
					    frame.pts_ms);
		frame.data = NULL;
		if (ret == PIC_BGRA_RET_PREV || ret == PIC_BGRA_RET_NEXT)
			goto out;
		if (ret < 0)
			break;
	}

	if (ret >= 0 && stream_played && !g_ctrl.stop)
		pic_bgra_dec_show_wait_until_ms(&show, last_pts_ms + last_duration_ms);

out:
	if (dec_args->stream) {
		hcplayer_pic_dec_close(dec_args->stream);
		dec_args->stream = NULL;
	}

	if (ret == PIC_BGRA_RET_PREV || ret == PIC_BGRA_RET_NEXT) {
		pic_bgra_dec_show_close(&show);
		return ret;
	}

	if (ret >= 0 && !g_ctrl.stop) {
		hold_ret = pic_bgra_dec_hold_with_ctrl();
		ret = pic_bgra_dec_hold_ret_to_play(hold_ret);
	}

	pic_bgra_dec_show_close(&show);
	return g_ctrl.stop ? -1 : ret;
}

static void pic_bgra_dec_release_args(HCPicDecArgs *args)
{
	if (!args)
		return;

	hcplayer_pic_dec_data_free(args->data);
	args->data = NULL;
	if (args->stream) {
		hcplayer_pic_dec_close(args->stream);
		args->stream = NULL;
	}
}

static int pic_bgra_dec_process_one(const struct pic_bgra_dec_play_job *job,
				    const char *path, int show)
{
	HCPicDecArgs args = { 0 };
	int ret;

	if (g_ctrl.stop)
		return -1;

	args.url = (char *)path;
	args.dst_w = job->dst_w;
	args.dst_h = job->dst_h;
	args.mode = job->crop ? HC_PIC_DEC_MODE_CROP : HC_PIC_DEC_MODE_FIT;
	args.rotate = job->rotate;
	args.mirror = job->mirror;

	ret = hcplayer_pic_dec(&args);
	if (ret < 0) {
		fprintf(stderr, "hcplayer_pic_dec failed: %s (%d, %s)\n",
			path, ret, av_err2str(ret));
		return ret;
	}

	pic_bgra_dec_print_result(path, &args);

	if (show)
		ret = pic_bgra_dec_show_all(&args);
	else
		pic_bgra_dec_release_args(&args);

	if (g_ctrl.stop)
		return -1;
	return ret;
}

static void pic_bgra_dec_free_job(struct pic_bgra_dec_play_job *job)
{
	if (!job)
		return;

	pic_bgra_dec_free_paths(job->paths, job->path_count);
	free(job);
}

static int pic_bgra_dec_wrap_index(int index, int count, int loop)
{
	if (count <= 0)
		return 0;

	if (index < 0) {
		if (loop)
			return count - 1;
		return 0;
	}
	if (index >= count) {
		if (loop)
			return 0;
		return count - 1;
	}
	return index;
}

static void *pic_bgra_dec_play_thread(void *arg)
{
	struct pic_bgra_dec_play_job *job = arg;
	int i = 0;
	int ret;

	while (!g_ctrl.stop) {
		if (i >= job->path_count) {
			if (job->playlist_loop)
				i = 0;
			else
				break;
		}

		pthread_mutex_lock(&g_ctrl.lock);
		g_ctrl.current_index = i;
		pthread_mutex_unlock(&g_ctrl.lock);

		if (job->path_count > 1)
			printf("PIC_PLAYLIST\t%d/%d\t%s\n", i + 1, job->path_count,
			       job->paths[i]);

		ret = pic_bgra_dec_process_one(job, job->paths[i], job->show);
		if (g_ctrl.stop)
			break;

		if (ret == PIC_BGRA_RET_PREV) {
			i = pic_bgra_dec_wrap_index(i - 1, job->path_count,
						    job->playlist_loop);
			continue;
		}
		if (ret == PIC_BGRA_RET_NEXT) {
			i = pic_bgra_dec_wrap_index(i + 1, job->path_count,
						    job->playlist_loop);
			continue;
		}
		if (ret < 0) {
			if (job->playlist_loop || job->path_count > 1) {
				fprintf(stderr, "skip failed image, continue playlist: %s\n",
					job->paths[i]);
				i++;
				continue;
			}
			break;
		}

		i++;
	}

	pic_bgra_dec_free_job(job);
	g_play_thread_active = 0;
	return NULL;
}

static int pic_bgra_dec_start_playback(struct pic_bgra_dec_play_job *job)
{
	int ret;

	pic_bgra_dec_wait_playback_done();

	pthread_mutex_lock(&g_ctrl.lock);
	g_ctrl.stop = 0;
	g_ctrl.paused = 0;
	g_ctrl.pending_cmd = PIC_BGRA_CMD_NONE;
	g_ctrl.current_index = 0;
	pthread_mutex_unlock(&g_ctrl.lock);

	ret = pthread_create(&g_play_thread, NULL, pic_bgra_dec_play_thread, job);
	if (ret != 0) {
		fprintf(stderr, "pthread_create failed: %d\n", ret);
		pic_bgra_dec_free_job(job);
		return -ret;
	}

	pthread_detach(g_play_thread);
	g_play_thread_active = 1;
	printf("pic_bgra_dec playback started (%d file(s)). use stop to stop.\n",
	       job->path_count);
	if (job->playlist_loop)
		printf("playlist will loop. use prev/next/pause/resume to control.\n");
	return 0;
}

static int pic_bgra_dec_shell_enter(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	return 0;
}

static int pic_bgra_dec_play_cmd(int argc, char *argv[])
{
	struct pic_bgra_dec_play_job *job;
	int ret;

	if (argc < 2) {
		printf("usage: play <file>\n");
		return -1;
	}
	if (pic_bgra_dec_is_dir(argv[1])) {
		fprintf(stderr, "play expects a file, use scan for directory\n");
		return -1;
	}

	job = calloc(1, sizeof(*job));
	if (!job)
		return -ENOMEM;

	pic_bgra_dec_fill_job_defaults(job);
	ret = pic_bgra_dec_build_playlist(argv[1], &job->paths, &job->path_count);
	if (ret != 0) {
		free(job);
		return ret;
	}
	job->playlist_loop = 0;

	return pic_bgra_dec_start_playback(job);
}

static int pic_bgra_dec_scan_cmd(int argc, char *argv[])
{
	struct pic_bgra_dec_play_job *job;
	int ret;

	if (argc < 2) {
		printf("usage: scan <dir>\n");
		return -1;
	}
	if (!pic_bgra_dec_is_dir(argv[1])) {
		fprintf(stderr, "scan expects a directory\n");
		return -1;
	}

	job = calloc(1, sizeof(*job));
	if (!job)
		return -ENOMEM;

	pic_bgra_dec_fill_job_defaults(job);
	ret = pic_bgra_dec_build_playlist(argv[1], &job->paths, &job->path_count);
	if (ret != 0) {
		free(job);
		return ret;
	}
	job->playlist_loop = 1;

	return pic_bgra_dec_start_playback(job);
}

static int pic_bgra_dec_pause_cmd(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	if (!g_play_thread_active) {
		printf("no pic_bgra_dec playback is running\n");
		return -1;
	}

	pthread_mutex_lock(&g_ctrl.lock);
	g_ctrl.paused = 1;
	pthread_mutex_unlock(&g_ctrl.lock);
	printf("playback paused\n");
	return 0;
}

static int pic_bgra_dec_resume_cmd(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	if (!g_play_thread_active) {
		printf("no pic_bgra_dec playback is running\n");
		return -1;
	}

	pthread_mutex_lock(&g_ctrl.lock);
	g_ctrl.paused = 0;
	pthread_mutex_unlock(&g_ctrl.lock);
	printf("playback resumed\n");
	return 0;
}

static int pic_bgra_dec_stop_cmd(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	if (!g_play_thread_active) {
		printf("no pic_bgra_dec playback is running\n");
		return -1;
	}

	pic_bgra_dec_wait_playback_done();
	printf("pic_bgra_dec playback stopped\n");
	return 0;
}

static int pic_bgra_dec_prev_cmd(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	if (!g_play_thread_active) {
		printf("no pic_bgra_dec playback is running\n");
		return -1;
	}

	pthread_mutex_lock(&g_ctrl.lock);
	g_ctrl.pending_cmd = PIC_BGRA_CMD_PREV;
	g_ctrl.paused = 0;
	pthread_mutex_unlock(&g_ctrl.lock);
	printf("previous image\n");
	return 0;
}

static int pic_bgra_dec_next_cmd(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	if (!g_play_thread_active) {
		printf("no pic_bgra_dec playback is running\n");
		return -1;
	}

	pthread_mutex_lock(&g_ctrl.lock);
	g_ctrl.pending_cmd = PIC_BGRA_CMD_NEXT;
	g_ctrl.paused = 0;
	pthread_mutex_unlock(&g_ctrl.lock);
	printf("next image\n");
	return 0;
}

static int pic_bgra_dec_size_cmd(int argc, char *argv[])
{
	int w, h;

	if (argc < 3) {
		printf("usage: size <width> <height>\n");
		printf("current size: %d x %d\n", g_dst_w, g_dst_h);
		return -1;
	}

	w = atoi(argv[1]);
	h = atoi(argv[2]);
	if (w <= 0 || h <= 0) {
		fprintf(stderr, "invalid size %d x %d\n", w, h);
		return -1;
	}

	g_dst_w = w;
	g_dst_h = h;
	printf("decode output size set to %d x %d\n", g_dst_w, g_dst_h);
	return 0;
}

CONSOLE_CMD(pic_bgra_dec, NULL, pic_bgra_dec_shell_enter, CONSOLE_CMD_MODE_SELF,
	    "pic_bgra_dec test shell")
CONSOLE_CMD(play, "pic_bgra_dec", pic_bgra_dec_play_cmd, CONSOLE_CMD_MODE_SELF,
	    "play <file>: decode and show one image")
CONSOLE_CMD(scan, "pic_bgra_dec", pic_bgra_dec_scan_cmd, CONSOLE_CMD_MODE_SELF,
	    "scan <dir>: recursively scan and loop-play images")
CONSOLE_CMD(pause, "pic_bgra_dec", pic_bgra_dec_pause_cmd, CONSOLE_CMD_MODE_SELF,
	    "pause auto playback")
CONSOLE_CMD(resume, "pic_bgra_dec", pic_bgra_dec_resume_cmd, CONSOLE_CMD_MODE_SELF,
	    "resume auto playback")
CONSOLE_CMD(stop, "pic_bgra_dec", pic_bgra_dec_stop_cmd, CONSOLE_CMD_MODE_SELF,
	    "stop playback thread")
CONSOLE_CMD(prev, "pic_bgra_dec", pic_bgra_dec_prev_cmd, CONSOLE_CMD_MODE_SELF,
	    "previous image in playlist")
CONSOLE_CMD(next, "pic_bgra_dec", pic_bgra_dec_next_cmd, CONSOLE_CMD_MODE_SELF,
	    "next image in playlist")
CONSOLE_CMD(size, "pic_bgra_dec", pic_bgra_dec_size_cmd, CONSOLE_CMD_MODE_SELF,
	    "size <w> <h>: set decode output size")
