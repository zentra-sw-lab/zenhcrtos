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
#include "H264TestBench.h"

/* For parameter parsing */
#include "EncGetOption.h"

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

#ifdef PSNR
float log10f(float x);
float roundf(float x);
#endif

/* Global variables */

#define MAX_PATH_LEN 256
static char input[MAX_PATH_LEN] = "input.yuv";
static char output[MAX_PATH_LEN] = "stream.h264";
static char nal_sizes_file[] = "nal_sizes.txt";

static char *streamType[2] = { "BYTE_STREAM", "NAL_UNITS" };
static char *viewMode[4] = { "H264_DOUBLE_BUFFER", "H264_SINGLE_BUFFER",
                             "MVC_INTER_VIEW_PRED", "MVC_INTER_PRED" };
static pthread_t h264_enc_thread_id = 0;
static pthread_t dma_thread_id = 0;
static int h264_enc_thread_stop = 0;

static option_s option[] = {
    {"help", 'H',1},
    {"firstPic", 'a', 1},
    {"lastPic", 'b', 1},
    {"width", 'x', 1},
    {"height", 'y', 1},
    {"lumWidthSrc", 'w', 1},
    {"lumHeightSrc", 'h', 1},
    {"horOffsetSrc", 'X', 1},
    {"verOffsetSrc", 'Y', 1},
    {"outputRateNumer", 'f', 1},
    {"outputRateDenom", 'F', 1},
    {"inputRateNumer", 'j', 1},
    {"inputRateDenom", 'J', 1},
    {"inputFormat", 'l', 1},        /* Input image format */
    {"colorConversion", 'O', 1},    /* RGB to YCbCr conversion type */
    {"inputMvc", '9', 1},
    {"input", 'i', 1},              /* "input" must be after "inputFormat" */
    {"output", 'o', 1},
    {"videoRange", 'k', 1},
    {"rotation", 'r', 1},           /* Input image rotation */
    {"intraPicRate", 'I', 1},
    {"constIntraPred", 'T', 1},
    {"disableDeblocking", 'D', 1},
    {"filterOffsetA", 'W', 1},
    {"filterOffsetB", 'E', 1},

    {"trans8x8", '8', 1},           /* adaptive 4x4/8x8 transform */
    {"enableCabac", 'K', 1},
    {"cabacInitIdc", 'p', 1},
    {"mbRowPerSlice", 'V', 1},

    {"bitPerSecond", 'B', 1},
    {"picRc", 'U', 1},
    {"mbRc", 'u', 1},
    {"picSkip", 's', 1},            /* Frame skipping */
    {"gopLength", 'g', 1},          /* group of pictures length */
    {"qpMin", 'n', 1},              /* Minimum frame header qp */
    {"qpMax", 'm', 1},              /* Maximum frame header qp */
    {"qpHdr", 'q', 1},              /* Defaul qp */
    {"chromaQpOffset", 'Q', 1},     /* Chroma qp index offset */
    {"hrdConformance", 'C', 1},     /* HDR Conformance (ANNEX C) */
    {"cpbSize", 'c', 1},            /* Coded Picture Buffer Size */
    {"intraQpDelta", 'A', 1},       /* QP adjustment for intra frames */
    {"fixedIntraQp", 'G', 1},       /* Fixed QP for all intra frames */

    {"userData", 'z', 1},           /* SEI User data file */
    {"level", 'L', 1},              /* Level * 10  (ANNEX A) */
    {"byteStream", 'R', 1},         /* Byte stream format (ANNEX B) */
    {"sei", 'S', 1},                /* SEI messages */
    {"videoStab", 'Z', 1},          /* video stabilization */
    {"bpsAdjust", '1', 1},          /* Setting bitrate on the fly */
    {"mbQpAdjustment", '2', 1},     /* MAD based MB QP adjustment */

    {"burstSize", 'N', 1},
    {"burstType", 't', 1},
    {"quarterPixelMv", 'M', 1},
    {"trigger", 'P', 1},
    {"psnr", 'd', 0},

    /* Only long option can be used for all the following parameters because
     * we have no more letters to use. All shortOpt=0 will be identified by
     * long option. */
    {"cir", '0', 1},
    {"intraSliceMap1", '0', 1},
    {"intraSliceMap2", '0', 1},
    {"intraSliceMap3", '0', 1},
    {"intraArea", '0', 1},
    {"roi1Area", '0', 1},
    {"roi2Area", '0', 1},
    {"roi1DeltaQp", '0', 1},
    {"roi2DeltaQp", '0', 1},
    {"viewMode", '0', 1},

    {0, 0, 0}                       /* End of options */
};

/* SW/HW shared memories for input/output buffers */
typedef struct EWLLinearMem {
    uint32_t *virtualAddress;
    uint32_t busAddress;
    uint32_t size;
} EWLLinearMem_t;
static EWLLinearMem_t pictureMem;
static EWLLinearMem_t pictureStabMem;
static EWLLinearMem_t outbufMem;

static FILE *yuvFile = NULL;
static char *yuvFileName = NULL;
static FILE *yuvFileMvc = NULL;
static off_t file_size;
static char ref_output[MAX_PATH_LEN] = { 0 };

/* Try to read input from input.yuv, input.yuv1, input.yuv2, etc.. */

int trigger_point = -1;      /* Logic Analyzer trigger point */

/*------------------------------------------------------------------------------
    4. Local function prototypes
------------------------------------------------------------------------------*/
static int AllocRes(h264_enc_param_t *cmdl);
static void FreeRes(void);
static int OpenEncoder(h264_enc_param_t *cml, int h264_enc_fd);
static int Encode(h264_enc_param_t *cml, int h264_enc_fd);
static void CloseEncoder(int h264_enc_fd);
static int NextPic(int inputRateNumer, int inputRateDenom, int outputRateNumer,
                   int outputRateDenom, int frameCnt, int firstPic);
static int ReadPic(uint8_t *image, int size, int nro, char *name, int width,
                   int height, int format);
static int Parameter(int argc, char **argv, commandLine_s *ep);
static void Help(void);
static int h264_compare_files(const char *golden_path, const char *test_path);

static int h264_enc_fd = -1;
static h264_enc_param_t h264_enc_param = { 0 };
commandLine_s cmdl;

static void WriteStrm(FILE *fout, void *strmbuf, uint32_t size)
{
    printf("size = 0x%lx\n",size);
    if (fout != NULL) {       
        fwrite(strmbuf, 1, size, fout);
    } 
}
static int h264_compare_files(const char *golden_path, const char *test_path)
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
/*------------------------------------------------------------------------------

    Encode

    Do the encoding.

    Params:
        argc    - number of arguments to the application
        argv    - argument list as provided to the application
        encoder - encoder instance
        cml     - processed comand line options

    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int Encode(h264_enc_param_t *cml, int h264_enc_fd)
{

    int ret;
    int intraPeriodCnt = 0, codedFrameCnt = 0, next = 0, src_img_size;
    uint32_t frameCnt = 0;
    uint32_t streamSize = 0;
    uint32_t bitrate = 0;

    int i;
    FILE *fout = NULL;
    FILE *fmv = NULL;
    uint8_t *pUserData;
    struct videnc_buf_info enc_buf_info = { 0 };
    uint32_t w = (cml->lumWidthSrc + 15) & (~0x0f);
    fout = fopen(output, "wb");
    if(fout == NULL) {
        printf("Unable to open input file :%s\n", output);
    }

    /* Set the window length for bitrate moving average calculation */

    /* Source Image Size */
    if (cml->inputFormat <= 1) {
        src_img_size = cml->lumWidthSrc * cml->lumHeightSrc +
            2 * (((cml->lumWidthSrc + 1) >> 1) *
                 ((cml->lumHeightSrc + 1) >> 1));
    } else if ((cml->inputFormat <= 9)) {
        /* 422 YUV or 16-bit RGB */
        src_img_size = cml->lumWidthSrc * cml->lumHeightSrc * 2;
    } else {
        /* 32-bit RGB */
        src_img_size = cml->lumWidthSrc * cml->lumHeightSrc * 4;
    }

    printf("Reading input from file <%s>, frame size %d bytes.\n",
           input, src_img_size);

    /* Setup encoder input */

    /* First frame is always intra with time increment = 0 */

    /* Main encoding loop */
nextinput:
    while (h264_enc_thread_stop == 0) {
        /* Read next frame */
        if (ReadPic((uint8_t *)pictureMem.virtualAddress,
            src_img_size, next,
            input,
            cml->lumWidthSrc, cml->lumHeightSrc, cml->inputFormat) != 0)
            break;

        /* Stabilize the frame after current frame */

        enc_buf_info.input_buf_y_addr = pictureMem.virtualAddress;
        enc_buf_info.input_buf_u_addr = enc_buf_info.input_buf_y_addr + (w * cml->lumHeightSrc);;
        enc_buf_info.input_buf_v_addr = enc_buf_info.input_buf_u_addr + (((w + 1) >> 1) * ((cml->lumHeightSrc + 1) >> 1));;
        enc_buf_info.output_buf_addr = outbufMem.virtualAddress;
        enc_buf_info.output_buf_size = outbufMem.size;
        enc_buf_info.output_stream_len = 0;
        ret = ioctl(h264_enc_fd, VIDENC_ENC_FRAME, &enc_buf_info);
        WriteStrm(fout,enc_buf_info.output_buf_addr,enc_buf_info.output_stream_len);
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

    if (yuvFileMvc != NULL)
        fclose(yuvFileMvc);

    return 0;
}
/*------------------------------------------------------------------------------

    AllocRes

    Allocation of the physical memories used by both SW and HW:
    the input pictures and the output stream buffer.

    NOTE! The implementation uses the EWL instance from the encoder
          for OS independence. This is not recommended in final environment
          because the encoder will release the EWL instance in case of error.
          Instead, the memories should be allocated from the OS the same way
          as inside EWLMallocLinear().

------------------------------------------------------------------------------*/
int AllocRes(h264_enc_param_t *cmdl)
{
    int ret;
    uint32_t pictureSize;
    uint32_t outbufSize;

    struct videnc_req_buf_info enc_output_buf_info = { 0 };

    if (cmdl->inputFormat <= 1) {
        /* Input picture in planar YUV 4:2:0 format */
        pictureSize =
            ((cmdl->lumWidthSrc + 15) & (~15)) * cmdl->lumHeightSrc * 3 / 2;
    } else if ((cmdl->inputFormat <= 9)) {
        /* Input picture in YUYV 4:2:2 or 16-bit RGB format */
        pictureSize =
            ((cmdl->lumWidthSrc + 15) & (~15)) * cmdl->lumHeightSrc * 2;
    } else {
        /* Input picture in 32-bit RGB format */
        pictureSize =
            ((cmdl->lumWidthSrc + 15) & (~15)) * cmdl->lumHeightSrc * 4;
    }

    printf("Input %dx%d encoding at %dx%d\n", cmdl->lumWidthSrc,
           cmdl->lumHeightSrc, cmdl->width, cmdl->height);

    pictureMem.virtualAddress = malloc(pictureSize);
    pictureMem.size = pictureSize;
    if (cmdl->videoStab > 0) {
        pictureStabMem.virtualAddress = malloc(pictureSize);
    }

    outbufSize = 4 * pictureMem.size < (1024 * 1024 * 8) ?
        4 * pictureMem.size : (1024 * 1024 * 8);
    enc_output_buf_info.buf_cnt = 1;
    enc_output_buf_info.buf_size = outbufSize;
    ioctl(h264_enc_fd, VIDENC_REQ_OUT_BUF, &enc_output_buf_info);
    outbufMem.virtualAddress = enc_output_buf_info.buf_addr[0];
    outbufMem.size = outbufSize;

    printf("Input buffer size:          %ld bytes\n", pictureSize);
    printf("Input buffer user address:  0x%08lx\n", (uint32_t)pictureMem.virtualAddress);

    printf("Output buffer size:         %ld bytes\n", outbufSize);
    printf("Output buffer user address: 0x%08lx\n", (uint32_t)outbufMem.virtualAddress);

    return 0;
}

/*------------------------------------------------------------------------------

    FreeRes

    Release all resources allcoated byt AllocRes()

------------------------------------------------------------------------------*/
void FreeRes(void)
{
    if (pictureMem.virtualAddress != NULL) {
        free(pictureMem.virtualAddress);
        pictureMem.virtualAddress = NULL;
    }

    if (pictureStabMem.virtualAddress != NULL) {
        free(pictureStabMem.virtualAddress);
        pictureStabMem.virtualAddress = NULL;
    }

    if (outbufMem.virtualAddress != NULL) {
        free(outbufMem.virtualAddress);
        outbufMem.virtualAddress = NULL;
    }
}

/*------------------------------------------------------------------------------

    OpenEncoder
        Create and configure an encoder instance.

    Params:
        cml     - processed comand line options
        pEnc    - place where to save the new encoder instance
    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int OpenEncoder(h264_enc_param_t *cml, int h264_enc_fd)
{
    int ret = 0;

    ret = ioctl(h264_enc_fd, VIDENC_START, cml);
    return ret;
}

/*------------------------------------------------------------------------------

    CloseEncoder
       Release an encoder insatnce.

   Params:
        encoder - the instance to be released
------------------------------------------------------------------------------*/
static void CloseEncoder(int h264_enc_fd)
{
    int ret = 0;

    ret = ioctl(h264_enc_fd, VIDENC_STOP, 0);
    close(h264_enc_fd);
}

/*------------------------------------------------------------------------------
------------------------------------------------------------------------------*/
int ParseDelim(char *optArg, char delim)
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

    Parameter
        Process the testbench calling arguments.

    Params:
        argc    - number of arguments to the application
        argv    - argument list as provided to the application
        cml     - processed comand line options
    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int Parameter(int argc, char **argv, commandLine_s *cml)
{
    int ret, i;
    char *optArg;
    argument_s argument;
    int status = 0;
    int bpsAdjustCount = 0;

    memset(cml, 0, sizeof(commandLine_s));

    cml->width = DEFAULT;
    cml->height = DEFAULT;
    cml->outputRateNumer = DEFAULT;
    cml->outputRateDenom = DEFAULT;
    cml->qpHdr = DEFAULT;
    cml->qpMin = DEFAULT;
    cml->qpMax = DEFAULT;
    cml->picRc = DEFAULT;
    cml->mbRc = DEFAULT;
    cml->cpbSize = DEFAULT;
    cml->constIntraPred = DEFAULT;
    cml->horOffsetSrc = DEFAULT;
    cml->verOffsetSrc = DEFAULT;
    cml->videoStab = DEFAULT;
    cml->gopLength = 150;

    cml->inputRateNumer = 30;
    cml->inputRateDenom = 1;
    cml->outputRateNumer = 30;
    cml->outputRateDenom = 1;

    cml->lumWidthSrc = DEFAULT;
    cml->lumHeightSrc = DEFAULT;
    cml->rotation = 0;
    cml->inputFormat = 0;

    cml->bitPerSecond = 10000000;
    cml->intraQpDelta = DEFAULT;
    cml->fixedIntraQp = 0;

    cml->chromaQpOffset = 2;
    cml->disableDeblocking = 0;
    cml->filterOffsetA = 0;
    cml->filterOffsetB = 0;
    cml->enableCabac = DEFAULT;
    cml->cabacInitIdc = DEFAULT;
    cml->trans8x8 = 0;
    cml->burst = 16;
    cml->bursttype = 0;
    cml->quarterPixelMv = DEFAULT;
    cml->viewMode = DEFAULT;

    cml->sei = 0;
    cml->byteStream = 1;
    cml->hrdConformance = 0;
    cml->videoRange = 0;
    cml->picSkip = 0;
    cml->psnr = 0;

    argument.optCnt = 1;
    while ((ret = EncGetOption(argc, argv, option, &argument)) != -1) {
        if (ret == -2) {
            status = 1;
        }
        optArg = argument.optArg;
        switch (argument.shortOpt) {
            case 'i':
                strcpy(input, optArg);
                break;
            case 'o':
                strcpy(output, optArg);
                break;
            case 'x':
                cml->width = atoi(optArg);
                break;
            case 'y':
                cml->height = atoi(optArg);
                break;
            case 'w':
                cml->lumWidthSrc = atoi(optArg);
                break;
            case 'h':
                cml->lumHeightSrc = atoi(optArg);
                break;
            case 'X':
                cml->horOffsetSrc = atoi(optArg);
                break;
            case 'Y':
                cml->verOffsetSrc = atoi(optArg);
                break;
            case 'f':
                cml->outputRateNumer = atoi(optArg);
                break;
            case 'F':
                cml->outputRateDenom = atoi(optArg);
                break;
            case 'j':
                cml->inputRateNumer = atoi(optArg);
                break;
            case 'J':
                cml->inputRateDenom = atoi(optArg);
                break;
            case 'T':
                cml->constIntraPred = atoi(optArg);
                break;
            case 'D':
                cml->disableDeblocking = atoi(optArg);
                break;
            case 'W':
                cml->filterOffsetA = atoi(optArg);
                break;
            case 'E':
                cml->filterOffsetB = atoi(optArg);
                break;
            case '8':
                cml->trans8x8 = atoi(optArg);
                break;
            case 'K':
                cml->enableCabac = atoi(optArg);
                break;
            case 'p':
                cml->cabacInitIdc = atoi(optArg);
                break;
            case 'I':
                cml->intraPicRate = atoi(optArg);
                break;
            case 'N':
                cml->burst = atoi(optArg);
                break;
            case 't':
                cml->bursttype = atoi(optArg);
                break;
            case 'q':
                cml->qpHdr = atoi(optArg);
                break;
            case 'n':
                cml->qpMin = atoi(optArg);
                break;
            case 'm':
                cml->qpMax = atoi(optArg);
                break;
            case 'B':
                cml->bitPerSecond = atoi(optArg);
                break;
            case 'U':
                cml->picRc = atoi(optArg);
                break;
            case 'u':
                cml->mbRc = atoi(optArg);
                break;
            case 's':
                cml->picSkip = atoi(optArg);
                break;
            case 'r':
                cml->rotation = atoi(optArg);
                break;
            case 'l':
                cml->inputFormat = atoi(optArg);
                break;
            case 'O':
                cml->colorConversion = atoi(optArg);
                break;
            case 'Q':
                cml->chromaQpOffset = atoi(optArg);
                break;
            case 'V':
                cml->mbRowPerSlice = atoi(optArg);
                break;
            case 'k':
                cml->videoRange = atoi(optArg);
                break;
            case 'L':
                cml->level = atoi(optArg);
                break;
            case 'C':
                cml->hrdConformance = atoi(optArg);
                break;
            case 'c':
                cml->cpbSize = atoi(optArg);
                break;
            case 'S':
                cml->sei = atoi(optArg);
                break;
            case 'M':
                cml->quarterPixelMv = atoi(optArg);
                break;
            case 'P':
                trigger_point = atoi(optArg);
                break;
            case 'R':
                cml->byteStream = atoi(optArg);
                break;
            case 'Z':
                cml->videoStab = atoi(optArg);
                break;
            case 'g':
                cml->gopLength = atoi(optArg);
                break;
            case 'A':
                cml->intraQpDelta = atoi(optArg);
                break;
            case 'G':
                cml->fixedIntraQp = atoi(optArg);
                break;
            case '1':
                if (bpsAdjustCount == MAX_BPS_ADJUST)
                    break;
                /* Argument must be "xx:yy", replace ':' with 0 */
                if ((i = ParseDelim(optArg, ':')) == -1) break;
                /* xx is frame number */
                cml->bpsAdjustFrame[bpsAdjustCount] = atoi(optArg);
                /* yy is new target bitrate */
                cml->bpsAdjustBitrate[bpsAdjustCount] = atoi(optArg + i + 1);
                bpsAdjustCount++;
                break;
            case '2':
                cml->mbQpAdjustment = atoi(optArg);
                break;
            case 'd':
                cml->psnr = 1;
                break;
            case '0':
                /* Check long option */
                if (strcmp(argument.longOpt, "intraSliceMap1") == 0)
                    cml->intraSliceMap1 = strtoul(optArg, NULL, 16);

                if (strcmp(argument.longOpt, "intraSliceMap2") == 0)
                    cml->intraSliceMap2 = strtoul(optArg, NULL, 16);

                if (strcmp(argument.longOpt, "intraSliceMap3") == 0)
                    cml->intraSliceMap3 = strtoul(optArg, NULL, 16);

                if (strcmp(argument.longOpt, "roi1DeltaQp") == 0)
                    cml->roi1AreaEnable = cml->roi1DeltaQp = atoi(optArg);

                if (strcmp(argument.longOpt, "roi2DeltaQp") == 0)
                    cml->roi2AreaEnable = cml->roi2DeltaQp = atoi(optArg);

                if (strcmp(argument.longOpt, "viewMode") == 0)
                    cml->viewMode = atoi(optArg);

                if (strcmp(argument.longOpt, "cir") == 0) {
                    /* Argument must be "xx:yy", replace ':' with 0 */
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    /* xx is cir start */
                    cml->cirStart = atoi(optArg);
                    /* yy is cir interval */
                    cml->cirInterval = atoi(optArg + i + 1);
                }

                if (strcmp(argument.longOpt, "intraArea") == 0) {
                    /* Argument must be "xx:yy:XX:YY".
                     * xx is left coordinate, replace first ':' with 0 */
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->intraAreaLeft = atoi(optArg);
                    /* yy is top coordinate */
                    optArg += i + 1;
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->intraAreaTop = atoi(optArg);
                    /* XX is right coordinate */
                    optArg += i + 1;
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->intraAreaRight = atoi(optArg);
                    /* YY is bottom coordinate */
                    optArg += i + 1;
                    cml->intraAreaBottom = atoi(optArg);
                    cml->intraAreaEnable = 1;
                }

                if (strcmp(argument.longOpt, "roi1Area") == 0) {
                    /* Argument must be "xx:yy:XX:YY".
                     * xx is left coordinate, replace first ':' with 0 */
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->roi1AreaLeft = atoi(optArg);
                    /* yy is top coordinate */
                    optArg += i + 1;
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->roi1AreaTop = atoi(optArg);
                    /* XX is right coordinate */
                    optArg += i + 1;
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->roi1AreaRight = atoi(optArg);
                    /* YY is bottom coordinate */
                    optArg += i + 1;
                    cml->roi1AreaBottom = atoi(optArg);
                    cml->roi1AreaEnable = 1;
                }

                if (strcmp(argument.longOpt, "roi2Area") == 0) {
                    /* Argument must be "xx:yy:XX:YY".
                     * xx is left coordinate, replace first ':' with 0 */
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->roi2AreaLeft = atoi(optArg);
                    /* yy is top coordinate */
                    optArg += i + 1;
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->roi2AreaTop = atoi(optArg);
                    /* XX is right coordinate */
                    optArg += i + 1;
                    if ((i = ParseDelim(optArg, ':')) == -1) break;
                    cml->roi2AreaRight = atoi(optArg);
                    /* YY is bottom coordinate */
                    optArg += i + 1;
                    cml->roi2AreaBottom = atoi(optArg);
                    cml->roi2AreaEnable = 1;
                }

                break;
            default:
                break;
        }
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
static int ReadPic(uint8_t *image, int size, int nro, char *name, int width, int height,
                   int format)
{
    int ret = 0;
    FILE *readFile = NULL;

    if (yuvFile == NULL) {
        yuvFile = fopen(name, "rb");
        yuvFileName = name;

        if (yuvFile == NULL) {
            printf("\nUnable to open YUV file: %s\n", name);
            ret = -1;
            goto end;
        }

        fseeko(yuvFile, 0, SEEK_END);
        file_size = ftello(yuvFile);
    }

    if ((name != yuvFileName) && (yuvFileMvc == NULL)) {
        yuvFileMvc = fopen(name, "rb");

        if (yuvFileMvc == NULL) {
            printf("\nUnable to open YUV file: %s\n", name);
            ret = -1;
            goto end;
        }

        fseeko(yuvFileMvc, 0, SEEK_END);
        file_size = ftello(yuvFileMvc);
    }

    if (name == yuvFileName)
        readFile = yuvFile;
    else
        readFile = yuvFileMvc;

    /* Stop if over last frame of the file */
    if ((off_t)size * (nro + 1) > file_size) {
        printf("\nCan't read frame, EOF\n");
        ret = -1;
        goto end;
    }

    if (fseeko(readFile, (off_t)size * nro, SEEK_SET) != 0) {
        printf("\nI can't seek frame no: %i from file: %s\n",
               nro, name);
        ret = -1;
        goto end;
    }

    if ((width & 0x0f) == 0)
        fread(image, 1, size, readFile);
    else {
        int i;
        uint8_t *buf = image;
        int scan = (width + 15) & (~0x0f);

        /* Read the frame so that scan (=stride) is multiple of 16 pixels */

        if (format == 0) /* YUV 4:2:0 planar */
        {
            /* Y */
            for (i = 0; i < height; i++) {
                fread(buf, 1, width, readFile);
                buf += scan;
            }
            /* Cb */
            for (i = 0; i < (height / 2); i++) {
                fread(buf, 1, width / 2, readFile);
                buf += scan / 2;
            }
            /* Cr */
            for (i = 0; i < (height / 2); i++) {
                fread(buf, 1, width / 2, readFile);
                buf += scan / 2;
            }
        } else if (format == 1)    /* YUV 4:2:0 semiplanar */
        {
            /* Y */
            for (i = 0; i < height; i++) {
                fread(buf, 1, width, readFile);
                buf += scan;
            }
            /* CbCr */
            for (i = 0; i < (height / 2); i++) {
                fread(buf, 1, width, readFile);
                buf += scan;
            }
        } else if (format <= 9)   /* YUV 4:2:2 interleaved or 16-bit RGB */
        {
            for (i = 0; i < height; i++) {
                fread(buf, 1, width * 2, readFile);
                buf += scan * 2;
            }
        } else    /* 32-bit RGB */
        {
            for (i = 0; i < height; i++) {
                fread(buf, 1, width * 4, readFile);
                buf += scan * 4;
            }
        }
    }

end:

    return ret;
}

static void Help(void)
{
    fprintf(stdout, "Usage:  %s [options] -i inputfile\n\n", "h264_testenc");
    fprintf(stdout, "Default parameters are marked inside []. More detailed description of\n"
            "H.264 API parameters can be found from H.264 API Manual.\n\n");

    fprintf(stdout,
            " Parameters affecting which input frames are encoded:\n"
            "  -f[n] --outputRateNumer   1..1048575 Output picture rate numerator. [30]\n"
            "  -F[n] --outputRateDenom   1..1048575 Output picture rate denominator. [1]\n"
            "                               Encoded frame rate will be\n"
            "                               outputRateNumer/outputRateDenom fps\n"
            "  -j[n] --inputRateNumer    1..1048575 Input picture rate numerator. [30]\n"
            "  -J[n] --inputRateDenom    1..1048575 Input picture rate denominator. [1]\n\n");

    fprintf(stdout,
            " Parameters affecting input frame and encoded frame resolutions and cropping:\n"
            "  -w[n] --lumWidthSrc       Width of source image. [176]\n"
            "  -h[n] --lumHeightSrc      Height of source image. [144]\n");
    fprintf(stdout,
            "  -x[n] --width             Width of encoded output image. [--lumWidthSrc]\n"
            "  -y[n] --height            Height of encoded output image. [--lumHeightSrc]\n"
            "  -X[n] --horOffsetSrc      Output image horizontal cropping offset. [0]\n"
            "  -Y[n] --verOffsetSrc      Output image vertical cropping offset. [0]\n\n");

    fprintf(stdout,
            " Parameters for pre-processing frames before encoding:\n"
            "  -l[n] --inputFormat       Input YUV format. [0]\n"
            "                                0 - YUV420 planar\n"
            "                                1 - YUV420 semiplanar\n"
            "                                2 - YUYV422 interleaved\n"
            "                                3 - UYVY422 interleaved\n"
            "                                4 - RGB565 16bpp\n"
            "                                5 - BGR565 16bpp\n"
            "                                6 - RGB555 16bpp\n"
            "                                7 - BGR555 16bpp\n"
            "                                8 - RGB444 16bpp\n"
            "                                9 - BGR444 16bpp\n"
            "                                10 - RGB888 32bpp\n"
            "                                11 - BGR888 32bpp\n"
            "                                12 - RGB101010 32bpp\n"
            "                                13 - BGR101010 32bpp\n"
            "  -O[n] --colorConversion   RGB to YCbCr color conversion type. [0]\n"
            "                                0 - BT.601\n"
            "                                1 - BT.709\n"
            "                                2 - User defined, coeffs defined in testbench.\n");

    fprintf(stdout,
            "  -r[n] --rotation          Rotate input image. [0]\n"
            "                                0 - disabled\n"
            "                                1 - 90 degrees right\n"
            "                                2 - 90 degrees left\n"
            "  -Z[n] --videoStab         Enable video stabilization or scene change detection. [0]\n"
            "                                Stabilization works by adjusting cropping offset for\n"
            "                                every frame. Scene change detection encodes scene\n"
            "                                changes as intra frames, it is enabled when\n"
            "                                input resolution == encoded resolution.\n\n");

    fprintf(stdout,
            " Parameters affecting the output stream and encoding tools:\n"
            "  -L[n] --level             10..51, H264 Level. 40=Level 4.0 [40]\n"
            "                                Each level has resolution and bitrate limitations:\n"
            "                                10 - QCIF  (176x144)   75kbits\n"
            "                                20 - CIF   (352x288)   2.4Mbits\n"
            "                                30 - SD    (720x576)   12Mbits\n"
            "                                40 - 1080p (1920x1080) 24Mbits\n"
            "  -R[n] --byteStream        Stream type. [1]\n"
            "                                0 - NAL units. Nal sizes returned in <nal_sizes.txt>\n"
            "                                1 - byte stream according to H.264 Standard Annex B.\n");
    fprintf(stdout,
            "  -S[n] --sei               Enable SEI messages (buffering period + picture timing) [0]\n"
            "                                Writes Supplemental Enhancement Information messages\n"
            "                                containing information about picture time stamps\n"
            "                                and picture buffering into stream.\n");
    fprintf(stdout,
            "  -8[n] --trans8x8          0=OFF, 1=Adaptive, 2=ON [0]\n"
            "                                Adaptive setting enables 8x8 transform for >= 720p.\n"
            "                                Enabling 8x8 transform makes the stream High Profile.\n"
            "  -M[n] --quarterPixelMv    0=OFF, 1=Adaptive, 2=ON [1]\n"
            "                                Adaptive setting disables 1/4p MVs for > 720p.\n"
            "  -K[n] --enableCabac       0=OFF (CAVLC), 1=ON (CABAC),\n"
            "                                2=ON for Inter frames (intra=CAVLC, inter=CABAC) [0]\n"
            "                                Enabling CABAC makes the stream Main Profile.\n"
            "  -p[n] --cabacInitIdc      0..2 Initialization value for CABAC. [0]\n"
            "  -k[n] --videoRange        0..1 Video signal sample range value in H.264 stream. [0]\n"
            "                                0 - Y range in [16..235] Cb,Cr in [16..240]\n"
            "                                1 - Y,Cb,Cr range in [0..255]\n");

    fprintf(stdout,
            "  -T[n] --constIntraPred    0=OFF, 1=ON Constrained intra prediction flag [0]\n"
            "                                Improves stream error recovery by not allowing\n"
            "                                intra MBs to predict from neighboring inter MBs.\n"
            "  -D[n] --disableDeblocking 0..2 Value of disable_deblocking_filter_idc [0]\n"
            "                                0 = Inloop deblocking filter enabled (best quality)\n"
            "                                1 = Inloop deblocking filter disabled\n"
            "                                2 = Inloop deblocking filter disabled on slice edges\n"
            "  -I[n] --intraPicRate      Intra picture rate in frames. [0]\n"
            "                                Forces every Nth frame to be encoded as intra frame.\n"
            "  -V[n] --mbRowPerSlice     Slice size in macroblock rows. [0]\n\n");

    fprintf(stdout,
            " Parameters affecting the rate control and output stream bitrate:\n"
            "  -B[n] --bitPerSecond      10000..levelMax, target bitrate for rate control [1000000]\n"
            "  -U[n] --picRc             0=OFF, 1=ON Picture rate control. [1]\n"
            "                                Calculates new target QP for every frame.\n"
            "  -u[n] --mbRc              0=OFF, 1=ON Macroblock rate control (Check point rc). [1]\n"
            "                                Updates target QP inside frame.\n"
            "  -C[n] --hrdConformance    0=OFF, 1=ON HRD conformance. [0]\n"
            "                                Uses standard defined model to limit bitrate variance.\n"
            "  -c[n] --cpbSize           HRD Coded Picture Buffer size in bits. [0]\n"
            "                                Buffer size used by the HRD model.\n"
            "  -g[n] --gopLength         Group Of Pictures length in frames, 1..300 [intraPicRate]\n"
            "                                Rate control allocates bits for one GOP and tries to\n"
            "                                match the target bitrate at the end of each GOP.\n"
            "                                Typically GOP begins with an intra frame, but this\n"
            "                                is not mandatory.\n");

    fprintf(stdout,
            "  -s[n] --picSkip           0=OFF, 1=ON Picture skip rate control. [0]\n"
            "                                Allows rate control to skip frames if needed.\n"
            "  -q[n] --qpHdr             -1..51, Initial target QP. [26]\n"
            "                                -1 = Encoder calculates initial QP. NOTE: use -q-1\n"
            "                                The initial QP used in the beginning of stream.\n"
            "  -n[n] --qpMin             0..51, Minimum frame header QP. [10]\n"
            "  -m[n] --qpMax             0..51, Maximum frame header QP. [51]\n"
            "  -A[n] --intraQpDelta      -12..12, Intra QP delta. [-3]\n"
            "                                QP difference between target QP and intra frame QP.\n"
            "  -G[n] --fixedIntraQp      0..51, Fixed Intra QP, 0 = disabled. [0]\n"
            "                                Use fixed QP value for every intra frame in stream.\n"
            "  -2[n] --mbQpAdjustment    -8..7, MAD based MB QP adjustment, 0 = disabled. [0]\n"
            "                                Improves quality of macroblocks based on MAD value.\n"
            "  -1[n]:[n] --bpsAdjust     Frame:bitrate for adjusting bitrate on the fly.\n"
            "                                Sets new target bitrate at specific frame.\n\n");

    fprintf(stdout,
            " Other parameters for coding and reporting:\n"
            "  -z[n] --userData          SEI User data file name. File is read and inserted\n"
            "                                as SEI message before first frame.\n"
            "  -d    --psnr              Enables PSNR calculation for each frame.\n"
            "  -3[n] --mvOutput          Enable MV writing in <mv.txt> [0]\n\n");

    fprintf(stdout,
            "        --cir               start:interval for Cyclic Intra Refresh.\n"
            "                                Forces macroblocks in intra mode. [0:0]\n"
            "        --intraSliceMap1    32b hex bitmap for forcing slices 0..31\n"
            "                                coding as intra. LSB=slice0 [0]\n"
            "        --intraSliceMap2    32b hex bitmap for forcing slices 32..63\n"
            "                                coding as intra. LSB=slice32 [0]\n"
            "        --intraSliceMap3    32b hex bitmap for forcing slices 64..95\n"
            "                                coding as intra. LSB=slice64 [0]\n"
            "        --intraArea         left:top:right:bottom macroblock coordinates\n"
            "                                specifying rectangular area of MBs to\n"
            "                                force encoding in intra mode.\n"
            "        --roi1Area          left:top:right:bottom macroblock coordinates\n"
            "        --roi2Area          left:top:right:bottom macroblock coordinates\n"
            "                                specifying rectangular area of MBs as\n"
            "                                Region Of Interest with lower QP.\n"
            "        --roi1DeltaQp       -15..0, QP delta value for ROI 1 MBs. [0]\n"
            "        --roi2DeltaQp       -15..0, QP delta value for ROI 2 MBs. [0]\n"
            "        --viewMode          Mode for encoder view prediction and buffering [0]\n"
            "                                0 = Base view stream with two frame buffers\n"
            "                                1 = Base view stream with one frame buffer\n"
            "                                2 = Multiview stream with one frame buffer\n"
            "                                3 = Multiview stream with two frame buffers\n");

    fprintf(stdout,
            "\nTesting parameters that are not supported for end-user:\n"
            "  -Q[n] --chromaQpOffset    -12..12 Chroma QP offset. [2]\n"
            "  -W[n] --filterOffsetA     -6..6 Deblocking filter offset A. [0]\n"
            "  -E[n] --filterOffsetB     -6..6 Deblocking filter offset B. [0]\n"
            "  -N[n] --burstSize          0..63 HW bus burst size. [16]\n"
            "  -t[n] --burstType          0=SINGLE, 1=INCR HW bus burst type. [0]\n"
            "  -e[n] --testId            Internal test ID. [0]\n"
            "  -P[n] --trigger           Logic Analyzer trigger at picture <n>. [-1]\n"
            "\n");
    ;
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

static int h264_enc(void)
{
    int ret;

    /* Encoder initialization */
    if (OpenEncoder(&h264_enc_param, h264_enc_fd) != 0) {
        return -1;
    }

    /* Allocate input and output buffers */
    if (AllocRes(&h264_enc_param) != 0) {
        printf("Failed to allocate the external resources!\n");
        FreeRes();
        CloseEncoder(h264_enc_fd);
        h264_enc_fd = -1;
        return 1;
    }

    ret = Encode(&h264_enc_param, h264_enc_fd);

    FreeRes();

    CloseEncoder(h264_enc_fd);
    h264_enc_fd = -1;
    return ret;
}

static void *h264_enc_thread(void *args)
{
    h264_enc();
}

void h264_enc_thread_creat(void)
{
    h264_enc_thread_stop = 0;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x1000);
    pthread_create(&h264_enc_thread_id, &attr, h264_enc_thread, NULL);
    pthread_attr_destroy(&attr);
}








        //printf("dma done\n");







static int h264_enc_enter(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return 0;
}

static int h264_enc_test(int argc, char *argv[])
{
    h264_enc_fd = open("/dev/h264_enc", O_RDWR);
    if (h264_enc_fd < 0) {
        printf("NO H264 ENC DEV\n");
        return -1;
    }

    if (argc < 2) {
        Help();
        return 0;
    }

    /* Parse command line parameters */
    if (Parameter(argc, argv, &cmdl) != 0) {
        printf("Input parameter error\n");
        return -1;
    }

    /* Check that input file exists */
    yuvFile = fopen(input, "rb");
    printf("open %s 0x%p\n", input, yuvFile);
    if (yuvFile == NULL) {
        printf("Unable to open input file: %s\n", input);
        return -1;
    } else {
        fclose(yuvFile);
        yuvFile = NULL;
    }

    memcpy(&h264_enc_param, &cmdl, sizeof(h264_enc_param_t));
    h264_enc_thread_creat();
    //dma_thread_creat();
    return 0;
}

static int h264_enc_test_compare(int argc, char *argv[])
{
    int ret;
    int cmp_ret;
    (void)argc;
    (void)argv;
    h264_enc_thread_stop = 0;
    h264_enc_fd = open("/dev/h264_enc", O_RDWR);
    if (h264_enc_fd < 0) {
        printf("NO H264 ENC DEV\n");
        return -1;
    }
    strcpy(ref_output, "/media/sda1/H264_ENC/1920x1080yuv420_enc.h264");
    {
        char *fixed_argv[] = {
            "start_cmp",
            "-i", "/media/sda1/H264_ENC/1920x1080yuv420.yuv",
            "-l", "0",
            "-w", "1920",
            "-h", "1080",
            "-o", "/media/sda1/H264_ENC/1920x1080yuv420_enc_test.h264",
            NULL
        };
        int fixed_argc = (int)((sizeof(fixed_argv) / sizeof(fixed_argv[0])) - 1);
        if (Parameter(fixed_argc, fixed_argv, &cmdl) != 0) {
            printf("Input parameter error\n");
            close(h264_enc_fd);
            h264_enc_fd = -1;
            return -1;
        }
    }
    if (yuvFile) { fclose(yuvFile); yuvFile = NULL; }
    if (yuvFileMvc) { fclose(yuvFileMvc); yuvFileMvc = NULL; }
    yuvFileName = NULL;
    file_size = 0;
    yuvFile = fopen(input, "rb");
    printf("open %s 0x%p\n", input, yuvFile);
    if (yuvFile == NULL) {
        printf("Unable to open input file: %s\n", input);
        close(h264_enc_fd);
        h264_enc_fd = -1;
        return -1;
    }
    fclose(yuvFile);
    yuvFile = NULL;
    printf("H264 sorting test (fixed):\n");
    printf("  input  : %s\n", input);
    printf("  size   : %dx%d\n", cmdl.lumWidthSrc, cmdl.lumHeightSrc);
    printf("  format : %d\n", cmdl.inputFormat);
    printf("  golden : %s\n", ref_output);
    printf("  output : %s\n", output);
    memcpy(&h264_enc_param, &cmdl, sizeof(h264_enc_param_t));
    ret = h264_enc();
    if (ret != 0) {
        printf("encode failed ret=%d\n", ret);
        return -1;
    }
    cmp_ret = h264_compare_files(ref_output, output);
    if (cmp_ret == 0) {
        printf("H264 ENCODER SORTING TEST: PASS\n");
        return 0;
    }
    printf("H264 ENCODER SORTING TEST: FAIL\n");
    return -1;
}
static int h264_enc_stop(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    h264_enc_thread_stop = 1;
    return 0;
}

CONSOLE_CMD(H264ENC, NULL, h264_enc_enter, CONSOLE_CMD_MODE_SELF, "enter h264 enc test")
CONSOLE_CMD(start, "H264ENC", h264_enc_test, CONSOLE_CMD_MODE_SELF, "start")
CONSOLE_CMD(start_cmp, "H264ENC", h264_enc_test_compare, CONSOLE_CMD_MODE_SELF, "encode and compare with golden h264")
CONSOLE_CMD(stop, "H264ENC", h264_enc_stop, CONSOLE_CMD_MODE_SELF, "stop")