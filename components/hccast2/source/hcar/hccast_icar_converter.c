#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <ctype.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#ifdef HC_RTOS
#include <kernel/dynload.h>
#endif

#include <aac/aacdecoder_lib.h>
#include <opus/opus.h>

#define OPUS_MAX_FRAME_SIZE (6 * 960)
#define OPUS_CHANNELS 2
#define OPUS_FRAME_SIZE 960

typedef struct
{
    OpusDecoder *decoder;
    int channels;
    opus_int16 *opus_out;
}hccast_icar_opus_decoder_t;

typedef struct
{
    OpusEncoder *encoder;
    int channels;
    opus_int16 *opus_in;
}hccast_icar_opus_encoder_t;

int hccast_icar_aac_frame_decode(void *handle, void *input, int input_len, void *output, int output_len)
{
    unsigned char *input_Buf[1];
	unsigned int input_buf_Length[1] = {0};
	unsigned int bytes_valid[1] = {0};

	input_Buf[0] = input;
	input_buf_Length[0] = input_len;
	bytes_valid[0] = input_buf_Length[0];

	aacDecoder_Fill(handle, input_Buf, input_buf_Length, bytes_valid);
	aacDecoder_DecodeFrame(handle,(INT_PCM *)output, output_len, 0);
	return 0;
}

int hccast_icar_aac_decoder_init(void **handle, void *extradata, int extradata_size)
{
    HANDLE_AACDECODER aac_decoder;
    int err;

#ifdef HC_RTOS
    dynload_builtin_section(DYNLOAD_SECTION_ID_AACELD);
#endif

    aac_decoder = aacDecoder_Open(extradata_size ? TT_MP4_RAW : TT_MP4_ADTS, 1);
	if (!aac_decoder) 
	{
		return -1;
	}

    if (extradata_size) 
    {
        if ((err = aacDecoder_ConfigRaw(aac_decoder, (UCHAR **)&extradata, (const UINT *)&extradata_size)) != AAC_DEC_OK) 
        {
			aacDecoder_Close(aac_decoder);
			return -1;
		}
	} 

    *handle = aac_decoder;
    return 0;
}

int hccast_icar_aac_decoder_deinit(void *handle)
{
    if (handle)
    {
        aacDecoder_Close(handle);
    }

    return 0;
}

int hccast_icar_opus_frame_decode(void *handle, void *input, int input_len, void *output, int output_len)
{
    hccast_icar_opus_decoder_t *inst_opus = (hccast_icar_opus_decoder_t *)handle;
    int size;
	unsigned i;
	unsigned char *out_data = output;

    size = opus_decode(inst_opus->decoder, input, input_len, inst_opus->opus_out, OPUS_MAX_FRAME_SIZE, 0);
    if(size < 0)
    {
        return -1;
    }
    else
    {
        if(( inst_opus->channels * size ) * 2 <= output_len )
		{
			for( i = 0; i < inst_opus->channels * size; i++ ) 
			{
				out_data[2 * i] = inst_opus->opus_out[i] & 0xFF;
				out_data[2 * i + 1] = (inst_opus->opus_out[i] >> 8) & 0xFF;
			}
		}
    }

	return size;
}

int hccast_icar_opus_decoder_init(void **handle, int sample_rate, int channels)
{
    OpusDecoder *decoder;
    int err;
    hccast_icar_opus_decoder_t *inst_opus;

#ifdef HC_RTOS
    dynload_builtin_section(DYNLOAD_SECTION_ID_OPUS);
#endif

    inst_opus = (hccast_icar_opus_decoder_t *)calloc(1, sizeof(hccast_icar_opus_decoder_t));
    if (!inst_opus)
    {
        goto error;
    }

    inst_opus->opus_out = calloc(1, OPUS_MAX_FRAME_SIZE * OPUS_CHANNELS * sizeof(opus_int16));
    if (!inst_opus->opus_out)
    {
        goto error;
    }
    
    decoder = opus_decoder_create(sample_rate, channels, &err);
	if (err < 0) 
	{
	    goto error;
	}

    inst_opus->channels = channels;
    inst_opus->decoder = decoder;

    *handle = inst_opus;
    return 0;

error:
    if (inst_opus->opus_out)
    {
        free(inst_opus->opus_out);
        inst_opus->opus_out = NULL;
    }

    if (inst_opus)
    {
        free(inst_opus);
        inst_opus = NULL;
    }

    return -1;
}

int hccast_icar_opus_decoder_deinit(void *handle)
{
    hccast_icar_opus_decoder_t *inst_opus = (hccast_icar_opus_decoder_t *)handle;
    
    if (inst_opus)
    {
        if (inst_opus->decoder)
        {
            opus_decoder_destroy(inst_opus->decoder);
            inst_opus->decoder = NULL;
        }

        if (inst_opus->opus_out)
        {
            free(inst_opus->opus_out);
            inst_opus->opus_out = NULL;
        }

        free(inst_opus);
        inst_opus = NULL;
    }

    return 0;
}

int hccast_icar_opus_frame_encode(void *handle, void *input, int input_len, void *output, int output_len)
{
    hccast_icar_opus_encoder_t *inst_opus = (hccast_icar_opus_encoder_t *)handle;
    int size;
    unsigned int i;
    int inFrameNumer;
    unsigned char *input_data = input;
    unsigned char *out_data = output;

    inFrameNumer = input_len / 2;

    for (i = 0; i < inFrameNumer; i++)
        inst_opus->opus_in[i] = input_data[2 * i + 1] << 8 | input_data[2 * i];

    size = opus_encode(inst_opus->encoder, inst_opus->opus_in, inFrameNumer / inst_opus->channels, out_data, output_len);
    if(size < 0)
    {
        return -1;
    }

    return size;
}

int hccast_icar_opus_encoder_init(void **handle, int sample_rate, int channels)
{
    OpusEncoder *encoder;
    int err;
    hccast_icar_opus_encoder_t *inst_opus;

#ifdef HC_RTOS
    dynload_builtin_section(DYNLOAD_SECTION_ID_OPUS);
#endif

    inst_opus = (hccast_icar_opus_encoder_t *)calloc(1, sizeof(hccast_icar_opus_encoder_t));
    if (!inst_opus)
    {
        goto error;
    }

    inst_opus->opus_in = calloc(1, OPUS_FRAME_SIZE * OPUS_CHANNELS * 10 * sizeof(opus_int16));
    if (!inst_opus->opus_in)
    {
        goto error;
    }

    encoder = opus_encoder_create(sample_rate, channels, OPUS_APPLICATION_VOIP, &err);
    if (err < 0)
    {
        goto error;
    }

    opus_encoder_ctl(encoder, OPUS_SET_BITRATE( sample_rate ));

    inst_opus->channels = channels;
    inst_opus->encoder = encoder;

    *handle = inst_opus;
    return 0;

error:
    if (inst_opus->opus_in)
    {
        free(inst_opus->opus_in);
        inst_opus->opus_in = NULL;
    }

    if (inst_opus)
    {
        free(inst_opus);
        inst_opus = NULL;
    }

    return -1;
}

int hccast_icar_opus_encoder_deinit(void *handle)
{
    hccast_icar_opus_encoder_t *inst_opus = (hccast_icar_opus_encoder_t *)handle;

    if (inst_opus)
    {
        if (inst_opus->encoder)
        {
            opus_encoder_destroy(inst_opus->encoder);
            inst_opus->encoder = NULL;
        }

        if (inst_opus->opus_in)
        {
            free(inst_opus->opus_in);
            inst_opus->opus_in = NULL;
        }

        free(inst_opus);
        inst_opus = NULL;
    }

    return 0;
}
