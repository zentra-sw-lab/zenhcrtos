#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavformat/internal.h>

#define CHUNK_SIZE 1048576  // per packet size：1MB

static int bmp_probe(const AVProbeData *p)
{
    int score = 0;
    const uint8_t *b = p->buf;
    if (b[0] == 'B' && b[1] == 'M') {
        score = 100;
    }
    return score;
}

static int bmp_read_header(AVFormatContext *s)
{
    AVStream *st;
    AVIOContext *pb = s->pb;
    unsigned int ihsize, comp;
    int64_t pos;

    av_log(s, AV_LOG_PANIC, "use bmp pipe demuxer.\n");
    st = avformat_new_stream(s, NULL);
    if (!st)
        return AVERROR(ENOMEM);
    st->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
    st->codecpar->codec_id   = AV_CODEC_ID_BMP;
    st->need_parsing         = AVSTREAM_PARSE_NONE;
    if (AV_NOPTS_VALUE == s->duration)
        s->duration = 40 * 1000;

    pos = avio_tell(pb);
    avio_seek(pb, 14, SEEK_SET);
    ihsize = avio_rl32(pb);

    switch (ihsize) {
    case  40: // windib
    case  56: // windib v3
    case  64: // OS/2 v2
    case 108: // windib v4
    case 124: // windib v5
        st->codec->width  = avio_rl32(pb);
        st->codec->height = avio_rl32(pb);
        avio_seek(pb, 4, SEEK_CUR);
        break;
    case  12: // OS/2 v1
        st->codec->width  = avio_rl16(pb);
        st->codec->height = avio_rl16(pb);
        avio_seek(pb, 4, SEEK_CUR);
        break;
    default:
        return AVERROR_PATCHWELCOME;
    }
    if (st->codec->width < 0)
        st->codec->width = -st->codec->width;
    if (st->codec->height < 0)
	    st->codec->height = -st->codec->height;

    st->codecpar->width = st->codec->width;
    st->codecpar->height = st->codec->height;

    if (ihsize >= 40)
        comp = avio_rl32(pb);
    else
        comp = 0;

    if (comp == 1 || comp == 2)
        st->need_parsing = AVSTREAM_PARSE_FULL;

    avio_seek(pb, pos, SEEK_SET);

    return 0;
}

static int bmp_read_packet(AVFormatContext *s, AVPacket *pkt)
{
    AVIOContext *pb = s->pb;
    int ret;

    if ((ret = av_new_packet(pkt, CHUNK_SIZE)) < 0)
        return ret;

    pkt->pos = avio_tell(pb);
    pkt->stream_index = 0;
    ret = avio_read(pb, pkt->data, CHUNK_SIZE);
    if (ret < 0) {
        av_packet_unref(pkt);
        return ret;
    }
    pkt->size = ret;
    av_shrink_packet(pkt, ret);
    return ret;
}

static int bmp_read_seek(struct AVFormatContext *s, int stream_index, int64_t timestamp, int flags)
{
    if (timestamp == 0)
        avio_seek(s->pb, 0, SEEK_SET);
    return 0;
}

AVInputFormat ff_bmppipe_demuxer = {
    .name           = "bmppipe",
    .long_name      = NULL_IF_CONFIG_SMALL("bmppipe"),
    .read_probe     = bmp_probe,
    .read_header    = bmp_read_header,
    .read_packet    = bmp_read_packet,
    .read_seek      = bmp_read_seek,
    .extensions     = "bmppipe",
};
