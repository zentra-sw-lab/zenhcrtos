static const char *AVCodecId2Str(int id)
{
	if (id == HC_AVCODEC_ID_AAC)
		return "aac";
	else if (id == HC_AVCODEC_ID_AAC_LATM)
		return "aac-latm";
	else if (id == HC_AVCODEC_ID_PCM_BLURAY)
		return "pcm-bluray";
	else if (id == HC_AVCODEC_ID_PCM_DVD)
		return "pcm-dvd";
	else if (id == HC_AVCODEC_ID_APE)
		return "ape";
	else if (id == HC_AVCODEC_ID_AC3)
		return "dolby";
	else if (id == HC_AVCODEC_ID_EAC3)
		return "dolby plus";
	else if (id >= HC_AVCODEC_ID_ADPCM_IMA_QT &&
		 id < HC_AVCODEC_ID_AMR_NB)
		return "adpcm";
	else if (id == HC_AVCODEC_ID_WAVPACK)
		return "wavpack";
	else if (id == HC_AVCODEC_ID_AMR_NB ||
		 id == HC_AVCODEC_ID_AMR_WB)
		return "amr";
	else if (id == HC_AVCODEC_ID_SPEEX)
		return "speex";
	else if (id == HC_AVCODEC_ID_GSM ||
		 id == HC_AVCODEC_ID_GSM_MS)
		return "gsm";
	else if (id == HC_AVCODEC_ID_ALAC)
		return "alac";
	else if (id == HC_AVCODEC_ID_SIPR)
		return "sipr";
	else if (id == HC_AVCODEC_ID_G729)
		return "g729";
	else if (id == HC_AVCODEC_ID_QCELP)
		return "qcelp";
	else if (id == HC_AVCODEC_ID_RALF) 
		return "ralf";
	else if (id == HC_AVCODEC_ID_TAK)
		return "tak";
	else if (id == HC_AVCODEC_ID_TTA)
		return "tta";
	else if (id == HC_AVCODEC_ID_MACE3 ||
		 id == HC_AVCODEC_ID_MACE6) 
		return "mace3/6";
	else if (id == HC_AVCODEC_ID_MUSEPACK7 ||
		 id == HC_AVCODEC_ID_MUSEPACK8)
		return "musepack7/8";
	else if (id == HC_AVCODEC_ID_WMAVOICE)
		return "wmavoice";
	else if (id == HC_AVCODEC_ID_WMALOSSLESS)
		return "wmalossless";
	else if (id == HC_AVCODEC_ID_QDMC)
		return "qdmc";
	else if (id >= HC_AVCODEC_ID_DSD_LSBF &&
		 id <= HC_AVCODEC_ID_DSD_MSBF_PLANAR)
		return "dsd";
	else if (id == HC_AVCODEC_ID_NELLYMOSER)
		return "nellymoser";
	else if (id == HC_AVCODEC_ID_MJPEG ||
		 id == HC_AVCODEC_ID_MJPEGB)
		return "mjpg";
	else if (id == HC_AVCODEC_ID_PNG)
		return "png";
	else if (id == HC_AVCODEC_ID_GIF)
		return "gif";
	else if (id == HC_AVCODEC_ID_BMP)
		return "bmp";
	else if (id == HC_AVCODEC_ID_TIFF)
		return "tiff";
	else if (id == HC_AVCODEC_ID_TARGA)
		return "targa";
	else if (id == HC_AVCODEC_ID_TARGA_Y216)
		return "targa-y216";
	else if (id == HC_AVCODEC_ID_WEBP)
		return "webp";
	else if (id == HC_AVCODEC_ID_ASS)
		return "ass";
	else if (id == HC_AVCODEC_ID_SSA)
		return "ssa";
	else if (id == HC_AVCODEC_ID_DVD_SUBTITLE)
		return "dvdsub";
	else if (id == HC_AVCODEC_ID_MICRODVD)
		return "microdvd";
	else if (id == HC_AVCODEC_ID_SAMI)
		return "sami";
	else if (id == HC_AVCODEC_ID_MPL2)
		return "mpl2";
	else if (id == HC_AVCODEC_ID_SRT)
		return "srt";
	else if (id == HC_AVCODEC_ID_WEBVTT)
		return "webvtt";
	else if (id == HC_AVCODEC_ID_TEXT)
		return "text";
	else if (id == HC_AVCODEC_ID_HDMV_PGS_SUBTITLE)
		return "pgs subtitle";
	else if (id == HC_AVCODEC_ID_DVB_SUBTITLE)
		return "dvb subtitle";
	else if (id == HC_AVCODEC_ID_MOV_TEXT)
		return "mov text";
	else if (id == HC_AVCODEC_ID_STL)
		return "stl";
	else if (id == HC_AVCODEC_ID_PJS)
		return "pjs";
	else if (id == HC_AVCODEC_ID_SUBVIEWER1)
		return "subviewer1";
	else if (id == HC_AVCODEC_ID_MP1 ||
		 id == HC_AVCODEC_ID_MP2 ||
		 id == HC_AVCODEC_ID_MP3)
		return "mp3";
	else if (id == HC_AVCODEC_ID_FLAC)
		return "flac";
	else if (id == HC_AVCODEC_ID_VORBIS)
		return "vorbis";
	else if (id == HC_AVCODEC_ID_WMAV1 ||
		 id == HC_AVCODEC_ID_WMAV2)
		return "wma v1/2";
	else if (id == HC_AVCODEC_ID_WMAPRO)
		return "wmapro";
	else if (id == HC_AVCODEC_ID_XMA1 ||
		 id == HC_AVCODEC_ID_XMA2)
		return "xma1/2";
	else if (id == HC_AVCODEC_ID_OPUS)
		return "opus";
	else if (id == HC_AVCODEC_ID_COOK)
		return "ra";
	else if (id == HC_AVCODEC_ID_DTS)
		return "dts";
	else if (id == HC_AVCODEC_ID_MPEG1VIDEO ||
		 id == HC_AVCODEC_ID_MPEG2VIDEO)
		return "mpeg2";
	else if (id == HC_AVCODEC_ID_H264)
		return "h264";
	else if (id == HC_AVCODEC_ID_MPEG4)
		return "mpeg4";
	else if (id == HC_AVCODEC_ID_H261 ||
		 id == HC_AVCODEC_ID_H263 ||
		 id == HC_AVCODEC_ID_H263I ||
		 id == HC_AVCODEC_ID_H263P ||
		 id == HC_AVCODEC_ID_FLV1)
		return "xvid";
	else if (id == HC_AVCODEC_ID_VP8)
		return "vp8";
	else if (id == HC_AVCODEC_ID_WMV3 ||
		 id == HC_AVCODEC_ID_WMV3IMAGE)
		return "wmv";
	else if (id == HC_AVCODEC_ID_HEVC)
		return "h265";
	else if (id == HC_AVCODEC_ID_RV10 ||
		 id == HC_AVCODEC_ID_RV20 ||
		 id == HC_AVCODEC_ID_RV30 ||
		 id == HC_AVCODEC_ID_RV40)
		return "rv";
	else if (id == HC_AVCODEC_ID_VC1)
		return "vc1";
	else if (id == HC_AVCODEC_ID_MVC1)
		return "mvc1";
	else if (id >= HC_AVCODEC_ID_FIRST_AUDIO &&
		 id < HC_AVCODEC_ID_ADPCM_IMA_QT)
		return "pcm";
	else if (id == HC_AVCODEC_ID_DTS)
		return "dts";
	else if (id == HC_AVCODEC_ID_VP9)
		return "vp9";
	else if (id == HC_AVCODEC_ID_SUBRIP)
		return "subrip";
	else
		return "unknown";
}
