/*------------------------------------------------------------------------------
--                                                                            --
--       This software is confidential and proprietary and may be used        --
--        only as expressly authorized by a licensing agreement from          --
--                                                                            --
--                            Hantro Products Oy.                             --
--                                                                            --
--                   (C) COPYRIGHT 2006 HANTRO PRODUCTS OY                    --
--                            ALL RIGHTS RESERVED                             --
--                                                                            --
--                 The entire notice above must be reproduced                 --
--                  on all copies and should not be removed.                  --
--                                                                            --
--------------------------------------------------------------------------------
--
--  Abstract : H264 Encoder testbench for linux
--
------------------------------------------------------------------------------*/

/*------------------------------------------------------------------------------
    1. Include headers
------------------------------------------------------------------------------*/

/* For command line structure */
#include "JPEGTestBench.h"

/* For SW/HW shared memory allocation */

/* For accessing the EWL instance inside the encoder */

/* For compiler flags, test data, debug and tracing */

/* For Hantro H.264 encoder */

/* For printing and file IO */
#include <stdio.h>

/* For dynamic memory allocation */
#include <stdlib.h>

/* For memset, strcpy and strlen */
#include <string.h>

/* For sleep */

#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/vfs.h>
#include <stdio.h>
#include <kernel/io.h>
#include <getopt.h>
#include <malloc.h>
#include <sys/mman.h>
#include <kernel/lib/console.h>
#include <kernel/completion.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <errno.h>

#include <hcuapi/videnc.h>
/*------------------------------------------------------------------------------
    2. External compiler flags
--------------------------------------------------------------------------------

NO_OUTPUT_WRITE: Output stream is not written to file. This should be used
                 when running performance simulations.
NO_INPUT_READ:   Input frames are not read from file. This should be used
                 when running performance simulations.
PSNR:            Enable PSNR calculation with --psnr option, only works with
                 system model

--------------------------------------------------------------------------------
    3. Module defines
------------------------------------------------------------------------------*/

/* Global variables */

#define MAX_PATH_LEN 256
static char input[MAX_PATH_LEN] = "input.yuv";
static char input1[MAX_PATH_LEN] = "input.yuv";
static char output[MAX_PATH_LEN] = "/media/sda1/enc.jpg";
static char ref_output[MAX_PATH_LEN] = { 0 };
static FILE *yuvFile = NULL;
static FILE *yuvFile1 = NULL;
static pthread_t jpeg_enc_thread_id = 0;
static int jpeg_enc_thread_stop = 0;
static int g_write_size = 0;
static int jpeg_enc_fd = -1;
static jpeg_enc_param_t jpeg_enc_param = { 0 };

/* SW/HW shared memories for input/output buffers */
typedef struct EWLLinearMem {
    uint32_t *virtualAddress;
    uint32_t busAddress;
    uint32_t size;
} EWLLinearMem_t;
static EWLLinearMem_t pictureMem_Y = { 0 };
static EWLLinearMem_t pictureMem_U= { 0 };
static EWLLinearMem_t pictureMem_V= { 0 };
static EWLLinearMem_t outbufMem;
static EWLLinearMem_t storeMem = { 0 };

/*------------------------------------------------------------------------------
    4. Local function prototypes
------------------------------------------------------------------------------*/
static int jpeg_alloc_memory(jpeg_enc_param_t *jpeg_enc_param);
static void jpeg_free_memory(void);
static int jpeg_open_encoder(jpeg_enc_param_t *jpeg_enc_param, int jpeg_enc_fd);
static int jpeg_encod_frame(jpeg_enc_param_t *jpeg_enc_param, int jpeg_enc_fd);
static void jpeg_close_encoder(int jpeg_enc_fd);
static int ReadPic(jpeg_enc_param_t *jpeg_enc_param);
static int jpeg_enc_get_param(int argc, char **argv, jpeg_enc_param_t *ep);
static int jpeg_enc_get_param_with_ref(int argc, char **argv, jpeg_enc_param_t *ep, char *ref_path, size_t ref_path_cap);
static int jpeg_compare_files(const char *golden_path, const char *test_path);
static const char *jpeg_dirname(const char *path, char *dir_out, size_t dir_out_cap);


static void WriteStrm(FILE *fout, void *strmbuf, uint32_t size)
{
    printf("size = 0x%lx\n",size);
    if (fout != NULL) {       
        fwrite(strmbuf, 1, size, fout);
    } 
}
static const char *jpeg_dirname(const char *path, char *dir_out, size_t dir_out_cap)
{
    size_t i;
    size_t last_sep = (size_t)-1;
    size_t path_len;
    if (!path || !dir_out || dir_out_cap == 0) {
        return NULL;
    }
    path_len = strlen(path);
    for (i = 0; i < path_len; i++) {
        if (path[i] == '/' || path[i] == '\\') {
            last_sep = i;
        }
    }
    if (last_sep == (size_t)-1) {
        dir_out[0] = 0;
        return dir_out;
    }
    if (last_sep + 1 >= dir_out_cap) {
        dir_out[0] = 0;
        return dir_out;
    }
    memcpy(dir_out, path, last_sep + 1);
    dir_out[last_sep + 1] = 0;
    return dir_out;
}
static int jpeg_compare_files(const char *golden_path, const char *test_path)
{
    FILE *fg = NULL;
    FILE *ft = NULL;
    uint8_t bg[4096];
    uint8_t bt[4096];
    size_t off = 0;
    int result = -1;
    if (!golden_path || !test_path) {
        printf("compare: invalid path\n");
        return -1;
    }
    fg = fopen(golden_path, "rb");
    if (!fg) {
        printf("compare: open golden failed: %s (errno=%d)\n", golden_path, errno);
        return -1;
    }
    ft = fopen(test_path, "rb");
    if (!ft) {
        printf("compare: open test failed: %s (errno=%d)\n", test_path, errno);
        fclose(fg);
        return -1;
    }
    while (1) {
        size_t rg = fread(bg, 1, sizeof(bg), fg);
        size_t rt = fread(bt, 1, sizeof(bt), ft);
        if (rg != rt) {
            printf("compare: size differs at offset %lu (golden read=%lu, test read=%lu)\n",
                   (unsigned long)off, (unsigned long)rg, (unsigned long)rt);
            result = -1;
            break;
        }
        if (rg == 0) {
            result = 0; /* both EOF */
            break;
        }
        if (memcmp(bg, bt, rg) != 0) {
            size_t i;
            for (i = 0; i < rg; i++) {
                if (bg[i] != bt[i]) {
                    printf("compare: first diff at offset %lu (golden=0x%02x, test=0x%02x)\n",
                           (unsigned long)(off + i), (unsigned int)bg[i], (unsigned int)bt[i]);
                    break;
                }
            }
            result = -1;
            break;
        }
        off += rg;
    }
    fclose(ft);
    fclose(fg);
    return result;
}

static void jpeg_store_stream(int len)
{
    uint8_t *p_data = (uint8_t *)storeMem.virtualAddress;
    //vPortCacheInvalidate(outbufMem.virtualAddress, len);
    p_data+=g_write_size;
    memcpy(p_data, outbufMem.virtualAddress, len);
    g_write_size+= len;
}

/*------------------------------------------------------------------------------

    jpeg_encod_frame

    Do the encoding.

    Params:
        argc    - number of arguments to the application
        argv    - argument list as provided to the application
        encoder - encoder instance
        jpeg_enc_param     - processed comand line options

    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int jpeg_encod_frame(jpeg_enc_param_t *jpeg_enc_param, int jpeg_enc_fd)
{
    int ret;
    int intraPeriodCnt = 0, codedFrameCnt = 0, next = 0, src_img_size=0;
    uint32_t frameCnt = 0;
    uint32_t streamSize = 0;
    uint32_t bitrate = 0;

    int i;
    FILE *fout = NULL;
    FILE *fmv = NULL;
    uint8_t *pUserData;
    struct videnc_buf_info enc_buf_info = { 0 };
    uint32_t w = (jpeg_enc_param->width + 15) & (~0x0f);
	
	 fout = fopen(output, "wb");
	 if(fout == NULL) {
		printf("Unable to open out file :%s\n", output);
	}

    /* Source Image Size */
    if (jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_420) {
        src_img_size = jpeg_enc_param->width * jpeg_enc_param->height +
            2 * (((jpeg_enc_param->width + 1) >> 1) *
                 ((jpeg_enc_param->height + 1) >> 1));
    } else if ((jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_422)) {
        /* 422 YUV or 16-bit RGB */
        src_img_size = jpeg_enc_param->width * jpeg_enc_param->height * 2;
    }

    printf("Reading input from file <%s>, frame size %d bytes.\n",
           input, src_img_size);

    /* Setup encoder input */

    /* First frame is always intra with time increment = 0 */

    /* Main encoding loop */
nextinput:
    while (jpeg_enc_thread_stop == 0) {
        /* Read next frame */
        if (ReadPic(jpeg_enc_param) != 0) {
            //printf("read fail\n");
            break;
        }

        enc_buf_info.input_buf_y_addr = pictureMem_Y.virtualAddress;
        enc_buf_info.input_buf_u_addr = pictureMem_U.virtualAddress;
        if (jpeg_enc_param->mapping_mode == JPEG_ENC_SRC_TILE_YUV_PLANNER) {
            enc_buf_info.input_buf_v_addr = pictureMem_V.virtualAddress;
        } else {
            enc_buf_info.input_buf_v_addr = pictureMem_U.virtualAddress;
        }

        enc_buf_info.output_buf_addr = outbufMem.virtualAddress;
        enc_buf_info.output_buf_size = outbufMem.size;
        enc_buf_info.output_stream_len = 0;

        ret = ioctl(jpeg_enc_fd, VIDENC_ENC_FRAME, &enc_buf_info);
        jpeg_store_stream(enc_buf_info.output_stream_len);
		WriteStrm(fout,outbufMem.virtualAddress,enc_buf_info.output_stream_len);
        frameCnt++;
        next++;
    }
    /* Free all resources */
    if (fout != NULL) {
		fsync((int)fout);
		fclose(fout);
	}

    if (fmv != NULL)
        fclose(fmv);

    if (yuvFile != NULL)
        fclose(yuvFile);

    if (yuvFile1 != NULL) {
        fclose(yuvFile1);
    }

    return 0;
}
/*------------------------------------------------------------------------------

    jpeg_alloc_memory

    Allocation of the physical memories used by both SW and HW:
    the input pictures and the output stream buffer.

    NOTE! The implementation uses the EWL instance from the encoder
          for OS independence. This is not recommended in final environment
          because the encoder will release the EWL instance in case of error.
          Instead, the memories should be allocated from the OS the same way
          as inside EWLMallocLinear().

------------------------------------------------------------------------------*/
int jpeg_alloc_memory(jpeg_enc_param_t *jpeg_enc_param)
{
    int ret;
    uint32_t pictureSize;
    uint32_t outbufSize;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pitch = 0;
    uint32_t w = 0;
    uint32_t h = 0;
    uint32_t h_c = 0;
    struct videnc_req_buf_info enc_output_buf_info = { 0 };

    width = jpeg_enc_param->width;
    height = jpeg_enc_param->height;
    pitch = jpeg_enc_param->pitch;
    if (pitch == 0) {
        pitch = width;
    }
    if (jpeg_enc_param->mapping_mode == JPEG_ENC_SRC_TILE_YUV_PLANNER) {
        w = (pitch + 15) & (~0x0f);
        if (jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_420) {
            pictureMem_Y.size = w * height;
            pictureMem_U.size = (((w + 1) >> 1) * ((height + 1) >> 1));
            pictureMem_V.size = (((w + 1) >> 1) * ((height + 1) >> 1));
        } else {
            pictureMem_Y.size = w * height;
            pictureMem_U.size = w * ((height + 1) >> 1);
            pictureMem_V.size = w * ((height + 1) >> 1);
        }
    } else if (jpeg_enc_param->mapping_mode == JPEG_ENC_SRC_TILE_32X16) {
        if (jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_420) {
            w = (width + 31) & (~0x1f);
            h = (height + 15) & (~0xf);
            h_c = (((h + 1) >> 1) + 15) & (~0xf);
            pictureMem_Y.size = w * h;
            pictureMem_U.size = w * h_c;
            pictureMem_V.size = 0;
        } else if (jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_422) {
            w = (width + 31) & (~0x1f);
            h = (height + 15) & (~0xf);
            pictureMem_Y.size = w * h;
            pictureMem_U.size = w * h;
            pictureMem_V.size = 0;
        }
    } else if (jpeg_enc_param->mapping_mode == JPEG_ENC_SRC_TILE_16X32) {
        if (jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_420) {
            w = (width + 15) & (~0xf);
            h = (height + 31) & (~0x1f);
            h_c = (((h + 1) >> 1) + 31) & (~0x1f);
            pictureMem_Y.size = w * h;
            pictureMem_U.size = w * h_c;
            pictureMem_V.size = 0;
        } else if (jpeg_enc_param->src_format == JPEG_ENC_SRC_FMT_422) {
            w = (width + 15) & (~0xf);
            h = (height + 31) & (~0x1f);
            pictureMem_Y.size = w * h;
            pictureMem_U.size = w * h;
            pictureMem_V.size = 0;
        }
    }

    printf("Input %dx%d\n", jpeg_enc_param->width, jpeg_enc_param->height);

    if (pictureMem_Y.size != 0) {
        pictureMem_Y.virtualAddress = malloc(pictureMem_Y.size);
    }
    if (pictureMem_U.size != 0) {
        pictureMem_U.virtualAddress = malloc(pictureMem_U.size);
    }
    if (pictureMem_V.size != 0) {
        pictureMem_V.virtualAddress = malloc(pictureMem_V.size);
    }

    if (jpeg_enc_param->mapping_mode == JPEG_ENC_SRC_TILE_YUV_PLANNER) {
        if (pictureMem_Y.virtualAddress == NULL ||
            pictureMem_U.virtualAddress == NULL ||
            pictureMem_V.virtualAddress == NULL) {
            return -1;
        }
    } else {
        if (pictureMem_Y.virtualAddress == NULL ||
            pictureMem_U.virtualAddress == NULL) {
            return -1;
        }
    }

    outbufSize = 0x100000;
    enc_output_buf_info.buf_cnt = 1;
    enc_output_buf_info.buf_size = outbufSize;

    ioctl(jpeg_enc_fd, VIDENC_REQ_OUT_BUF, &enc_output_buf_info);
    outbufMem.virtualAddress = enc_output_buf_info.buf_addr[0];
    outbufMem.size = outbufSize;

    storeMem.size =0xa00000;
    storeMem.virtualAddress =malloc(storeMem.size);

    printf("Input buffer Y size:          %ld bytes\n", pictureMem_Y.size);
    printf("Input buffer Y address:  0x%08lx\n", (uint32_t)pictureMem_Y.virtualAddress);

    printf("Input buffer U size:          %ld bytes\n", pictureMem_U.size);
    printf("Input buffer U address:  0x%08lx\n", (uint32_t)pictureMem_U.virtualAddress);

    printf("Input buffer V size:          %ld bytes\n", pictureMem_V.size);
    printf("Input buffer V address:  0x%08lx\n", (uint32_t)pictureMem_V.virtualAddress);

    printf("Output buffer size:         %ld bytes\n", outbufSize);
    printf("Output buffer user address: 0x%08lx\n", (uint32_t)outbufMem.virtualAddress);

    printf("store  buffer size:         %ld bytes\n", outbufSize);
    printf("store  buffer user address: 0x%08lx\n", (uint32_t)storeMem.virtualAddress);

    return 0;
}

/*------------------------------------------------------------------------------

    jpeg_free_memory

    Release all resources allcoated byt jpeg_alloc_memory()

------------------------------------------------------------------------------*/
void jpeg_free_memory(void)
{
    if (pictureMem_Y.virtualAddress != NULL) {
        free(pictureMem_Y.virtualAddress);
        pictureMem_Y.virtualAddress = NULL;
    }

    if (pictureMem_U.virtualAddress != NULL) {
        free(pictureMem_U.virtualAddress);
        pictureMem_U.virtualAddress = NULL;
    }

    if (pictureMem_Y.virtualAddress != NULL) {
        free(pictureMem_Y.virtualAddress);
        pictureMem_Y.virtualAddress = NULL;
    }

    if (outbufMem.virtualAddress != NULL) {
        free(outbufMem.virtualAddress);
        outbufMem.virtualAddress = NULL;
    }
}

/*------------------------------------------------------------------------------

    jpeg_open_encoder
        Create and configure an encoder instance.

    Params:
        jpeg_enc_param     - processed comand line options
        pEnc    - place where to save the new encoder instance
    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int jpeg_open_encoder(jpeg_enc_param_t *jpeg_enc_param, int jpeg_enc_fd)
{
    int ret = 0;

    ret = ioctl(jpeg_enc_fd, VIDENC_START, jpeg_enc_param);
    return ret;
}

/*------------------------------------------------------------------------------

    jpeg_close_encoder
       Release an encoder insatnce.

   Params:
        encoder - the instance to be released
------------------------------------------------------------------------------*/
static void jpeg_close_encoder(int jpeg_enc_fd)
{
    int ret = 0;

    ret = ioctl(jpeg_enc_fd, VIDENC_STOP, 0);
    close(jpeg_enc_fd);
}

/*------------------------------------------------------------------------------
------------------------------------------------------------------------------*/
int jpeg_parse_delim(char *optArg, char delim)
{
    int i;

    for (i = 0; i < (int)strlen(optArg); i++)
        if (optArg[i] == delim) {
            optArg[i] = 0;
            return i;
        }

    return -1;
}
/*------------------------------------------------------------------------------

    jpeg_enc_get_param
        Process the testbench calling arguments.

    Params:
        argc    - number of arguments to the application
        argv    - argument list as provided to the application
        jpeg_enc_param     - processed comand line options
    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int jpeg_enc_get_param(int argc, char **argv, jpeg_enc_param_t *jpeg_enc_param)
{
    int ret, i;
    char *optArg;
    int status = 0;
    int bpsAdjustCount = 0;
    int opt;
    opterr = 0;
    optind = 0;

    memset(jpeg_enc_param, 0, sizeof(jpeg_enc_param_t));

    while ((opt = getopt(argc, argv, "i:w:h:l:m:j:p:q:")) != EOF) {
        switch (opt) {
            case 'i':
                strcpy(input, optarg);
                break;
            case 'j':
                strcpy(input1, optarg);
                break;
            case 'w':
                jpeg_enc_param->width = atoi(optarg);
                break;
            case 'h':
                jpeg_enc_param->height = atoi(optarg);
                break;
            case 'l':
                jpeg_enc_param->src_format = atoi(optarg);
                break;
            case 'm':
                jpeg_enc_param->mapping_mode = atoi(optarg);
                break;
            case 'p':
                jpeg_enc_param->pitch =atoi(optarg);
				break;
			case 'q':
				jpeg_enc_param->quant_type =atoi(optarg);
				break;
            default:
                break;
        }
    }
	if(jpeg_enc_param->pitch == 0){
		jpeg_enc_param->pitch = jpeg_enc_param->width;
	}
    printf("src_format = %d mapping_mode=%d pitch = %d\n",
           jpeg_enc_param->src_format,
           jpeg_enc_param->mapping_mode,
           jpeg_enc_param->pitch);
    return status;
}

static int jpeg_enc_get_param_with_ref(int argc, char **argv, jpeg_enc_param_t *jpeg_enc_param, char *ref_path, size_t ref_path_cap)
{
    int status = 0;
    int opt;
    char in_dir[MAX_PATH_LEN];
    opterr = 0;
    optind = 0;
    if (ref_path && ref_path_cap) {
        ref_path[0] = 0;
    }
    memset(jpeg_enc_param, 0, sizeof(jpeg_enc_param_t));
    while ((opt = getopt(argc, argv, "i:w:h:l:m:j:p:q:r:")) != EOF) {
        switch (opt) {
            case 'i':
                strcpy(input, optarg);
                break;
            case 'j':
                strcpy(input1, optarg);
                break;
            case 'w':
                jpeg_enc_param->width = atoi(optarg);
                break;
            case 'h':
                jpeg_enc_param->height = atoi(optarg);
                break;
            case 'l':
                jpeg_enc_param->src_format = atoi(optarg);
                break;
            case 'm':
                jpeg_enc_param->mapping_mode = atoi(optarg);
                break;
            case 'p':
                jpeg_enc_param->pitch = atoi(optarg);
                break;
            case 'q':
                jpeg_enc_param->quant_type = atoi(optarg);
                break;
            case 'r':
                if (ref_path && ref_path_cap) {
                    strncpy(ref_path, optarg, ref_path_cap - 1);
                    ref_path[ref_path_cap - 1] = 0;
                }
                break;
            default:
                break;
        }
    }
    if (jpeg_enc_param->pitch == 0) {
        jpeg_enc_param->pitch = jpeg_enc_param->width;
    }
    jpeg_dirname(input, in_dir, sizeof(in_dir));
    if (jpeg_enc_param->width && jpeg_enc_param->height) {
        snprintf(output, sizeof(output), "%s%dx%d_enc_test.jpg", in_dir, jpeg_enc_param->width, jpeg_enc_param->height);
        if (ref_path && ref_path[0] == 0) {
            snprintf(ref_path, ref_path_cap, "%s%dx%d_enc.jpg", in_dir, jpeg_enc_param->width, jpeg_enc_param->height);
        }
    }
    printf("src_format = %d mapping_mode=%d pitch = %d\n",
           jpeg_enc_param->src_format,
           jpeg_enc_param->mapping_mode,
           jpeg_enc_param->pitch);
    printf("output=%s\n", output);
    if (ref_path && ref_path[0]) {
        printf("golden=%s\n", ref_path);
    }
    return status;
}
/*------------------------------------------------------------------------------

    ReadPic

    Read raw YUV 4:2:0 or 4:2:2 image data from file

    Params:
        image   - buffer where the image will be saved
        size    - amount of image data to be read
        nro     - picture number to be read
        name    - name of the file to read
        width   - image width in pixels
        height  - image height in pixels
        format  - image format (YUV 420/422/RGB16/RGB32)

    Returns:
        0 - for success
        non-zero error code
------------------------------------------------------------------------------*/
static int ReadPic(jpeg_enc_param_t *jpeg_enc_param)
{
    int ret = 0;
    FILE *readFile = NULL;

    if (jpeg_enc_param->mapping_mode == JPEG_ENC_SRC_TILE_YUV_PLANNER) {
        ret = fread(pictureMem_Y.virtualAddress, 1, pictureMem_Y.size, yuvFile);
        if (ret <= 0) {
            printf("file end\n");
            return -1;
        }
        ret = fread(pictureMem_U.virtualAddress, 1, pictureMem_U.size, yuvFile);
        if (ret <= 0) {
            printf("file end\n");
        }
        ret = fread(pictureMem_V.virtualAddress, 1, pictureMem_V.size, yuvFile);
        if (ret <= 0) {
            printf("file end\n");
        }
    } else {
        ret = fread(pictureMem_Y.virtualAddress, 1, pictureMem_Y.size, yuvFile);
        if (ret <= 0) {
            printf("file end\n");
            return -1;
        }
        ret = fread(pictureMem_U.virtualAddress, 1, pictureMem_U.size, yuvFile1);
        if (ret <= 0) {
            printf("file end\n");
        }
    }

end:
    return 0;
}

/*------------------------------------------------------------------------------

    NextPic

    Function calculates next input picture depending input and output frame
    rates.

    Input   inputRateNumer  (input.yuv) frame rate numerator.
            inputRateDenom  (input.yuv) frame rate denominator
            outputRateNumer (stream.mpeg4) frame rate numerator.
            outputRateDenom (stream.mpeg4) frame rate denominator.
            frameCnt        Frame counter.
            firstPic        The first picture of input.yuv sequence.

    Return  next    The next picture of input.yuv sequence.

------------------------------------------------------------------------------*/
static int NextPic(int inputRateNumer, int inputRateDenom, int outputRateNumer,
                   int outputRateDenom, int frameCnt, int firstPic)
{
    uint32_t sift;
    uint32_t skip;
    uint32_t numer;
    uint32_t denom;
    uint32_t next;

    numer = (uint32_t)inputRateNumer * (uint32_t)outputRateDenom;
    denom = (uint32_t)inputRateDenom * (uint32_t)outputRateNumer;

    if (numer >= denom) {
        sift = 9;
        do {
            sift--;
        } while (((numer << sift) >> sift) != numer);
    } else {
        sift = 17;
        do {
            sift--;
        } while (((numer << sift) >> sift) != numer);
    }
    skip = (numer << sift) / denom;
    next = (((uint32_t)frameCnt * skip) >> sift) + (uint32_t)firstPic;

    return (int)next;
}

static int jpeg_enc_thread(void)
{
    int ret;

    /* Encoder initialization */
    if (jpeg_open_encoder(&jpeg_enc_param, jpeg_enc_fd) != 0) {
        return -1;
    }

    /* Allocate input and output buffers */
    if (jpeg_alloc_memory(&jpeg_enc_param) != 0) {
        printf("Failed to allocate the external resources!\n");
        jpeg_free_memory();
        jpeg_close_encoder(jpeg_enc_fd);
        jpeg_enc_fd = -1;
        return 1;
    }

    ret = jpeg_encod_frame(&jpeg_enc_param, jpeg_enc_fd);
    printf("g_write_size = 0x%x\n", g_write_size);

    jpeg_free_memory();

    jpeg_close_encoder(jpeg_enc_fd);
    jpeg_enc_fd = -1;
    return ret;
}

void jpeg_enc_thread_creat(void)
{
    jpeg_enc_thread_stop = 0;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x1000);
    pthread_create(&jpeg_enc_thread_id, &attr, jpeg_enc_thread, NULL);
    pthread_attr_destroy(&attr);
}

static int jpeg_enc_enter(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return 0;
}

static int jpeg_enc_open_file(void)
{
    /* Check that input file exists */
    yuvFile = fopen(input, "rb");
    printf("open %s 0x%p\n", input, yuvFile);
    if (yuvFile == NULL) {
        printf("Unable to open input file: %s\n", input);
        return -1;
    }

    if (jpeg_enc_param.mapping_mode != JPEG_ENC_SRC_TILE_YUV_PLANNER) {
        yuvFile1 = fopen(input1, "rb");
        printf("open %s 0x%p\n", input, yuvFile1);
        if (yuvFile1 == NULL) {
            printf("Unable to open input file: %s\n", input1);
            return -1;
        }
    }

    return 0;
}

static int jpeg_enc_test(int argc, char *argv[])
{
    jpeg_enc_fd = open("/dev/jpeg_enc", O_RDWR);
    if (jpeg_enc_fd < 0) {
        printf("NO JPEG ENC DEV\n");
        return -1;
    }

    /* Parse command line parameters */
    if (jpeg_enc_get_param(argc, argv, &jpeg_enc_param) != 0) {
        printf("Input parameter error\n");
        return -1;
    }

    if (jpeg_enc_open_file() < 0) {
        return -1;
    }

    jpeg_enc_thread_creat();
    return 0;
}

static int jpeg_enc_test_compare(int argc, char *argv[])
{
    int ret;
    int cmp_ret;
    (void)argc;
    (void)argv;
    jpeg_enc_thread_stop = 0;
    g_write_size = 0;
    jpeg_enc_fd = open("/dev/jpeg_enc", O_RDWR);
    if (jpeg_enc_fd < 0) {
        printf("NO JPEG ENC DEV\n");
        return -1;
    }
    strcpy(input, "/media/sda1/jpeg_enc/dis_y.bin");
    strcpy(input1, "/media/sda1/jpeg_enc/dis_c.bin");
    memset(&jpeg_enc_param, 0, sizeof(jpeg_enc_param));
    jpeg_enc_param.width = 1920;
    jpeg_enc_param.height = 1080;
    jpeg_enc_param.src_format = 0;   /* -l 0 */
    jpeg_enc_param.mapping_mode = 1; /* -m 1 */
    jpeg_enc_param.pitch = jpeg_enc_param.width;
    jpeg_enc_param.quant_type = 0;
    strcpy(ref_output, "/media/sda1/jpeg_enc/1920x1080_enc.jpg");
    strcpy(output, "/media/sda1/jpeg_enc/1920x1080_enc_test.jpg");
    printf("JPEG sorting test (fixed):\n");
    printf("  inputY : %s\n", input);
    printf("  inputC : %s\n", input1);
    printf("  size   : %dx%d\n", jpeg_enc_param.width, jpeg_enc_param.height);
    printf("  l/m    : %d/%d\n", jpeg_enc_param.src_format, jpeg_enc_param.mapping_mode);
    printf("  golden : %s\n", ref_output);
    printf("  output : %s\n", output);
    if (jpeg_enc_open_file() < 0) {
        close(jpeg_enc_fd);
        jpeg_enc_fd = -1;
        return -1;
    }
    ret = jpeg_enc_thread();
    if (ret != 0) {
        printf("encode failed ret=%d\n", ret);
        return -1;
    }
    if (ref_output[0] == 0) {
        printf("compare: golden file not set\n");
        return -1;
    }
    cmp_ret = jpeg_compare_files(ref_output, output);
    if (cmp_ret == 0) {
        printf("JPEG ENCODER SORTING TEST: PASS\n");
        return 0;
    }
    printf("JPEG ENCODER SORTING TEST: FAIL\n");
    return -1;
}
static int jpeg_enc_stop(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    jpeg_enc_thread_stop = 1;
    return 0;
}

CONSOLE_CMD(JPEGENC, NULL, jpeg_enc_enter, CONSOLE_CMD_MODE_SELF, "enter h264 enc test")
CONSOLE_CMD(start, "JPEGENC", jpeg_enc_test, CONSOLE_CMD_MODE_SELF, "start")
CONSOLE_CMD(start_cmp, "JPEGENC", jpeg_enc_test_compare, CONSOLE_CMD_MODE_SELF, "encode and compare with golden jpg")
CONSOLE_CMD(stop, "JPEGENC", jpeg_enc_stop, CONSOLE_CMD_MODE_SELF, "stop")