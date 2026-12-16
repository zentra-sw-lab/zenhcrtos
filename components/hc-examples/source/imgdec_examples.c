#include <fcntl.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/imgdec.h>
#include <hcuapi/vidsink.h>
#include <hudi/hudi_mmz.h>
#include <kernel/lib/console.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <glist.h>
#include <dirent.h>

#define ALREADY_COMPLETE 1
#define NORMAL_DEC 0

static int img_check_slice_dec_status(void *mmz_hdl, struct imgdec_que *iq, void **pvfb)
{
	int ret = 0;
	void *vfb = NULL;
	struct mmz_vfb_info info = { 0 };
	ret = hudi_mmz_vbq_deque_nonblocking(mmz_hdl, iq->output_que, (hudi_mmz_vfb_t **)&vfb);

	if (ret == 0) {
		hudi_mmz_vfb_info(mmz_hdl, vfb, &info);
		if (info.flags == (uint32_t)IMGDEC_OB_FAIL) {
			printf("dec fail status:%lu\n", (unsigned long)info.flags);
			hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
			return -1;
		}

		*pvfb = vfb;
		return ALREADY_COMPLETE;
	}

	return NORMAL_DEC;
}

static int img_enter(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	return 0;
}

static int img_start(int argc, char *argv[])
{
	if (argc < 2) {
		printf("img_start <filepath> [scale factor] [rotate mode] [mirror "
		       "enable]\n"
		       "img_start /media/sda1/img_dev/jpg/86.jpg 8 0 0\n");
		return -1;
	}

	struct imgdec_config img_cfg = { 0 };
	struct imgdec_que img_bq = { 0 };
	struct imgdec_fmt img_fmt = { 0 };
	int ret = -1;
	int dec_fd = -1;
	char *uri = argv[1];
	void *mmz_hdl = NULL;
	void *vfb = NULL;
	void *pkt_buf = NULL;
	int buf_length = 0;
	int sink_fd = -1;
	int fd = -1;
	struct vidsink_dque_info_t vdq_info = { 0 };
	struct mmz_vfb_info vfb_info = { 0 };
	void * out_buf_vfb = NULL;
	off_t file_size = 0;
	ssize_t bytes_written = 0;
	int status_ret = 0;
	ssize_t bytes_read = 0;
	hudi_mmz_vbq_t *queue = NULL;

	if (argc >= 3) {
		img_fmt.desired_scale_factor = atoi(argv[2]);
	}

	if (argc >= 4) {
		img_fmt.rotate_mode = atoi(argv[3]);
	}

	if (argc >= 5) {
		img_fmt.mirror_enable = atoi(argv[4]);
	}

	dec_fd = open("/dev/imgdec", O_RDWR);
	if (dec_fd < 0) {
		ret = printf("open imgdec err\n");
		goto err;
	}

	sink_fd = open("/dev/vidsink", O_RDWR);
	if (sink_fd < 0) {
		ret = printf("open vidsink err\n");
		goto err;
	}

	fd = open(uri, O_RDONLY);
	if (fd == -1) {
		perror("open failed");
		goto err;
	}

	hudi_mmz_open(&mmz_hdl);
	if (mmz_hdl == NULL) {
		goto err;
	}

	hudi_mmz_vbq_create(mmz_hdl, &queue);
	if (queue == NULL) {
		goto err;
	}

	file_size = lseek(fd, 0, SEEK_END);
	if (file_size == -1) {
		perror("lseek failed");
		close(fd);
		goto err;
	}
	lseek(fd, 0, SEEK_SET);
	printf("%s size:%d\n", uri, (int)file_size);

	img_cfg.codec_id = HC_AVCODEC_ID_MJPEG;
	ioctl(dec_fd, IMGDEC_INIT, &img_cfg);
	ioctl(dec_fd, IMGDEC_REQQUES, &img_bq);
	printf("que kaddr %p %p %p\n", img_bq.buf_que, img_bq.input_que, img_bq.output_que);

	img_fmt.desired_buf_length = 0x200000;
	if (ioctl(dec_fd, IMGDEC_SET_FMT, &img_fmt) != 0) {
		printf("set fmt fail");
		goto err;
	}

	do {
		if (vfb == NULL) {
			ret = hudi_mmz_vbq_deque(mmz_hdl, img_bq.buf_que, 1000, (hudi_mmz_vfb_t **)&vfb);
			if (ret != 0) {
				printf("get vfb fail \n");
				continue;
			}
		}

		if (bytes_written != 0 && vfb_info.flags == IMGDEC_IB_DEFAULT) {
			status_ret = img_check_slice_dec_status(mmz_hdl, &img_bq, &out_buf_vfb);
			if (status_ret == -1) {
				printf("slice dec err\n");
				break;
			} else if (status_ret == ALREADY_COMPLETE) {
				printf("slice dec warning already complete\n");
				if (out_buf_vfb) {
					hudi_mmz_vbq_enque_nonblocking(mmz_hdl, img_bq.output_que, out_buf_vfb);
					hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&out_buf_vfb);
					out_buf_vfb = NULL;
				}
				break;
			}
		}

		hudi_mmz_vfb_mmap(mmz_hdl, vfb, 0, (uint8_t **)&pkt_buf, &buf_length);
		bytes_read = read(fd, pkt_buf, buf_length);
		if (bytes_written + bytes_read < file_size) {
			printf("IMGDEC_IB_DEFAULT\n");
			vfb_info.flags = IMGDEC_IB_DEFAULT;
		} else {
			printf("IMGDEC_IB_EOS\n");
			vfb_info.flags = IMGDEC_IB_EOS;
		}

		printf("bytes_read:0x%lx\n", (unsigned long)bytes_read);
		bytes_written += bytes_read;
		hudi_mmz_vfb_set_info(mmz_hdl, vfb, &vfb_info);
		hudi_mmz_vfb_munmap(mmz_hdl, vfb, 0, pkt_buf);

		hudi_mmz_vbq_enque_nonblocking(mmz_hdl, img_bq.input_que, vfb);
		hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
		vfb = NULL;
		if (vfb_info.flags == IMGDEC_IB_EOS) {
			ret = hudi_mmz_vbq_deque(mmz_hdl, img_bq.output_que, 1000,(hudi_mmz_vfb_t **)&out_buf_vfb);
			if (ret == 0) {
				hudi_mmz_vbq_enque_nonblocking(mmz_hdl, queue, out_buf_vfb);
				hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&out_buf_vfb);
				out_buf_vfb = NULL;
				printf("dec end\n");
			}
			break;
		}
	} while (1);

	vdq_info.dis_info.dis_type = DIS_TYPE_HD;
	vdq_info.dis_info.dis_layer = DIS_LAYER_MAIN;
	vdq_info.dis_info.frame_rate = 60000;
	vdq_info.hudi_mmz_vbq = queue;

	ioctl(sink_fd, VIDSINK_DQ_INIT, &vdq_info);

	sleep(2);

	ioctl(sink_fd, VIDSINK_DQ_STOP, NULL);

	ioctl(dec_fd, IMGDEC_RLS, NULL);
err:

	if (vfb) {
		hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
	}

	if (queue == NULL) {
		hudi_mmz_vbq_delete(mmz_hdl, queue);
	}

	if (mmz_hdl) {
		hudi_mmz_close(mmz_hdl);
	}

	if (fd > 0) {
		close(fd);
	}

	if (sink_fd > 0) {
		close(sink_fd);
	}

	if (dec_fd > 0) {
		close(dec_fd);
	}
	return 0;
}

static bool ends_with_jpg(const char *str)
{
	size_t len = strlen(str);

	if (len < 4) {
		return false;
	}

	return strcmp(str + len - 4, ".jpg") == 0;
}

static int imgdec_scan_dir(char *path, glist **purl_list, uint32_t max_length)
{
	int ret = 0;
	DIR *dirp;
	struct dirent *entry;
	char item_path[512];
	char *uri;
	int uri_len;
	int len = strlen(path);
	glist *url_list = NULL;

	printf("scan %s\n", path);
	if ((dirp = opendir(path)) == NULL) {
		ret = -1;
		return ret;
	}

	while (1) {
		entry = readdir(dirp);
		if (!entry)
			break;

		if (entry->d_name[0] == '.') {
			continue;
		}

		if (entry->d_type != 4 && ends_with_jpg(entry->d_name)) {
			uri_len = len + strlen(entry->d_name) + 1;
			if (path[len - 1] != '/') {
				uri_len++;
			}

			uri = malloc(uri_len);
			if (!uri) {
				ret = 0;
				goto end;
			}
			memset(uri, 0, uri_len);
			strcpy(uri, path);
			if (uri[len - 1] != '/') {
				uri[len] = '/';
			}
			strcpy(uri + strlen(uri), entry->d_name);
			printf("add %s\n", uri);
			url_list = glist_append(url_list, (void *)uri);
			if (glist_length(url_list) >= max_length) {
				break;
			}
		}
	}

end:
	*purl_list = url_list;
	closedir(dirp);

	return ret;
}

static void free_func(void *data, void *user_data)
{
	(void)user_data;
	free(data);
}

static int img_stream(int argc, char *argv[])
{
	if (argc < 2) {
		printf("img_stream <dirpath> [scale factor] [rotate mode] [mirror "
		       "enable]\n"
		       "img_start /media/sda1/img_dev/jpg 8 0 0\n");
		return -1;
	}
	glist *url_list = NULL;
	struct imgdec_config img_cfg = { 0 };
	struct imgdec_que img_bq = { 0 };
	struct imgdec_fmt img_fmt = { 0 };
	int ret = -1;
	int dec_fd = -1;
	char *uri = argv[1];
	void *mmz_hdl = NULL;
	void *vfb = NULL;
	void *pkt_buf = NULL;
	int buf_length = 0;
	int sink_fd = -1;
	int fd = -1;
	struct vidsink_dque_info_t vdq_info = { 0 };
	struct mmz_vfb_info vfb_info = { 0 };
	int count = 70;
	void * out_buf_vfb = NULL;
	off_t file_size = 0;
	ssize_t bytes_written = 0;
	int status_ret = 0;
	ssize_t bytes_read = 0;
	hudi_mmz_vbq_t *queue = NULL;

	if (imgdec_scan_dir(uri, &url_list, 20) != 0) {
		printf("scan dir err!\n");
		goto err;
	}

	if (argc >= 3) {
		img_fmt.desired_scale_factor = atoi(argv[2]);
	}

	if (argc >= 4) {
		img_fmt.rotate_mode = atoi(argv[3]);
	}

	if (argc >= 5) {
		img_fmt.mirror_enable = atoi(argv[4]);
	}

	dec_fd = open("/dev/imgdec", O_RDWR);
	if (dec_fd < 0) {
		ret = printf("open imgdec err\n");
		goto err;
	}

	sink_fd = open("/dev/vidsink", O_RDWR);
	if (sink_fd < 0) {
		ret = printf("open vidsink err\n");
		goto err;
	}

	img_cfg.codec_id = HC_AVCODEC_ID_MJPEG;
	ioctl(dec_fd, IMGDEC_INIT, &img_cfg);
	ioctl(dec_fd, IMGDEC_REQQUES, &img_bq);
	printf("que kaddr %p %p %p\n", img_bq.buf_que, img_bq.input_que, img_bq.output_que);

	img_fmt.desired_buf_length = 0x200000;
	if (ioctl(dec_fd, IMGDEC_SET_FMT, &img_fmt) != 0) {
		printf("set fmt fail");
		goto err;
	}

	hudi_mmz_open(&mmz_hdl);
	if (mmz_hdl == NULL) {
		goto err;
	}
	
	hudi_mmz_vbq_create(mmz_hdl, &queue);
	if (queue == NULL) {
		goto err;
	}

	vdq_info.dis_info.dis_type = DIS_TYPE_HD;
	vdq_info.dis_info.dis_layer = DIS_LAYER_MAIN;
	vdq_info.dis_info.frame_rate = 30000;
	vdq_info.hudi_mmz_vbq = queue;

	ioctl(sink_fd, VIDSINK_DQ_INIT, &vdq_info);
	

	for (glist *item = url_list; item != NULL;) {
		fd = open((char *)item->data, O_RDONLY);
		if (fd == -1) {
			printf("%s open failed\n", (char *)item->data);
			goto err;
		}

		file_size = lseek(fd, 0, SEEK_END);
		if (file_size == -1) {
			perror("lseek failed");
			close(fd);
			goto err;
		}
		lseek(fd, 0, SEEK_SET);
		printf("%s size:%d\n", (char *)item->data, (int)file_size);

		bytes_written = 0;
		do {
			if (vfb == NULL) {
				ret = hudi_mmz_vbq_deque(mmz_hdl, img_bq.buf_que, 1000, (hudi_mmz_vfb_t **)&vfb);
				if (ret != 0) {
					printf("get vfb fail \n");
					continue;
				}
			}

			if (bytes_written != 0 && vfb_info.flags == IMGDEC_IB_DEFAULT) {
				status_ret = img_check_slice_dec_status(mmz_hdl, &img_bq, &out_buf_vfb);
				if (status_ret == -1) {
					printf("slice dec err\n");
					break;
				} else if (status_ret == ALREADY_COMPLETE) {
					printf("slice dec warning already complete\n");
					if (out_buf_vfb) {
						hudi_mmz_vbq_enque_nonblocking(mmz_hdl, img_bq.output_que, out_buf_vfb);
						hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&out_buf_vfb);
						out_buf_vfb = NULL;
					}
					break;
				}
			}

			hudi_mmz_vfb_mmap(mmz_hdl, vfb, 0, (uint8_t **)&pkt_buf, &buf_length);
			bytes_read = read(fd, pkt_buf, buf_length);
			if (bytes_written + bytes_read < file_size) {
				printf("IMGDEC_IB_DEFAULT\n");
				vfb_info.flags = IMGDEC_IB_DEFAULT;
			} else {
				printf("IMGDEC_IB_EOS\n");
				vfb_info.flags = IMGDEC_IB_EOS;
			}

			printf("bytes_read:0x%lx\n", (unsigned long)bytes_read);
			bytes_written += bytes_read;
			hudi_mmz_vfb_set_info(mmz_hdl, vfb, &vfb_info);
			hudi_mmz_vfb_munmap(mmz_hdl, vfb, 0, pkt_buf);

			hudi_mmz_vbq_enque_nonblocking(mmz_hdl, img_bq.input_que, vfb);
			hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
			vfb = NULL;
			if (vfb_info.flags == IMGDEC_IB_EOS) {
				ret = hudi_mmz_vbq_deque(mmz_hdl, img_bq.output_que, 1000,(hudi_mmz_vfb_t **)&out_buf_vfb);
				if (ret == 0) {
					hudi_mmz_vbq_enque_nonblocking(mmz_hdl, queue, out_buf_vfb);
					hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&out_buf_vfb);
					out_buf_vfb = NULL;
					printf("dec end\n");
				}
				break;
			}
		} while (1);
		close(fd);
		item = item->next;
	}

	sleep(2);
	ioctl(sink_fd, VIDSINK_DQ_STOP, NULL);

	ioctl(dec_fd, IMGDEC_RLS, NULL);
err:

	if (vfb) {
		hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
	}

	if (mmz_hdl) {
		hudi_mmz_close(mmz_hdl);
	}

	if (fd > 0) {
		close(fd);
	}

	if (sink_fd > 0) {
		close(sink_fd);
	}

	if (dec_fd > 0) {
		close(dec_fd);
	}

	if (url_list) {
		glist_free_full(url_list, free_func);
		url_list = NULL;
	}

	return 0;
}

CONSOLE_CMD(imgdec, NULL, img_enter, CONSOLE_CMD_MODE_SELF, "imgdec test enter")
CONSOLE_CMD(img_start, "imgdec", img_start, CONSOLE_CMD_MODE_SELF, "imgdec test")
CONSOLE_CMD(img_stream, "imgdec", img_stream, CONSOLE_CMD_MODE_SELF, "imgdec dir test")
