/*
 * libcdio CDDA demuxer (moved from libavdevice)
 */

#include "config.h"

#if HAVE_CDIO_PARANOIA_H
#include <cdio/cdda.h>
#include <cdio/paranoia.h>
#elif HAVE_CDIO_PARANOIA_PARANOIA_H
#include <cdio/paranoia/cdda.h>
#include <cdio/paranoia/paranoia.h>
#endif

#include "libavutil/log.h"
#include "libavutil/mem.h"
#include "libavutil/opt.h"

#include "avformat.h"
#include "internal.h"

typedef struct CDIOContext {
    const AVClass       *class;
    cdrom_drive_t       *drive;
    cdrom_paranoia_t    *paranoia;
    int32_t last_sector;
    int32_t first_sector;
    int32_t next_lsn;
    int32_t leadout_lsn;

    /* private options */
    int speed;
    int paranoia_mode;
    int use_paranoia;
} CDIOContext;

static av_cold int read_header(AVFormatContext *ctx)
{
    CDIOContext *s = ctx->priv_data;
    AVStream *st;
    int ret, i;
    char *err = NULL;

    if (!(st = avformat_new_stream(ctx, NULL)))
        return AVERROR(ENOMEM);
    s->drive = cdio_cddap_identify(ctx->url, CDDA_MESSAGE_LOGIT, &err);
    if (!s->drive) {
        av_log(ctx, AV_LOG_ERROR, "Could not open drive %s.\n", ctx->url);
        return AVERROR(EINVAL);
    }
    if (err) {
        av_log(ctx, AV_LOG_VERBOSE, "%s\n", err);
        free(err);
    }
    if ((ret = cdio_cddap_open(s->drive)) < 0 || !s->drive->opened) {
        av_log(ctx, AV_LOG_ERROR, "Could not open disk in drive %s.\n", ctx->url);
        return AVERROR(EINVAL);
    }

    cdio_cddap_verbose_set(s->drive, CDDA_MESSAGE_LOGIT, CDDA_MESSAGE_LOGIT);
    if (s->speed)
        cdio_cddap_speed_set(s->drive, s->speed);

    /* 平台对小块读很慢，强制一次物理读至少 32 个 sector */
    if (s->drive->nsectors < 32)
        s->drive->nsectors = 32;

    if (s->use_paranoia) {
       av_log(ctx, AV_LOG_VERBOSE, "use paranoia mode.\n");
        s->paranoia = cdio_paranoia_init(s->drive);
        if (!s->paranoia) {
            av_log(ctx, AV_LOG_ERROR, "Could not init paranoia.\n");
            return AVERROR(EINVAL);
        }
        cdio_paranoia_modeset(s->paranoia, s->paranoia_mode);
        cdio_paranoia_seek(s->paranoia, 0, SEEK_SET);
    }

    st->codecpar->codec_type      = AVMEDIA_TYPE_AUDIO;
    if (s->drive->bigendianp)
        st->codecpar->codec_id    = AV_CODEC_ID_PCM_S16BE;
    else
        st->codecpar->codec_id    = AV_CODEC_ID_PCM_S16LE;
    st->codecpar->sample_rate     = 44100;
    st->codecpar->channels        = 2;
    if (s->drive->audio_last_sector != CDIO_INVALID_LSN &&
        s->drive->audio_first_sector != CDIO_INVALID_LSN)
        st->duration           = s->drive->audio_last_sector - s->drive->audio_first_sector;
    else if (s->drive->tracks)
        st->duration = s->drive->disc_toc[s->drive->tracks].dwStartSector;
    avpriv_set_pts_info(st, 64, CDIO_CD_FRAMESIZE_RAW, 2 * st->codecpar->channels * st->codecpar->sample_rate);

    if (st->duration != AV_NOPTS_VALUE) {
        double dur_sec = st->duration / 75.0; /* 75 sectors per second */
        av_log(ctx, AV_LOG_INFO, "disc duration=%lld lsn (%.3f s)\n",
               (long long)st->duration, dur_sec);
    } else {
        av_log(ctx, AV_LOG_INFO, "disc duration unknown\n");
    }

    av_log(ctx, AV_LOG_INFO, "libcdio time_base=%d/%d, tracks=%d\n",
           st->time_base.num, st->time_base.den, s->drive->tracks);
    for (i = 0; i < s->drive->tracks; i++) {
        char title[16];
        lsn_t start_lsn = s->drive->disc_toc[i].dwStartSector;
        lsn_t end_lsn   = s->drive->disc_toc[i+1].dwStartSector;
        lsn_t track_len = end_lsn - start_lsn;
        snprintf(title, sizeof(title), "track %02d", s->drive->disc_toc[i].bTrack);
        avpriv_new_chapter(ctx, i, st->time_base, start_lsn, end_lsn, title);
        av_log(ctx, AV_LOG_INFO,
               "chapter %02d title=%s start_lsn=%d end_lsn=%d len=%d (%.3f s)\n",
               i, title, (int)start_lsn, (int)end_lsn, (int)track_len,
               track_len / 75.0);
    }

    s->last_sector = cdio_cddap_disc_lastsector(s->drive);
    s->first_sector = s->drive->audio_first_sector != CDIO_INVALID_LSN ?
                      s->drive->audio_first_sector : 0;
    /* leadout LSN 在 TOC 最后一项 */
    if (s->drive->tracks > 0)
        s->leadout_lsn = s->drive->disc_toc[s->drive->tracks].dwStartSector;
    else
        s->leadout_lsn = CDIO_INVALID_LSN;
    s->next_lsn = s->first_sector;

    return 0;
}

static int read_packet(AVFormatContext *ctx, AVPacket *pkt)
{
    CDIOContext *s = ctx->priv_data;
    int ret;
    char *err = NULL;
    const int chunk = 32;
    int i;

    if (s->last_sector != CDIO_INVALID_LSN && s->next_lsn > s->last_sector)
        return AVERROR_EOF;
    if (s->next_lsn < s->first_sector)
        s->next_lsn = s->first_sector;

    if ((ret = av_new_packet(pkt, chunk * CDIO_CD_FRAMESIZE_RAW)) < 0)
        return ret;

    if (s->use_paranoia) {
        for (i = 0; i < chunk; i++) {
            uint16_t *buf = cdio_paranoia_read(s->paranoia, NULL);
            if (!buf) {
                if (i == 0) {
                    av_packet_unref(pkt);
                    return AVERROR_EOF;
                }
                pkt->size = i * CDIO_CD_FRAMESIZE_RAW;
                break;
            }
            memcpy(pkt->data + (size_t)i * CDIO_CD_FRAMESIZE_RAW, buf, CDIO_CD_FRAMESIZE_RAW);
        }
        if (i == chunk)
            pkt->size = chunk * CDIO_CD_FRAMESIZE_RAW;
        s->next_lsn += pkt->size / CDIO_CD_FRAMESIZE_RAW;
    } else {
        int read_start;
        int read_blocks;
        int copy_offset_blocks;
        int copy_blocks;
        int remaining = (s->last_sector != CDIO_INVALID_LSN)
            ? (int)(s->last_sector - s->next_lsn + 1)
            : chunk;

        if (remaining <= 0) {
            av_packet_unref(pkt);
            return AVERROR_EOF;
        }

        /* 尾部不足 32 扇区时，向前回退起始扇区，保证物理读满 32（若总长<32则读全盘） */
        read_start = s->next_lsn;
        read_blocks = chunk;
        if (s->last_sector != CDIO_INVALID_LSN) {
            if (remaining < chunk) {
                read_start = s->last_sector - (chunk - 1);
                if (read_start < s->first_sector)
                    read_start = s->first_sector;
            }
            if (read_start + read_blocks - 1 > s->last_sector)
                read_blocks = (int)(s->last_sector - read_start + 1);
        }

        ret = cdio_cddap_read(s->drive, pkt->data, read_start, read_blocks);
        if (ret <= 0) {
            av_packet_unref(pkt);
            return AVERROR_EOF;
        }
        copy_offset_blocks = s->next_lsn - read_start;
        if (copy_offset_blocks < 0)
            copy_offset_blocks = 0;
        copy_blocks = ret - copy_offset_blocks;
        if (copy_blocks > remaining)
            copy_blocks = remaining;
        if (copy_blocks < 0)
            copy_blocks = 0;
        if (copy_offset_blocks && copy_blocks)
            memmove(pkt->data,
                    pkt->data + (size_t)copy_offset_blocks * CDIO_CD_FRAMESIZE_RAW,
                    (size_t)copy_blocks * CDIO_CD_FRAMESIZE_RAW);

        pkt->size = (int64_t)copy_blocks * CDIO_CD_FRAMESIZE_RAW;
        s->next_lsn += copy_blocks;
    }

    ctx->streams[0]->cur_dts = s->next_lsn - s->first_sector;

    if (err = cdio_cddap_errors(s->drive)) {
        av_log(ctx, AV_LOG_ERROR, "%s\n", err);
        free(err);
        err = NULL;
    }
    if (err = cdio_cddap_messages(s->drive)) {
        av_log(ctx, AV_LOG_VERBOSE, "%s\n", err);
        free(err);
        err = NULL;
    }

    return 0;
}

static av_cold int read_close(AVFormatContext *ctx)
{
    CDIOContext *s = ctx->priv_data;
    if (s->paranoia) {
        cdio_paranoia_free(s->paranoia);
        s->paranoia = NULL;
    }
    cdio_cddap_close(s->drive);
    return 0;
}

static int read_seek(AVFormatContext *ctx, int stream_index, int64_t timestamp,
                     int flags)
{
    CDIOContext *s = ctx->priv_data;
    AVStream *st = ctx->streams[0];
    int32_t rel_lsn;
    int32_t target_lsn;

    if (timestamp < 0)
        return AVERROR(EINVAL);

    /* 上层已把 timestamp 换算为 LSN，这里直接按 LSN 使用 */
    rel_lsn = (int32_t)timestamp;

    target_lsn = s->first_sector + rel_lsn;

    /* 边界保护：不小于首扇区，不越过 leadout/已知末尾 */
    if (target_lsn < s->first_sector)
        target_lsn = s->first_sector;
    if (s->leadout_lsn != CDIO_INVALID_LSN && target_lsn >= s->leadout_lsn)
        target_lsn = s->leadout_lsn;
    if (s->last_sector != CDIO_INVALID_LSN && target_lsn > s->last_sector)
        target_lsn = s->last_sector + 1;

    s->next_lsn = target_lsn;
    if (s->use_paranoia && s->paranoia)
        cdio_paranoia_seek(s->paranoia, target_lsn, SEEK_SET);
    st->cur_dts = target_lsn - s->first_sector;
    return 0;
}

#define OFFSET(x) offsetof(CDIOContext, x)
#define DEC AV_OPT_FLAG_DECODING_PARAM
static const AVOption options[] = {
    { "speed",              "set drive reading speed", OFFSET(speed),         AV_OPT_TYPE_INT,   { .i64 = 0 }, 0,       INT_MAX, DEC },
    { "use_paranoia",       "enable cdparanoia overlap/verify", OFFSET(use_paranoia), AV_OPT_TYPE_BOOL, { .i64 = 0 }, 0, 1, DEC },
    { "paranoia_mode",      "set error recovery mode", OFFSET(paranoia_mode), AV_OPT_TYPE_FLAGS, { .i64 = PARANOIA_MODE_DISABLE }, INT_MIN, INT_MAX, DEC, "paranoia_mode" },
        { "disable",        "apply no fixups",                      0,    AV_OPT_TYPE_CONST, { .i64 = PARANOIA_MODE_DISABLE },   0, 0, DEC, "paranoia_mode" },
        { "verify",         "verify data integrity in overlap area", 0,   AV_OPT_TYPE_CONST, { .i64 = PARANOIA_MODE_VERIFY },    0, 0, DEC, "paranoia_mode" },
        { "overlap",        "perform overlapped reads",             0,    AV_OPT_TYPE_CONST, { .i64 = PARANOIA_MODE_OVERLAP },   0, 0, DEC, "paranoia_mode" },
        { "neverskip",      "do not skip failed reads",             0,    AV_OPT_TYPE_CONST, { .i64 = PARANOIA_MODE_NEVERSKIP }, 0, 0, DEC, "paranoia_mode" },
        { "full",           "apply all recovery modes",             0,    AV_OPT_TYPE_CONST, { .i64 = PARANOIA_MODE_FULL },      0, 0, DEC, "paranoia_mode" },
    { NULL },
};

static const AVClass libcdio_class = {
    .class_name = "cdio demuxer",
    .item_name  = av_default_item_name,
    .option     = options,
    .version    = LIBAVUTIL_VERSION_INT,
    .category   = AV_CLASS_CATEGORY_DEVICE_AUDIO_INPUT,
};

const AVInputFormat ff_cdio_demuxer = {
    .name           = "cdio",
    .long_name      = NULL_IF_CONFIG_SMALL("Audio CD (libcdio) demuxer"),
    .read_header    = read_header,
    .read_packet    = read_packet,
    .read_close     = read_close,
    .read_seek      = read_seek,
    .priv_data_size = sizeof(CDIOContext),
    .flags          = AVFMT_NOFILE,
    .priv_class     = &libcdio_class,
};
