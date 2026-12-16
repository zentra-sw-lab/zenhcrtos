#ifndef HAVCODEC_H
#define HAVCODEC_H

#include <stdint.h>
#include <stddef.h>

/* Sample formats */
typedef enum AVSampleFormat {
    AV_SAMPLE_FMT_NONE = -1,
    AV_SAMPLE_FMT_U8,          
    AV_SAMPLE_FMT_S16,         
    AV_SAMPLE_FMT_S32,         
    AV_SAMPLE_FMT_FLT,         
    AV_SAMPLE_FMT_DBL,         
    
    AV_SAMPLE_FMT_U8P,         
    AV_SAMPLE_FMT_S16P,        
    AV_SAMPLE_FMT_S32P,        
    AV_SAMPLE_FMT_FLTP,        
    AV_SAMPLE_FMT_DBLP,        
    
    AV_SAMPLE_FMT_S64,
    AV_SAMPLE_FMT_S64P,
    
    AV_SAMPLE_FMT_NB           
} AVSampleFormat;

/* AVCodecID is defined in codec_id.h - include codec_id.h before havcodec.h if using AVCodecContext */
/* Note: AVCodecContext uses enum AVCodecID, so codec_id.h must be included first */

/* Audio service types */
typedef enum AVAudioServiceType {
    AV_AUDIO_SERVICE_TYPE_MAIN              = 0,
    AV_AUDIO_SERVICE_TYPE_EFFECTS           = 1,
    AV_AUDIO_SERVICE_TYPE_VISUALLY_IMPAIRED = 2,
    AV_AUDIO_SERVICE_TYPE_HEARING_IMPAIRED  = 3,
    AV_AUDIO_SERVICE_TYPE_DIALOGUE          = 4,
    AV_AUDIO_SERVICE_TYPE_COMMENTARY        = 5,
    AV_AUDIO_SERVICE_TYPE_EMERGENCY         = 6,
    AV_AUDIO_SERVICE_TYPE_VOICE_OVER        = 7,
    AV_AUDIO_SERVICE_TYPE_KARAOKE           = 8,
    AV_AUDIO_SERVICE_TYPE_NB                    ,
} AVAudioServiceType;

/* Codec flags */
#define AV_CODEC_FLAG_BITEXACT        (1 <<  23)

/* Error recognition flags */
#define AV_EF_CRCCHECK  (1<<0)
#define AV_EF_BITSTREAM (1<<1)
#define AV_EF_BUFFER    (1<<2)
#define AV_EF_EXPLODE   (1<<3)
#define AV_EF_IGNORE_ERR (1<<15)
#define AV_EF_CAREFUL    (1<<16)
#define AV_EF_COMPLIANT  (1<<17)
#define AV_EF_AGGRESSIVE (1<<18)

/* AVPacket - for decode function signature */
typedef struct AVPacket {
    uint8_t *data;
    int size;
    int64_t pts;
    int64_t dts;
    int flags;
} AVPacket;

/* AVFrame - for decode output */
#define AV_NUM_DATA_POINTERS 8
typedef struct AVFrame {
    uint8_t *data[AV_NUM_DATA_POINTERS];
    int linesize[AV_NUM_DATA_POINTERS];
    uint8_t **extended_data;  /* Extended data pointers */
    int nb_extended_buf;
    int nb_samples;
    int sample_rate;
    int channels;
    int format;
    int64_t pts;
    int decode_error_flags;   /* Decode error flags */
} AVFrame;

/* Simple buffer pool entry */
typedef struct BufferPoolEntry {
    uint8_t *buffer;          /* Buffer pointer */
    size_t size;              /* Buffer size in bytes */
    int in_use;               /* 1 if in use, 0 if available */
} BufferPoolEntry;

/* Simple buffer pool for AVCodecContext */
#define AV_BUFFER_POOL_SIZE 16
typedef struct BufferPool {
    BufferPoolEntry *entries; /* Dynamically allocated array of entries */
    int count;                /* Number of allocated buffers */
    int max_count;            /* Maximum number of buffers (based on channels and AV_NUM_DATA_POINTERS) */
} BufferPool;

/* Decode error flags */
#define FF_DECODE_ERROR_INVALID_BITSTREAM 1

/* Simplified AVCodecContext - only fields used by AC3 decoder */
typedef struct AVCodecContext {
    /* Basic codec info */
    int codec_id; // enum AVCodecID 
    
    /* Audio parameters */
    int sample_rate;              ///< Samples per second
    int channels;                 ///< Number of audio channels
    enum AVSampleFormat sample_fmt; ///< Sample format
    uint64_t channel_layout;      ///< Channel layout bitmask
    uint64_t request_channel_layout; ///< Requested channel layout
    
    /* Bitstream parameters */
    int bit_rate;                 ///< Average bitrate
    int bits_per_coded_sample;    ///< Bits per coded sample
    int block_align;              ///< Block alignment
    int frame_size;               ///< Number of samples per frame (for audio)
    int flags;                    ///< Codec flags
    int err_recognition;          ///< Error recognition flags
    
    /* Audio service */
    enum AVAudioServiceType audio_service_type;
    
    /* Extradata */
    uint8_t *extradata;           ///< Extra data for codec initialization
    int extradata_size;           ///< Size of extradata in bytes
    
    /* Private data */
    void *priv_data;              ///< Codec-specific data (AC3DecodeContext)

    /* Buffer pool for frame data buffers */
    BufferPool *buffer_pool;      ///< Memory pool for frame buffers (optional)

    int strict_std_compliance;
#define FF_COMPLIANCE_VERY_STRICT   2 ///< Strictly conform to an older more strict version of the spec or reference software.
#define FF_COMPLIANCE_STRICT        1 ///< Strictly conform to all the things in the spec no matter what consequences.
#define FF_COMPLIANCE_NORMAL        0
#define FF_COMPLIANCE_UNOFFICIAL   -1 ///< Allow unofficial extensions
#define FF_COMPLIANCE_EXPERIMENTAL -2 ///< Allow nonstandardized experimental things.

} AVCodecContext;

/* Release frame buffers allocated by decoder via adec_get_buffer. Call this in
 * plugin decode after copying frame data to output to avoid per-frame leak. */
void adec_release_buffer(AVCodecContext *avctx, AVFrame *frame);

/* hav_log, havpriv_request_sample, hav_get_channel_layout_nb_channels
 * already defined in log.h and channel_layout.h */

/* Error codes already defined in error.h */

/* Input buffer padding */
#define AV_INPUT_BUFFER_PADDING_SIZE 64

/* NULL check macro */
#define NULL_IF_CONFIG_SMALL(x) (x)

#endif /* HAVCODEC_H */