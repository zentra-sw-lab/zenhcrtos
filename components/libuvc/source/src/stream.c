/*********************************************************************
* Software License Agreement (BSD License)
*
*  Copyright (C) 2010-2012 Ken Tossell
*  All rights reserved.
*
*  Redistribution and use in source and binary forms, with or without
*  modification, are permitted provided that the following conditions
*  are met:
*
*   * Redistributions of source code must retain the above copyright
*     notice, this list of conditions and the following disclaimer.
*   * Redistributions in binary form must reproduce the above
*     copyright notice, this list of conditions and the following
*     disclaimer in the documentation and/or other materials provided
*     with the distribution.
*   * Neither the name of the author nor other contributors may be
*     used to endorse or promote products derived from this software
*     without specific prior written permission.
*
*  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
*  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
*  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
*  FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
*  COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
*  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
*  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
*  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
*  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
*  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
*  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
*  POSSIBILITY OF SUCH DAMAGE.
*********************************************************************/
/**
 * @defgroup streaming Streaming control functions
 * @brief Tools for creating, managing and consuming video streams
 */

#include "libuvc/libuvc.h"
#include "libuvc/libuvc_internal.h"
#include "errno.h"
#include <inttypes.h>

#ifdef __HCRTOS__
#define LOG_TAG "uvc"
#define ELOG_OUTPUT_LVL ELOG_LVL_DEBUG
#include <kernel/elog.h>
#define UVC_STREAM_LOGE(...) log_e(__VA_ARGS__)
#define UVC_STREAM_LOGW(...) log_w(__VA_ARGS__)
#define UVC_STREAM_LOGI(...) log_i(__VA_ARGS__)
#define UVC_STREAM_LOGD(...) log_d(__VA_ARGS__)
#else
#define UVC_STREAM_LOGE(format, ...) printf("uvc: " format, ##__VA_ARGS__)
#define UVC_STREAM_LOGW(format, ...) printf("uvc: " format, ##__VA_ARGS__)
#define UVC_STREAM_LOGI(format, ...) printf("uvc: " format, ##__VA_ARGS__)
#define UVC_STREAM_LOGD(format, ...) printf("uvc: " format, ##__VA_ARGS__)
#endif

#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC16XX)
#define UVC_HICHIP_ISO_MAX_BYTES 1024U
#define UVC_HICHIP_SUPPORTS_HS_MULT 0
#else
#define UVC_HICHIP_ISO_MAX_BYTES 3072U
#define UVC_HICHIP_SUPPORTS_HS_MULT 1
#endif

#define UVC_HICHIP_BULK_TRANSFER_MAX_BYTES 16384U
#define UVC_HICHIP_BULK_TRANSFER_BUFS 8
#define UVC_COMPRESSED_FRAME_INITIAL_BYTES (1024U * 1024U)
#define UVC_COMPRESSED_FRAME_GROW_MARGIN (64U * 1024U)
#define UVC_COMPRESSED_FRAME_GROW_ALIGN (64U * 1024U)
#define UVC_COMPRESSED_FRAME_MAX_BYTES (32U * 1024U * 1024U)

#ifdef _MSC_VER

#define DELTA_EPOCH_IN_MICROSECS  116444736000000000Ui64

// gettimeofday - get time of day for Windows;
// A gettimeofday implementation for Microsoft Windows;
// Public domain code, author "ponnada";
int gettimeofday(struct timeval *tv, struct timezone *tz)
{
    FILETIME ft;
    unsigned __int64 tmpres = 0;
    static int tzflag = 0;
    if (NULL != tv)
    {
        GetSystemTimeAsFileTime(&ft);
        tmpres |= ft.dwHighDateTime;
        tmpres <<= 32;
        tmpres |= ft.dwLowDateTime;
        tmpres /= 10;
        tmpres -= DELTA_EPOCH_IN_MICROSECS;
        tv->tv_sec = (long)(tmpres / 1000000UL);
        tv->tv_usec = (long)(tmpres % 1000000UL);
    }
    return 0;
}
#endif // _MSC_VER
uvc_frame_desc_t *uvc_find_frame_desc_stream(uvc_stream_handle_t *strmh,
    uint16_t format_id, uint16_t frame_id);
uvc_frame_desc_t *uvc_find_frame_desc(uvc_device_handle_t *devh,
    uint16_t format_id, uint16_t frame_id);
void *_uvc_user_caller(void *arg);
uvc_error_t _uvc_populate_frame(uvc_stream_handle_t *strmh);

static uvc_streaming_interface_t *_uvc_get_stream_if(uvc_device_handle_t *devh, int interface_idx);
static uvc_stream_handle_t *_uvc_get_stream_by_interface(uvc_device_handle_t *devh, int interface_idx);

struct format_table_entry {
  enum uvc_frame_format format;
  uint8_t abstract_fmt;
  uint8_t guid[16];
  int children_count;
  enum uvc_frame_format *children;
};

struct format_table_entry *_get_format_entry(enum uvc_frame_format format) {
  #define ABS_FMT(_fmt, _num, ...) \
    case _fmt: { \
    static enum uvc_frame_format _fmt##_children[] = __VA_ARGS__; \
    static struct format_table_entry _fmt##_entry = { \
      _fmt, 0, {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}, _num, _fmt##_children }; \
    return &_fmt##_entry; }

  #define FMT(_fmt, ...) \
    case _fmt: { \
    static struct format_table_entry _fmt##_entry = { \
      _fmt, 0, __VA_ARGS__, 0, NULL }; \
    return &_fmt##_entry; }

  switch(format) {
    /* Define new formats here */
    ABS_FMT(UVC_FRAME_FORMAT_ANY, 2,
      {UVC_FRAME_FORMAT_UNCOMPRESSED, UVC_FRAME_FORMAT_COMPRESSED})

    ABS_FMT(UVC_FRAME_FORMAT_UNCOMPRESSED, 8,
      {UVC_FRAME_FORMAT_YUYV, UVC_FRAME_FORMAT_UYVY, UVC_FRAME_FORMAT_GRAY8,
       UVC_FRAME_FORMAT_GRAY16, UVC_FRAME_FORMAT_NV12, UVC_FRAME_FORMAT_P010,
       UVC_FRAME_FORMAT_BGR, UVC_FRAME_FORMAT_RGB})
    FMT(UVC_FRAME_FORMAT_YUYV,
      {'Y',  'U',  'Y',  '2', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_UYVY,
      {'U',  'Y',  'V',  'Y', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_GRAY8,
      {'Y',  '8',  '0',  '0', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_GRAY16,
      {'Y',  '1',  '6',  ' ', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_NV12,
      {'N',  'V',  '1',  '2', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_P010,
      {'P',  '0',  '1',  '0', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_BGR,
      {0x7d, 0xeb, 0x36, 0xe4, 0x4f, 0x52, 0xce, 0x11, 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70})
    FMT(UVC_FRAME_FORMAT_RGB,
        {0x7e, 0xeb, 0x36, 0xe4, 0x4f, 0x52, 0xce, 0x11, 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70})
    FMT(UVC_FRAME_FORMAT_BY8,
      {'B',  'Y',  '8',  ' ', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_BA81,
      {'B',  'A',  '8',  '1', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_SGRBG8,
      {'G',  'R',  'B',  'G', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_SGBRG8,
      {'G',  'B',  'R',  'G', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_SRGGB8,
      {'R',  'G',  'G',  'B', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    FMT(UVC_FRAME_FORMAT_SBGGR8,
      {'B',  'G',  'G',  'R', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})
    ABS_FMT(UVC_FRAME_FORMAT_COMPRESSED, 2,
      {UVC_FRAME_FORMAT_MJPEG, UVC_FRAME_FORMAT_H264})
    FMT(UVC_FRAME_FORMAT_MJPEG,
      {'M',  'J',  'P',  'G'})
    FMT(UVC_FRAME_FORMAT_H264,
      {'H',  '2',  '6',  '4', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71})

    default:
      return NULL;
  }

  #undef ABS_FMT
  #undef FMT
}

static uint8_t _uvc_frame_format_matches_guid(enum uvc_frame_format fmt, uint8_t guid[16]) {
  struct format_table_entry *format;
  int child_idx;

  format = _get_format_entry(fmt);
  if (!format)
    return 0;

  if (!format->abstract_fmt && !memcmp(guid, format->guid, 16))
    return 1;

  for (child_idx = 0; child_idx < format->children_count; child_idx++) {
    if (_uvc_frame_format_matches_guid(format->children[child_idx], guid))
      return 1;
  }

  return 0;
}

static enum uvc_frame_format uvc_frame_format_for_guid(uint8_t guid[16]) {
  struct format_table_entry *format;
  enum uvc_frame_format fmt;

  for (fmt = 0; fmt < UVC_FRAME_FORMAT_COUNT; ++fmt) {
    format = _get_format_entry(fmt);
    if (!format || format->abstract_fmt)
      continue;
    if (!memcmp(format->guid, guid, 16))
      return format->format;
  }

  return UVC_FRAME_FORMAT_UNKNOWN;
}

/** @internal
 * Run a streaming control query
 * @param[in] devh UVC device
 * @param[in,out] ctrl Control block
 * @param[in] probe Whether this is a probe query or a commit query
 * @param[in] req Query type
 */
uvc_error_t uvc_query_stream_ctrl(
    uvc_device_handle_t *devh,
    uvc_stream_ctrl_t *ctrl,
    uint8_t probe,
    enum uvc_req_code req) {
  uint8_t buf[34];
  size_t len;
  uvc_error_t err;

  memset(buf, 0, sizeof(buf));

  if (devh->info->ctrl_if.bcdUVC >= 0x0110)
    len = 34;
  else
    len = 26;

  /* prepare for a SET transfer */
  if (req == UVC_SET_CUR) {
    SHORT_TO_SW(ctrl->bmHint, buf);
    buf[2] = ctrl->bFormatIndex;
    buf[3] = ctrl->bFrameIndex;
    INT_TO_DW(ctrl->dwFrameInterval, buf + 4);
    SHORT_TO_SW(ctrl->wKeyFrameRate, buf + 8);
    SHORT_TO_SW(ctrl->wPFrameRate, buf + 10);
    SHORT_TO_SW(ctrl->wCompQuality, buf + 12);
    SHORT_TO_SW(ctrl->wCompWindowSize, buf + 14);
    SHORT_TO_SW(ctrl->wDelay, buf + 16);
    INT_TO_DW(ctrl->dwMaxVideoFrameSize, buf + 18);
    INT_TO_DW(ctrl->dwMaxPayloadTransferSize, buf + 22);

    if (len == 34) {
      INT_TO_DW ( ctrl->dwClockFrequency, buf + 26 );
      buf[30] = ctrl->bmFramingInfo;
      buf[31] = ctrl->bPreferredVersion;
      buf[32] = ctrl->bMinVersion;
      buf[33] = ctrl->bMaxVersion;
      /** @todo support UVC 1.1 */
    }
  }

  /* do the transfer */
  err = libusb_control_transfer(
      devh->usb_devh,
      req == UVC_SET_CUR ? 0x21 : 0xA1,
      req,
      probe ? (UVC_VS_PROBE_CONTROL << 8) : (UVC_VS_COMMIT_CONTROL << 8),
      ctrl->bInterfaceNumber,
      buf, len, UVC_CTRL_STREAMING_TIMEOUT_MS
  );

  if (err <= 0) {
    return err;
  }

  /* now decode following a GET transfer */
  if (req != UVC_SET_CUR) {
    ctrl->bmHint = SW_TO_SHORT(buf);
    ctrl->bFormatIndex = buf[2];
    ctrl->bFrameIndex = buf[3];
    ctrl->dwFrameInterval = DW_TO_INT(buf + 4);
    ctrl->wKeyFrameRate = SW_TO_SHORT(buf + 8);
    ctrl->wPFrameRate = SW_TO_SHORT(buf + 10);
    ctrl->wCompQuality = SW_TO_SHORT(buf + 12);
    ctrl->wCompWindowSize = SW_TO_SHORT(buf + 14);
    ctrl->wDelay = SW_TO_SHORT(buf + 16);
    ctrl->dwMaxVideoFrameSize = DW_TO_INT(buf + 18);
    ctrl->dwMaxPayloadTransferSize = DW_TO_INT(buf + 22);

    if (len == 34) {
      ctrl->dwClockFrequency = DW_TO_INT ( buf + 26 );
      ctrl->bmFramingInfo = buf[30];
      ctrl->bPreferredVersion = buf[31];
      ctrl->bMinVersion = buf[32];
      ctrl->bMaxVersion = buf[33];
      /** @todo support UVC 1.1 */
    }
    else
      ctrl->dwClockFrequency = devh->info->ctrl_if.dwClockFrequency;

    /* fix up block for cameras that fail to set dwMax* */
    if (ctrl->dwMaxVideoFrameSize == 0) {
      uvc_frame_desc_t *frame = uvc_find_frame_desc(devh, ctrl->bFormatIndex, ctrl->bFrameIndex);

      if (frame) {
        ctrl->dwMaxVideoFrameSize = frame->dwMaxVideoFrameBufferSize;
      }
    }
  }

  return UVC_SUCCESS;
}

/** @internal
 * Run a streaming control query
 * @param[in] devh UVC device
 * @param[in,out] ctrl Control block
 * @param[in] probe Whether this is a probe query or a commit query
 * @param[in] req Query type
 */
uvc_error_t uvc_query_still_ctrl(
  uvc_device_handle_t *devh,
  uvc_still_ctrl_t *still_ctrl,
  uint8_t probe,
  enum uvc_req_code req) {

  uint8_t buf[11];
  const size_t len = 11;
  uvc_error_t err;

  memset(buf, 0, sizeof(buf));

  if (req == UVC_SET_CUR) {
    /* prepare for a SET transfer */
    buf[0] = still_ctrl->bFormatIndex;
    buf[1] = still_ctrl->bFrameIndex;
    buf[2] = still_ctrl->bCompressionIndex;
    INT_TO_DW(still_ctrl->dwMaxVideoFrameSize, buf + 3);
    INT_TO_DW(still_ctrl->dwMaxPayloadTransferSize, buf + 7);
  }

  /* do the transfer */
  err = libusb_control_transfer(
      devh->usb_devh,
      req == UVC_SET_CUR ? 0x21 : 0xA1,
      req,
      probe ? (UVC_VS_STILL_PROBE_CONTROL << 8) : (UVC_VS_STILL_COMMIT_CONTROL << 8),
      still_ctrl->bInterfaceNumber,
      buf, len, UVC_CTRL_STREAMING_TIMEOUT_MS
  );

  if (err <= 0) {
    return err;
  }

  /* now decode following a GET transfer */
  if (req != UVC_SET_CUR) {
    still_ctrl->bFormatIndex = buf[0];
    still_ctrl->bFrameIndex = buf[1];
    still_ctrl->bCompressionIndex = buf[2];
    still_ctrl->dwMaxVideoFrameSize = DW_TO_INT(buf + 3);
    still_ctrl->dwMaxPayloadTransferSize = DW_TO_INT(buf + 7);
  }

  return UVC_SUCCESS;
}

/** Initiate a method 2 (in stream) still capture
 * @ingroup streaming
 *
 * @param[in] devh Device handle
 * @param[in] still_ctrl Still capture control block
 */
uvc_error_t uvc_trigger_still(
    uvc_device_handle_t *devh,
    uvc_still_ctrl_t *still_ctrl) {
  uvc_stream_handle_t* stream;
  uvc_streaming_interface_t* stream_if;
  uint8_t buf;
  uvc_error_t err;

  /* Stream must be running for method 2 to work */
  stream = _uvc_get_stream_by_interface(devh, still_ctrl->bInterfaceNumber);
  if (!stream || !stream->running)
    return UVC_ERROR_NOT_SUPPORTED;

  /* Only method 2 is supported */
  stream_if = _uvc_get_stream_if(devh, still_ctrl->bInterfaceNumber);
  if(!stream_if || stream_if->bStillCaptureMethod != 2)
      return UVC_ERROR_NOT_SUPPORTED;

  /* prepare for a SET transfer */
  buf = 1;

  /* do the transfer */
  err = libusb_control_transfer(
      devh->usb_devh,
      0x21, //type set
      UVC_SET_CUR,
      (UVC_VS_STILL_IMAGE_TRIGGER_CONTROL << 8),
      still_ctrl->bInterfaceNumber,
      &buf, 1, UVC_CTRL_STREAMING_TIMEOUT_MS);

  if (err <= 0) {
    return err;
  }

  return UVC_SUCCESS;
}

/** @brief Reconfigure stream with a new stream format.
 * @ingroup streaming
 *
 * This may be executed whether or not the stream is running.
 *
 * @param[in] strmh Stream handle
 * @param[in] ctrl Control block, processed using {uvc_probe_stream_ctrl} or
 *             {uvc_get_stream_ctrl_format_size}
 */
uvc_error_t uvc_stream_ctrl(uvc_stream_handle_t *strmh, uvc_stream_ctrl_t *ctrl) {
  uvc_error_t ret;

  if (strmh->stream_if->bInterfaceNumber != ctrl->bInterfaceNumber)
    return UVC_ERROR_INVALID_PARAM;

  /* @todo Allow the stream to be modified without restarting the stream */
  if (strmh->running)
    return UVC_ERROR_BUSY;

  ret = uvc_query_stream_ctrl(strmh->devh, ctrl, 0, UVC_SET_CUR);
  if (ret != UVC_SUCCESS)
    return ret;

  strmh->cur_ctrl = *ctrl;
  return UVC_SUCCESS;
}

/** @internal
 * @brief Find the descriptor for a specific frame configuration
 * @param stream_if Stream interface
 * @param format_id Index of format class descriptor
 * @param frame_id Index of frame descriptor
 */
static uvc_frame_desc_t *_uvc_find_frame_desc_stream_if(uvc_streaming_interface_t *stream_if,
    uint16_t format_id, uint16_t frame_id) {
 
  uvc_format_desc_t *format = NULL;
  uvc_frame_desc_t *frame = NULL;

  DL_FOREACH(stream_if->format_descs, format) {
    if (format->bFormatIndex == format_id) {
      DL_FOREACH(format->frame_descs, frame) {
        if (frame->bFrameIndex == frame_id)
          return frame;
      }
    }
  }

  return NULL;
}

uvc_frame_desc_t *uvc_find_frame_desc_stream(uvc_stream_handle_t *strmh,
    uint16_t format_id, uint16_t frame_id) {
  return _uvc_find_frame_desc_stream_if(strmh->stream_if, format_id, frame_id);
}

/** @internal
 * @brief Find the descriptor for a specific frame configuration
 * @param devh UVC device
 * @param format_id Index of format class descriptor
 * @param frame_id Index of frame descriptor
 */
uvc_frame_desc_t *uvc_find_frame_desc(uvc_device_handle_t *devh,
    uint16_t format_id, uint16_t frame_id) {
 
  uvc_streaming_interface_t *stream_if;
  uvc_frame_desc_t *frame;

  DL_FOREACH(devh->info->stream_ifs, stream_if) {
    frame = _uvc_find_frame_desc_stream_if(stream_if, format_id, frame_id);
    if (frame)
      return frame;
  }

  return NULL;
}

static uint8_t _uvc_frame_desc_is_compressed(uvc_frame_desc_t *frame) {
  enum uvc_frame_format frame_format;

  if (!frame || !frame->parent)
    return 0;

  frame_format = uvc_frame_format_for_guid(frame->parent->guidFormat);
  return frame_format == UVC_FRAME_FORMAT_MJPEG ||
         frame_format == UVC_FRAME_FORMAT_H264;
}

static void _uvc_fixup_compressed_frame_size(uvc_stream_ctrl_t *ctrl,
                                             uvc_frame_desc_t *frame) {
  if (!_uvc_frame_desc_is_compressed(frame) ||
      frame->dwMaxVideoFrameBufferSize == 0 ||
      ctrl->dwMaxVideoFrameSize >= frame->dwMaxVideoFrameBufferSize)
    return;

  UVC_STREAM_LOGW("using descriptor frame max %" PRIu32
                  " instead of probe frame max %" PRIu32 "\n",
                  frame->dwMaxVideoFrameBufferSize,
                  ctrl->dwMaxVideoFrameSize);
  ctrl->dwMaxVideoFrameSize = frame->dwMaxVideoFrameBufferSize;
}

/** Get a negotiated streaming control block for some common parameters.
 * @ingroup streaming
 *
 * @param[in] devh Device handle
 * @param[in,out] ctrl Control block
 * @param[in] format_class Type of streaming format
 * @param[in] width Desired frame width
 * @param[in] height Desired frame height
 * @param[in] fps Frame rate, frames per second
 */
uvc_error_t uvc_get_stream_ctrl_format_size(
    uvc_device_handle_t *devh,
    uvc_stream_ctrl_t *ctrl,
    enum uvc_frame_format cf,
    int width, int height,
    int fps) {
  uvc_streaming_interface_t *stream_if;

  /* find a matching frame descriptor and interval */
  DL_FOREACH(devh->info->stream_ifs, stream_if) {
    uvc_format_desc_t *format;

    DL_FOREACH(stream_if->format_descs, format) {
      uvc_frame_desc_t *frame;

      if (!_uvc_frame_format_matches_guid(cf, format->guidFormat))
        continue;

      DL_FOREACH(format->frame_descs, frame) {
        if (frame->wWidth != width || frame->wHeight != height)
          continue;

        uint32_t *interval;

        ctrl->bInterfaceNumber = stream_if->bInterfaceNumber;
        UVC_DEBUG("claiming streaming interface %d", stream_if->bInterfaceNumber );
        uvc_claim_if(devh, ctrl->bInterfaceNumber);
        /* get the max values */
        uvc_query_stream_ctrl( devh, ctrl, 1, UVC_GET_MAX);

        if (frame->intervals) {
          for (interval = frame->intervals; *interval; ++interval) {
            // allow a fps rate of zero to mean "accept first rate available"
            if (10000000 / *interval == (unsigned int) fps || fps == 0) {

              ctrl->bmHint = (1 << 0); /* don't negotiate interval */
              ctrl->bFormatIndex = format->bFormatIndex;
              ctrl->bFrameIndex = frame->bFrameIndex;
              ctrl->dwFrameInterval = *interval;

              goto found;
            }
          }
        } else {
          uint32_t interval_100ns = 10000000 / fps;
          uint32_t interval_offset = interval_100ns - frame->dwMinFrameInterval;

          if (interval_100ns >= frame->dwMinFrameInterval
              && interval_100ns <= frame->dwMaxFrameInterval
              && !(interval_offset
                   && (interval_offset % frame->dwFrameIntervalStep))) {

            ctrl->bmHint = (1 << 0);
            ctrl->bFormatIndex = format->bFormatIndex;
            ctrl->bFrameIndex = frame->bFrameIndex;
            ctrl->dwFrameInterval = interval_100ns;

            goto found;
          }
        }
      }
    }
  }

  return UVC_ERROR_INVALID_MODE;

found:
  return uvc_probe_stream_ctrl(devh, ctrl);
}

/** Get a negotiated still control block for some common parameters.
 * @ingroup streaming
 *
 * @param[in] devh Device handle
 * @param[in] ctrl Control block
 * @param[in, out] still_ctrl Still capture control block
 * @param[in] width Desired frame width
 * @param[in] height Desired frame height
 */
uvc_error_t uvc_get_still_ctrl_format_size(
    uvc_device_handle_t *devh,
    uvc_stream_ctrl_t *ctrl,
    uvc_still_ctrl_t *still_ctrl,
    int width, int height) {
  uvc_streaming_interface_t *stream_if;
  uvc_still_frame_desc_t *still;
  uvc_format_desc_t *format;
  uvc_still_frame_res_t *sizePattern;

  stream_if = _uvc_get_stream_if(devh, ctrl->bInterfaceNumber);

  /* Only method 2 is supported */
  if(!stream_if || stream_if->bStillCaptureMethod != 2)
    return UVC_ERROR_NOT_SUPPORTED;

  DL_FOREACH(stream_if->format_descs, format) {

    if (ctrl->bFormatIndex != format->bFormatIndex)
      continue;

    /* get the max values */
    uvc_query_still_ctrl(devh, still_ctrl, 1, UVC_GET_MAX);

    //look for still format
    DL_FOREACH(format->still_frame_desc, still) {
      DL_FOREACH(still->imageSizePatterns, sizePattern) {

        if (sizePattern->wWidth != width || sizePattern->wHeight != height)
          continue;

        still_ctrl->bInterfaceNumber = ctrl->bInterfaceNumber;
        still_ctrl->bFormatIndex = format->bFormatIndex;
        still_ctrl->bFrameIndex = sizePattern->bResolutionIndex;
        still_ctrl->bCompressionIndex = 0; //TODO support compression index
        goto found;
      }
    }
  }

  return UVC_ERROR_INVALID_MODE;

  found:
    return uvc_probe_still_ctrl(devh, still_ctrl);
}

static int _uvc_stream_params_negotiated(
  uvc_stream_ctrl_t *required,
  uvc_stream_ctrl_t *actual) {
    return required->bFormatIndex == actual->bFormatIndex &&
    required->bFrameIndex == actual->bFrameIndex &&
    required->dwMaxPayloadTransferSize >= actual->dwMaxPayloadTransferSize;
}

/** @internal
 * Negotiate streaming parameters with the device
 *
 * @param[in] devh UVC device
 * @param[in,out] ctrl Control block
 */
uvc_error_t uvc_probe_stream_ctrl(
    uvc_device_handle_t *devh,
    uvc_stream_ctrl_t *ctrl) {
  uvc_stream_ctrl_t required_ctrl = *ctrl;
  uvc_error_t ret;

  ret = uvc_query_stream_ctrl(devh, ctrl, 1, UVC_SET_CUR);
  if (ret != UVC_SUCCESS)
    return ret;

  ret = uvc_query_stream_ctrl(devh, ctrl, 1, UVC_GET_CUR);
  if (ret != UVC_SUCCESS)
    return ret;

  _uvc_fixup_compressed_frame_size(ctrl,
      uvc_find_frame_desc(devh, ctrl->bFormatIndex, ctrl->bFrameIndex));

#if 0 // hichip note: some camera sensor may return false
  if(!_uvc_stream_params_negotiated(&required_ctrl, ctrl)) {
    UVC_DEBUG("Unable to negotiate streaming format");
    return UVC_ERROR_INVALID_MODE;
  }
#endif

  return UVC_SUCCESS;
}

/** @internal
 * Negotiate still parameters with the device
 *
 * @param[in] devh UVC device
 * @param[in,out] still_ctrl Still capture control block
 */
uvc_error_t uvc_probe_still_ctrl(
    uvc_device_handle_t *devh,
    uvc_still_ctrl_t *still_ctrl) {

  int res = uvc_query_still_ctrl(
    devh, still_ctrl, 1, UVC_SET_CUR
  );

  if(res == UVC_SUCCESS) {
    res = uvc_query_still_ctrl(
      devh, still_ctrl, 1, UVC_GET_CUR
    );

    if(res == UVC_SUCCESS) {
      res = uvc_query_still_ctrl(
        devh, still_ctrl, 0, UVC_SET_CUR
      );
    }
  }

  return res;
}

/** @internal
 * @brief Swap the working buffer with the presented buffer and notify consumers
 */
static size_t _uvc_expected_frame_size(uvc_stream_handle_t *strmh) {
  uvc_frame_desc_t *frame_desc;
  size_t width;
  size_t height;
  size_t pixels;

  frame_desc = uvc_find_frame_desc_stream(strmh, strmh->cur_ctrl.bFormatIndex,
                                           strmh->cur_ctrl.bFrameIndex);
  if (!frame_desc)
    return 0;

  width = frame_desc->wWidth;
  height = frame_desc->wHeight;
  pixels = width * height;

  switch (strmh->frame_format) {
  case UVC_FRAME_FORMAT_YUYV:
  case UVC_FRAME_FORMAT_UYVY:
  case UVC_FRAME_FORMAT_GRAY16:
    return pixels * 2;
  case UVC_FRAME_FORMAT_GRAY8:
  case UVC_FRAME_FORMAT_BY8:
  case UVC_FRAME_FORMAT_BA81:
  case UVC_FRAME_FORMAT_SGRBG8:
  case UVC_FRAME_FORMAT_SGBRG8:
  case UVC_FRAME_FORMAT_SRGGB8:
  case UVC_FRAME_FORMAT_SBGGR8:
    return pixels;
  case UVC_FRAME_FORMAT_NV12:
    return pixels + ((width + 1) / 2) * ((height + 1) / 2) * 2;
  case UVC_FRAME_FORMAT_P010:
    return pixels * 2 + ((width + 1) / 2) * ((height + 1) / 2) * 4;
  case UVC_FRAME_FORMAT_BGR:
  case UVC_FRAME_FORMAT_RGB:
    return pixels * 3;
  case UVC_FRAME_FORMAT_MJPEG:
  case UVC_FRAME_FORMAT_H264:
  default:
    return 0;
  }
}

static size_t _uvc_required_iso_packet_size(uvc_stream_handle_t *strmh) {
  size_t frame_bytes = _uvc_expected_frame_size(strmh);
  uint32_t interval = strmh->cur_ctrl.dwFrameInterval;
  uint64_t required;

  if (!frame_bytes || !interval)
    return 0;

  /* dwFrameInterval is in 100 ns units. One USB HS microframe is 125 us. */
  required = ((uint64_t)frame_bytes * 1250U + interval - 1) / interval;
  required += 64U; /* UVC payload header and scheduling margin. */

  return (size_t)required;
}

static void _uvc_reset_current_frame(uvc_stream_handle_t *strmh) {
  strmh->got_bytes = 0;
  strmh->meta_got_bytes = 0;
  strmh->last_scr = 0;
  strmh->pts = 0;
  strmh->stats.frame_corrupt = 0;
  strmh->bulk_payload_continuation = 0;
  strmh->bulk_payload_eof = 0;
  strmh->bulk_payload_bytes = 0;
}

static void _uvc_discard_current_frame(uvc_stream_handle_t *strmh) {
  pthread_mutex_lock(&strmh->cb_mutex);
  strmh->stats.frames_discarded++;
  if (strmh->stats.debug_frame_prints < 20) {
    UVC_STREAM_LOGW("discard frame seq=%" PRIu32 " format=%d got=%lu corrupt=%u "
                    "completed=%" PRIu64 " discarded=%" PRIu64 "\n",
                    strmh->seq, strmh->frame_format, (unsigned long)strmh->got_bytes,
                    strmh->stats.frame_corrupt, strmh->stats.frames_completed,
                    strmh->stats.frames_discarded);
    strmh->stats.debug_frame_prints++;
  }
  _uvc_reset_current_frame(strmh);
  strmh->seq++;
  pthread_mutex_unlock(&strmh->cb_mutex);
}

static void _uvc_print_stream_stats(uvc_stream_handle_t *strmh) {
  int i;

  UVC_STREAM_LOGI("stream stats: completed=%" PRIu64 " discarded=%" PRIu64
                  " corrupt_published=%" PRIu64 " copy_errors=%" PRIu64
                  " fid_changes=%" PRIu64
                  " eof=%" PRIu64 "\n",
                  strmh->stats.frames_completed, strmh->stats.frames_discarded,
                  strmh->stats.frames_corrupt_published,
                  strmh->stats.frame_copy_errors, strmh->stats.fid_changes,
                  strmh->stats.eof_count);
  UVC_STREAM_LOGI("usb stats: iso_packets=%" PRIu64 " iso_errors=%" PRIu64
                  " zero_packets=%" PRIu64 " bytes=%" PRIu64
                  " unknown_status=%" PRIu64 "\n",
                  strmh->stats.iso_packets, strmh->stats.iso_packet_errors,
                  strmh->stats.zero_length_packets, strmh->stats.bytes_received,
                  strmh->stats.iso_packet_unknown_status);
  UVC_STREAM_LOGI("transfer stats: bulk=%" PRIu64 " errors=%" PRIu64
                  " resubmits=%" PRIu64 " submit_failures=%" PRIu64
                  " unknown_status=%" PRIu64 "\n",
                  strmh->stats.bulk_transfers, strmh->stats.transfer_errors,
                  strmh->stats.transfer_resubmits,
                  strmh->stats.transfer_submit_failures,
                  strmh->stats.transfer_unknown_status);

  for (i = 0; i <= LIBUSB_TRANSFER_OVERFLOW; i++) {
    if (strmh->stats.iso_packet_status[i])
      UVC_STREAM_LOGI("iso status[%d]=%" PRIu64 "\n", i,
                      strmh->stats.iso_packet_status[i]);
    if (strmh->stats.transfer_status[i])
      UVC_STREAM_LOGI("transfer status[%d]=%" PRIu64 "\n", i,
                      strmh->stats.transfer_status[i]);
  }
}

void _uvc_swap_buffers(uvc_stream_handle_t *strmh) {
  uint8_t *tmp_buf;
  size_t tmp_size;
  size_t expected_bytes = _uvc_expected_frame_size(strmh);

  pthread_mutex_lock(&strmh->cb_mutex);

  if ((strmh->frame_format == UVC_FRAME_FORMAT_MJPEG ||
       strmh->frame_format == UVC_FRAME_FORMAT_H264) &&
      strmh->stats.frame_corrupt) {
    strmh->stats.frames_discarded++;
    if (strmh->stats.debug_frame_prints < 20) {
      UVC_STREAM_LOGW("drop corrupt compressed frame seq=%" PRIu32 " got=%lu "
                      "iso_err=%" PRIu64 " zero=%" PRIu64 "\n",
                      strmh->seq, (unsigned long)strmh->got_bytes,
                      strmh->stats.iso_packet_errors,
                      strmh->stats.zero_length_packets);
      strmh->stats.debug_frame_prints++;
    }
    _uvc_reset_current_frame(strmh);
    strmh->seq++;
    pthread_mutex_unlock(&strmh->cb_mutex);
    return;
  }

  if (expected_bytes && strmh->got_bytes != expected_bytes) {
    strmh->stats.frames_discarded++;
    if (strmh->stats.debug_frame_prints < 20) {
      UVC_STREAM_LOGW("drop size-mismatch frame seq=%" PRIu32 " format=%d got=%lu "
                      "expected=%lu corrupt=%u iso_err=%" PRIu64 " zero=%" PRIu64 "\n",
                      strmh->seq, strmh->frame_format, (unsigned long)strmh->got_bytes,
                      (unsigned long)expected_bytes, strmh->stats.frame_corrupt,
                      strmh->stats.iso_packet_errors,
                      strmh->stats.zero_length_packets);
      strmh->stats.debug_frame_prints++;
    }
    _uvc_reset_current_frame(strmh);
    strmh->seq++;
    pthread_mutex_unlock(&strmh->cb_mutex);
    return;
  }

  if (expected_bytes && strmh->stats.frame_corrupt) {
    strmh->stats.frames_corrupt_published++;
    if (strmh->stats.debug_frame_prints < 20) {
      UVC_STREAM_LOGW("publish corrupt fixed-size frame seq=%" PRIu32 " format=%d "
                      "bytes=%lu iso_err=%" PRIu64 " zero=%" PRIu64 "\n",
                      strmh->seq, strmh->frame_format, (unsigned long)strmh->got_bytes,
                      strmh->stats.iso_packet_errors,
                      strmh->stats.zero_length_packets);
      strmh->stats.debug_frame_prints++;
    }
  }

  (void)clock_gettime(CLOCK_MONOTONIC, &strmh->capture_time_finished);

  /* swap the buffers */
  tmp_buf = strmh->holdbuf;
  tmp_size = strmh->holdbuf_size;
  strmh->hold_bytes = strmh->got_bytes;
  strmh->holdbuf = strmh->outbuf;
  strmh->holdbuf_size = strmh->outbuf_size;
  strmh->outbuf = tmp_buf;
  strmh->outbuf_size = tmp_size;
  strmh->hold_last_scr = strmh->last_scr;
  strmh->hold_pts = strmh->pts;
  strmh->hold_seq = strmh->seq;
  strmh->stats.frames_completed++;
  
  /* swap metadata buffer */
  tmp_buf = strmh->meta_holdbuf;
  strmh->meta_holdbuf = strmh->meta_outbuf;
  strmh->meta_outbuf = tmp_buf;
  strmh->meta_hold_bytes = strmh->meta_got_bytes;

  pthread_cond_broadcast(&strmh->cb_cond);

  strmh->seq++;
  _uvc_reset_current_frame(strmh);
  pthread_mutex_unlock(&strmh->cb_mutex);
}

static size_t _uvc_align_up_size(size_t value, size_t alignment) {
  size_t remainder;

  if (!alignment)
    return value;

  remainder = value % alignment;
  if (!remainder)
    return value;
  if (value > SIZE_MAX - (alignment - remainder))
    return SIZE_MAX;

  return value + (alignment - remainder);
}

static int _uvc_ensure_outbuf_size(uvc_stream_handle_t *strmh,
                                   size_t required) {
  uint8_t *new_buf;
  size_t new_size;

  if (required <= strmh->outbuf_size)
    return 0;
  if (required > UVC_COMPRESSED_FRAME_MAX_BYTES)
    return -1;

  new_size = required;
  if (new_size <= SIZE_MAX - UVC_COMPRESSED_FRAME_GROW_MARGIN)
    new_size += UVC_COMPRESSED_FRAME_GROW_MARGIN;
  new_size = _uvc_align_up_size(new_size, UVC_COMPRESSED_FRAME_GROW_ALIGN);
  if (new_size < required || new_size > UVC_COMPRESSED_FRAME_MAX_BYTES)
    new_size = required;

  new_buf = realloc(strmh->outbuf, new_size);
  if (!new_buf)
    return -1;

  strmh->outbuf = new_buf;
  strmh->outbuf_size = new_size;
  return 0;
}

static void _uvc_append_frame_data(uvc_stream_handle_t *strmh,
                                   uint8_t *data,
                                   size_t data_len) {
  size_t required_size;

  if (data_len == 0)
    return;

  if (!strmh->outbuf || !data || data_len > SIZE_MAX - strmh->got_bytes) {
    strmh->stats.frame_corrupt = 1;
    _uvc_discard_current_frame(strmh);
    return;
  }

  required_size = strmh->got_bytes + data_len;
  if (required_size > strmh->outbuf_size) {
    if (_uvc_frame_desc_is_compressed(uvc_find_frame_desc_stream(
            strmh, strmh->cur_ctrl.bFormatIndex,
            strmh->cur_ctrl.bFrameIndex))) {
      if (_uvc_ensure_outbuf_size(strmh, required_size) != 0) {
        UVC_STREAM_LOGE("frame buffer growth failed: required=%lu capacity=%lu\n",
                        (unsigned long)required_size,
                        (unsigned long)strmh->outbuf_size);
        strmh->stats.frame_corrupt = 1;
        _uvc_discard_current_frame(strmh);
        return;
      }
    } else {
      if (strmh->got_bytes >= strmh->outbuf_size) {
        strmh->stats.frame_corrupt = 1;
        return;
      }
      data_len = strmh->outbuf_size - strmh->got_bytes;
      strmh->stats.frame_corrupt = 1;
    }
  }

  memcpy(strmh->outbuf + strmh->got_bytes, data, data_len);
  strmh->got_bytes += data_len;
}

static void _uvc_finish_bulk_payload(uvc_stream_handle_t *strmh) {
  uint8_t eof = strmh->bulk_payload_eof;

  strmh->bulk_payload_continuation = 0;
  strmh->bulk_payload_eof = 0;
  strmh->bulk_payload_bytes = 0;

  if (eof)
    _uvc_swap_buffers(strmh);
}

static int _uvc_mjpeg_frame_is_complete(uvc_stream_handle_t *strmh) {
  size_t offset;
  size_t tail_start;

  if (!strmh || !strmh->outbuf || strmh->got_bytes < 4)
    return 0;
  if (strmh->outbuf[0] != 0xff || strmh->outbuf[1] != 0xd8)
    return 0;

  /* Some cameras append a small amount of padding after JPEG EOI. */
  tail_start = strmh->got_bytes > 64 ? strmh->got_bytes - 64 : 2;
  for (offset = strmh->got_bytes; offset > tail_start + 1; offset--) {
    if (strmh->outbuf[offset - 2] == 0xff &&
        strmh->outbuf[offset - 1] == 0xd9)
      return 1;
  }

  return 0;
}

/** @internal
 * @brief Process a payload transfer
 * 
 * Processes stream, places frames into buffer, signals listeners
 * (such as user callback thread and any polling thread) on new frame
 *
 * @param payload Contents of the payload transfer, either a packet (isochronous) or a full
 * transfer (bulk mode)
 * @param payload_len Length of the payload transfer
 */
void _uvc_process_payload(uvc_stream_handle_t *strmh,
                          uint8_t *payload,
                          size_t payload_len,
                          int bulk_transfer_filled) {
  size_t header_len;
  uint8_t header_info;
  size_t data_len;

  /* magic numbers for identifying header packets from some iSight cameras */
  static uint8_t isight_tag[] = {
    0x11, 0x22, 0x33, 0x44,
    0xde, 0xad, 0xbe, 0xef, 0xde, 0xad, 0xfa, 0xce
  };

  /* A zero-length Bulk completion terminates a payload whose byte count was
   * an exact multiple of the host request size. */
  if (payload_len == 0) {
    if (strmh->bulk_payload_continuation)
      _uvc_finish_bulk_payload(strmh);
    return;
  }

  if (strmh->bulk_payload_continuation) {
    size_t payload_max = strmh->cur_ctrl.dwMaxPayloadTransferSize;

    _uvc_append_frame_data(strmh, payload, payload_len);
    if (payload_len > SIZE_MAX - strmh->bulk_payload_bytes) {
      strmh->stats.frame_corrupt = 1;
      _uvc_discard_current_frame(strmh);
      return;
    }
    strmh->bulk_payload_bytes += payload_len;

    if (!bulk_transfer_filled ||
        (payload_max && strmh->bulk_payload_bytes >= payload_max))
      _uvc_finish_bulk_payload(strmh);
    return;
  }

  /* Certain iSight cameras have strange behavior: They send header
   * information in a packet with no image data, and then the following
   * packets have only image data, with no more headers until the next frame.
   *
   * The iSight header: len(1), flags(1 or 2), 0x11223344(4),
   * 0xdeadbeefdeadface(8), ??(16)
   */

  if (strmh->devh->is_isight &&
      (payload_len < 14 || memcmp(isight_tag, payload + 2, sizeof(isight_tag))) &&
      (payload_len < 15 || memcmp(isight_tag, payload + 3, sizeof(isight_tag)))) {
    /* The payload transfer doesn't have any iSight magic, so it's all image data */
    header_len = 0;
    data_len = payload_len;
  } else {
    header_len = payload[0];

    if (header_len > payload_len) {
      strmh->stats.frame_corrupt = 1;
      if (strmh->stats.debug_frame_prints < 20) {
        UVC_STREAM_LOGW("corrupt payload header seq=%" PRIu32 " header_len=%lu "
                        "payload_len=%lu got=%lu\n",
                        strmh->seq, (unsigned long)header_len,
                        (unsigned long)payload_len, (unsigned long)strmh->got_bytes);
        strmh->stats.debug_frame_prints++;
      }
      return;
    }

    if (strmh->devh->is_isight)
      data_len = 0;
    else
      data_len = payload_len - header_len;
  }

  if (header_len < 2) {
    header_info = 0;
  } else {
    /** @todo we should be checking the end-of-header bit */
    size_t variable_offset = 2;

    header_info = payload[1];

    if (header_info & 0x40) {
      strmh->stats.frame_corrupt = 1;
      if (strmh->stats.debug_frame_prints < 20) {
        UVC_STREAM_LOGW("payload error bit seq=%" PRIu32 " hdr=0x%02x got=%lu "
                        "payload_len=%lu\n",
                        strmh->seq, header_info, (unsigned long)strmh->got_bytes,
                        (unsigned long)payload_len);
        strmh->stats.debug_frame_prints++;
      }
      return;
    }

    if (strmh->stats.fid_seen && strmh->fid != (header_info & UVC_STREAM_FID))
      strmh->stats.fid_changes++;
    strmh->stats.fid_seen = 1;

    if (header_info & UVC_STREAM_EOF)
      strmh->stats.eof_count++;

    if (strmh->fid != (header_info & UVC_STREAM_FID) && strmh->got_bytes != 0) {
      /* The frame ID bit was flipped, but we have image data sitting
         around from prior transfers. This means the camera didn't send
         an EOF for the last transfer of the previous frame. */
      if (strmh->frame_format == UVC_FRAME_FORMAT_MJPEG &&
          _uvc_mjpeg_frame_is_complete(strmh)) {
        if (strmh->stats.debug_frame_prints < 20) {
          UVC_STREAM_LOGD("complete MJPEG frame on FID boundary seq=%" PRIu32
                          " bytes=%lu\n",
                          strmh->seq, (unsigned long)strmh->got_bytes);
          strmh->stats.debug_frame_prints++;
        }
        _uvc_swap_buffers(strmh);
      } else if (strmh->frame_format == UVC_FRAME_FORMAT_MJPEG ||
                 strmh->frame_format == UVC_FRAME_FORMAT_H264) {
        _uvc_discard_current_frame(strmh);
      } else {
        _uvc_swap_buffers(strmh);
      }
    }

    strmh->fid = header_info & UVC_STREAM_FID;

    if (header_info & (1 << 2)) {
      strmh->pts = DW_TO_INT(payload + variable_offset);
      variable_offset += 4;
    }

    if (header_info & (1 << 3)) {
      /** @todo read the SOF token counter */
      strmh->last_scr = DW_TO_INT(payload + variable_offset);
      variable_offset += 6;
    }

    if (header_len > variable_offset) {
        // Metadata is attached to header
        size_t meta_len = header_len - variable_offset;
        if (strmh->meta_got_bytes + meta_len > LIBUVC_XFER_META_BUF_SIZE)
          meta_len = LIBUVC_XFER_META_BUF_SIZE - strmh->meta_got_bytes; /* Avoid overflow. */
        memcpy(strmh->meta_outbuf + strmh->meta_got_bytes, payload + variable_offset, meta_len);
        strmh->meta_got_bytes += meta_len;
    }
  }

  _uvc_append_frame_data(strmh, payload + header_len, data_len);

  if (bulk_transfer_filled) {
    size_t payload_max = strmh->cur_ctrl.dwMaxPayloadTransferSize;

    strmh->bulk_payload_bytes = payload_len;
    strmh->bulk_payload_eof = !!(header_info & UVC_STREAM_EOF);
    if (payload_max && strmh->bulk_payload_bytes >= payload_max)
      _uvc_finish_bulk_payload(strmh);
    else
      strmh->bulk_payload_continuation = 1;
  } else if (header_info & UVC_STREAM_EOF) {
    /* A short Bulk transfer or one ISO packet contains the complete payload. */
    _uvc_swap_buffers(strmh);
  }
}


/** @internal
 * @brief Stream transfer callback
 *
 * Processes stream, places frames into buffer, signals listeners
 * (such as user callback thread and any polling thread) on new frame
 *
 * @param transfer Active transfer
 */
void LIBUSB_CALL _uvc_stream_callback(struct libusb_transfer *transfer) {
  uvc_stream_handle_t *strmh = transfer->user_data;

  int resubmit = 1;

  switch (transfer->status) {
  case LIBUSB_TRANSFER_COMPLETED:
    if (transfer->num_iso_packets == 0) {
      /* This is a bulk mode transfer, so it just has one payload transfer */
      strmh->stats.bulk_transfers++;
      if (transfer->actual_length == 0)
        strmh->stats.zero_length_packets++;
      strmh->stats.bytes_received += transfer->actual_length;
      if (strmh->stats.debug_transfer_prints < 20) {
        if (transfer->actual_length >= 2) {
          UVC_STREAM_LOGD("bulk complete actual=%d length=%d seq=%" PRIu32
                          " got=%lu first=[%02x %02x]\n",
                          transfer->actual_length, transfer->length, strmh->seq,
                          (unsigned long)strmh->got_bytes, transfer->buffer[0],
                          transfer->buffer[1]);
        } else {
          UVC_STREAM_LOGD("bulk complete actual=%d length=%d seq=%" PRIu32
                          " got=%lu\n",
                          transfer->actual_length, transfer->length, strmh->seq,
                          (unsigned long)strmh->got_bytes);
        }
        strmh->stats.debug_transfer_prints++;
      }
      _uvc_process_payload(strmh, transfer->buffer, transfer->actual_length,
                           transfer->actual_length == transfer->length);
    } else {
      /* This is an isochronous mode transfer, so each packet has a payload transfer */
      int packet_id;

      for (packet_id = 0; packet_id < transfer->num_iso_packets; ++packet_id) {
        uint8_t *pktbuf;
        struct libusb_iso_packet_descriptor *pkt;

        pkt = transfer->iso_packet_desc + packet_id;

        strmh->stats.iso_packets++;
        if (pkt->actual_length == 0)
          strmh->stats.zero_length_packets++;
        strmh->stats.bytes_received += pkt->actual_length;

        if (pkt->status != 0) {
          strmh->stats.iso_packet_errors++;
          strmh->stats.frame_corrupt = 1;
          if (pkt->status >= 0 && pkt->status <= LIBUSB_TRANSFER_OVERFLOW)
            strmh->stats.iso_packet_status[pkt->status]++;
          else
            strmh->stats.iso_packet_unknown_status++;
          if (strmh->stats.debug_iso_error_prints < 40) {
            UVC_STREAM_LOGW("iso packet error status=%d packet=%d/%d actual=%d "
                            "length=%d seq=%" PRIu32 " got=%lu\n",
                            pkt->status, packet_id, transfer->num_iso_packets,
                            pkt->actual_length, pkt->length, strmh->seq,
                            (unsigned long)strmh->got_bytes);
            strmh->stats.debug_iso_error_prints++;
          }
          UVC_DEBUG("bad packet (isochronous transfer); status: %d", pkt->status);
          continue;
        }

        pktbuf = libusb_get_iso_packet_buffer_simple(transfer, packet_id);

        _uvc_process_payload(strmh, pktbuf, pkt->actual_length, 0);

      }
    }
    break;
  case LIBUSB_TRANSFER_CANCELLED: 
  case LIBUSB_TRANSFER_ERROR:
  case LIBUSB_TRANSFER_NO_DEVICE: {
    int i;

    if (transfer->status != LIBUSB_TRANSFER_CANCELLED)
      strmh->stats.transfer_errors++;
    if (transfer->status >= 0 && transfer->status <= LIBUSB_TRANSFER_OVERFLOW)
      strmh->stats.transfer_status[transfer->status]++;
    else
      strmh->stats.transfer_unknown_status++;
    pthread_mutex_lock(&strmh->cb_mutex);

    /* Mark transfer as deleted. */
    for(i=0; i < LIBUVC_NUM_TRANSFER_BUFS; i++) {
      if(strmh->transfers[i] == transfer) {
        free(transfer->buffer);
        libusb_free_transfer(transfer);
        strmh->transfers[i] = NULL;
        break;
      }
    }
    resubmit = 0;

    pthread_cond_broadcast(&strmh->cb_cond);
    pthread_mutex_unlock(&strmh->cb_mutex);

    break;
  }
  case LIBUSB_TRANSFER_TIMED_OUT:
  case LIBUSB_TRANSFER_STALL:
  case LIBUSB_TRANSFER_OVERFLOW:
    strmh->stats.transfer_errors++;
    if (transfer->status >= 0 && transfer->status <= LIBUSB_TRANSFER_OVERFLOW)
      strmh->stats.transfer_status[transfer->status]++;
    else
      strmh->stats.transfer_unknown_status++;
    break;
  }
  
  if ( resubmit ) {
    if ( strmh->running ) {
      int libusbRet = libusb_submit_transfer(transfer);
      if (libusbRet < 0)
      {
        int i;

        strmh->stats.transfer_submit_failures++;
        UVC_STREAM_LOGW("bulk/iso resubmit failed ret=%d endpoint=0x%02x "
                        "length=%d iso_packets=%d\n",
                        libusbRet, transfer->endpoint, transfer->length,
                        transfer->num_iso_packets);
        pthread_mutex_lock(&strmh->cb_mutex);

        /* Mark transfer as deleted. */
        for (i = 0; i < LIBUVC_NUM_TRANSFER_BUFS; i++) {
          if (strmh->transfers[i] == transfer) {
            free(transfer->buffer);
            libusb_free_transfer(transfer);
            strmh->transfers[i] = NULL;
            break;
          }
        }
        pthread_cond_broadcast(&strmh->cb_cond);
        pthread_mutex_unlock(&strmh->cb_mutex);
      } else {
        strmh->stats.transfer_resubmits++;
      }
    } else {
      int i;
      pthread_mutex_lock(&strmh->cb_mutex);

      /* Mark transfer as deleted. */
      for(i=0; i < LIBUVC_NUM_TRANSFER_BUFS; i++) {
        if(strmh->transfers[i] == transfer) {
          free(transfer->buffer);
          libusb_free_transfer(transfer);
          strmh->transfers[i] = NULL;
          break;
        }
      }
      pthread_cond_broadcast(&strmh->cb_cond);
      pthread_mutex_unlock(&strmh->cb_mutex);
    }
  }
}

/** Begin streaming video from the camera into the callback function.
 * @ingroup streaming
 *
 * @param devh UVC device
 * @param ctrl Control block, processed using {uvc_probe_stream_ctrl} or
 *             {uvc_get_stream_ctrl_format_size}
 * @param cb   User callback function. See {uvc_frame_callback_t} for restrictions.
 * @param flags Stream setup flags, currently undefined. Set this to zero. The lower bit
 * is reserved for backward compatibility.
 */
uvc_error_t uvc_start_streaming(
    uvc_device_handle_t *devh,
    uvc_stream_ctrl_t *ctrl,
    uvc_frame_callback_t *cb,
    void *user_ptr,
    uint8_t flags
) {
  uvc_error_t ret;
  uvc_stream_handle_t *strmh;

  ret = uvc_stream_open_ctrl(devh, &strmh, ctrl);
  if (ret != UVC_SUCCESS)
    return ret;

  ret = uvc_stream_start(strmh, cb, user_ptr, flags);
  if (ret != UVC_SUCCESS) {
    uvc_stream_close(strmh);
    return ret;
  }

  return UVC_SUCCESS;
}

/** Begin streaming video from the camera into the callback function.
 * @ingroup streaming
 *
 * @deprecated The stream type (bulk vs. isochronous) will be determined by the
 * type of interface associated with the uvc_stream_ctrl_t parameter, regardless
 * of whether the caller requests isochronous streaming. Please switch to
 * uvc_start_streaming().
 *
 * @param devh UVC device
 * @param ctrl Control block, processed using {uvc_probe_stream_ctrl} or
 *             {uvc_get_stream_ctrl_format_size}
 * @param cb   User callback function. See {uvc_frame_callback_t} for restrictions.
 */
uvc_error_t uvc_start_iso_streaming(
    uvc_device_handle_t *devh,
    uvc_stream_ctrl_t *ctrl,
    uvc_frame_callback_t *cb,
    void *user_ptr
) {
  return uvc_start_streaming(devh, ctrl, cb, user_ptr, 0);
}

static uvc_stream_handle_t *_uvc_get_stream_by_interface(uvc_device_handle_t *devh, int interface_idx) {
  uvc_stream_handle_t *strmh;

  DL_FOREACH(devh->streams, strmh) {
    if (strmh->stream_if->bInterfaceNumber == interface_idx)
      return strmh;
  }

  return NULL;
}

static uvc_streaming_interface_t *_uvc_get_stream_if(uvc_device_handle_t *devh, int interface_idx) {
  uvc_streaming_interface_t *stream_if;

  DL_FOREACH(devh->info->stream_ifs, stream_if) {
    if (stream_if->bInterfaceNumber == interface_idx)
      return stream_if;
  }
  
  return NULL;
}

/** Open a new video stream.
 * @ingroup streaming
 *
 * @param devh UVC device
 * @param ctrl Control block, processed using {uvc_probe_stream_ctrl} or
 *             {uvc_get_stream_ctrl_format_size}
 */
uvc_error_t uvc_stream_open_ctrl(uvc_device_handle_t *devh, uvc_stream_handle_t **strmhp, uvc_stream_ctrl_t *ctrl) {
  /* Chosen frame and format descriptors */
  uvc_stream_handle_t *strmh = NULL;
  uvc_streaming_interface_t *stream_if;
  uvc_frame_desc_t *frame_desc;
  uvc_error_t ret;
  int interface_claimed = 0;

  UVC_ENTER();

  if (_uvc_get_stream_by_interface(devh, ctrl->bInterfaceNumber) != NULL) {
    ret = UVC_ERROR_BUSY; /* Stream is already opened */
    goto fail;
  }

  stream_if = _uvc_get_stream_if(devh, ctrl->bInterfaceNumber);
  if (!stream_if) {
    ret = UVC_ERROR_INVALID_PARAM;
    goto fail;
  }

  strmh = calloc(1, sizeof(*strmh));
  if (!strmh) {
    ret = UVC_ERROR_NO_MEM;
    goto fail;
  }
  strmh->devh = devh;
  strmh->stream_if = stream_if;
  strmh->frame.library_owns_data = 1;

  ret = uvc_claim_if(strmh->devh, strmh->stream_if->bInterfaceNumber);
  if (ret != UVC_SUCCESS)
    goto fail;
  interface_claimed = 1;

  ret = uvc_stream_ctrl(strmh, ctrl);
  if (ret != UVC_SUCCESS)
    goto fail;

  // Set up the streaming status and data space
  strmh->running = 0;

  strmh->outbuf_size = strmh->cur_ctrl.dwMaxVideoFrameSize;
  frame_desc = uvc_find_frame_desc_stream(strmh,
      strmh->cur_ctrl.bFormatIndex, strmh->cur_ctrl.bFrameIndex);
  if (_uvc_frame_desc_is_compressed(frame_desc)) {
    if (strmh->outbuf_size == 0 ||
        strmh->outbuf_size > UVC_COMPRESSED_FRAME_INITIAL_BYTES)
      strmh->outbuf_size = UVC_COMPRESSED_FRAME_INITIAL_BYTES;
  } else if (strmh->outbuf_size == 0) {
    strmh->outbuf_size = 1;
  }
  strmh->holdbuf_size = strmh->outbuf_size;

  strmh->outbuf = malloc(strmh->outbuf_size);
  strmh->holdbuf = malloc(strmh->holdbuf_size);

  strmh->meta_outbuf = malloc( LIBUVC_XFER_META_BUF_SIZE );
  strmh->meta_holdbuf = malloc( LIBUVC_XFER_META_BUF_SIZE );
  if (!strmh->outbuf || !strmh->holdbuf ||
      !strmh->meta_outbuf || !strmh->meta_holdbuf) {
    UVC_STREAM_LOGE("stream buffer allocation failed: frame=%lu out=%p hold=%p\n",
                    (unsigned long)strmh->outbuf_size,
                    strmh->outbuf, strmh->holdbuf);
    ret = UVC_ERROR_NO_MEM;
    goto fail;
  }
   
  pthread_mutex_init(&strmh->cb_mutex, NULL);
  pthread_cond_init(&strmh->cb_cond, NULL);

  DL_APPEND(devh->streams, strmh);

  *strmhp = strmh;

  UVC_EXIT(0);
  return UVC_SUCCESS;

fail:
  if(strmh) {
    free(strmh->outbuf);
    free(strmh->holdbuf);
    free(strmh->meta_outbuf);
    free(strmh->meta_holdbuf);
    if (interface_claimed)
      uvc_release_if(strmh->devh, strmh->stream_if->bInterfaceNumber);
    free(strmh);
  }
  UVC_EXIT(ret);
  return ret;
}

/** Begin streaming video from the stream into the callback function.
 * @ingroup streaming
 *
 * @param strmh UVC stream
 * @param cb   User callback function. See {uvc_frame_callback_t} for restrictions.
 * @param flags Stream setup flags, currently undefined. Set this to zero. The lower bit
 * is reserved for backward compatibility.
 */
uvc_error_t uvc_stream_start(
    uvc_stream_handle_t *strmh,
    uvc_frame_callback_t *cb,
    void *user_ptr,
    uint8_t flags
) {
  /* USB interface we'll be using */
  const struct libusb_interface *interface;
  int interface_id;
  char isochronous;
  uvc_frame_desc_t *frame_desc;
  uvc_format_desc_t *format_desc;
  uvc_stream_ctrl_t *ctrl;
  uvc_error_t ret;
  /* Total amount of data per transfer */
  size_t total_transfer_size = 0;
  size_t slot_bytes_per_packet = 0;
  size_t bulk_transfer_size = 0;
  struct libusb_transfer *transfer;
  int transfer_id;
  int transfer_count = LIBUVC_NUM_TRANSFER_BUFS;

  ctrl = &strmh->cur_ctrl;

  UVC_ENTER();

  if (strmh->running) {
    UVC_EXIT(UVC_ERROR_BUSY);
    return UVC_ERROR_BUSY;
  }

  strmh->running = 1;
  memset(&strmh->stats, 0, sizeof(strmh->stats));
  strmh->seq = 1;
  strmh->fid = 0;
  strmh->bulk_payload_continuation = 0;
  strmh->pts = 0;
  strmh->last_scr = 0;

  frame_desc = uvc_find_frame_desc_stream(strmh, ctrl->bFormatIndex, ctrl->bFrameIndex);
  if (!frame_desc) {
    ret = UVC_ERROR_INVALID_PARAM;
    goto fail;
  }
  format_desc = frame_desc->parent;

  strmh->frame_format = uvc_frame_format_for_guid(format_desc->guidFormat);
  if (strmh->frame_format == UVC_FRAME_FORMAT_UNKNOWN) {
    ret = UVC_ERROR_NOT_SUPPORTED;
    goto fail;
  }

  // Get the interface that provides the chosen format and frame configuration
  interface_id = strmh->stream_if->bInterfaceNumber;
  interface = &strmh->devh->info->config->interface[interface_id];

  /* A VS interface uses isochronous transfers iff it has multiple altsettings.
   * (UVC 1.5: 2.4.3. VideoStreaming Interface) */
  isochronous = interface->num_altsetting > 1;

  if (isochronous) {
    /* For isochronous streaming, we choose an appropriate altsetting for the endpoint
     * and set up several transfers */
    const struct libusb_interface_descriptor *altsetting = 0;
    const struct libusb_endpoint_descriptor *endpoint = 0;
    /* Number of packets per transfer */
    size_t packets_per_transfer = 0;
    /* Size of packet transferable from the chosen endpoint */
    size_t endpoint_bytes_per_packet = 0;
    /* Index of the altsetting */
    int alt_idx, ep_idx;

    #if 1  //!note : hichip porting for hcrtos/hclinux
    int best_alt_idx = 0;
    size_t best_endpoint_bytes_per_packet = 0;
    size_t max_endpoint_bytes_per_packet = UVC_HICHIP_ISO_MAX_BYTES;
    size_t target_endpoint_bytes_per_packet =
      (strmh->frame_format == UVC_FRAME_FORMAT_MJPEG ||
       strmh->frame_format == UVC_FRAME_FORMAT_H264) ?
        0U : _uvc_required_iso_packet_size(strmh);
    #endif

    /* Go through the altsettings and find the largest endpoint that fits the
     * target platform FIFO limit. */
    for (alt_idx = 0; alt_idx < interface->num_altsetting; alt_idx++) {
      altsetting = interface->altsetting + alt_idx;
      endpoint_bytes_per_packet = 0;

      /* Find the endpoint with the number specified in the VS header */
      for (ep_idx = 0; ep_idx < altsetting->bNumEndpoints; ep_idx++) {
        endpoint = altsetting->endpoint + ep_idx;

        struct libusb_ss_endpoint_companion_descriptor *ep_comp = 0;
        libusb_get_ss_endpoint_companion_descriptor(NULL, endpoint, &ep_comp);
        if (ep_comp)
        {
          endpoint_bytes_per_packet = ep_comp->wBytesPerInterval;
          libusb_free_ss_endpoint_companion_descriptor(ep_comp);
          break;
        }
        else
        {
          if (endpoint->bEndpointAddress == format_desc->parent->bEndpointAddress) {
            uint16_t w_max_packet_size = endpoint->wMaxPacketSize;
            unsigned int transaction_bits = (w_max_packet_size >> 11) & 3;

            /* USB 2.0 HS isochronous wMaxPacketSize: bits 10:0 are bytes per
             * transaction, bits 12:11 are additional transactions. */
            if (transaction_bits == 3) {
              endpoint_bytes_per_packet = 0;
            } else if (!UVC_HICHIP_SUPPORTS_HS_MULT && transaction_bits != 0) {
              endpoint_bytes_per_packet = 0;
            } else {
              endpoint_bytes_per_packet = (w_max_packet_size & 0x07ff) *
                (transaction_bits + 1);
            }
            
            #if 0  //!note : hichip porting for hcrtos/hclinux
            printf(" ==> [alt_idx:%d, ep_idx:%d] wMaxPacketSize:0x%x, endpoint_bytes_per_packet:%d\n",
                  alt_idx, ep_idx,
                  endpoint->wMaxPacketSize, endpoint_bytes_per_packet);
            #endif
            UVC_STREAM_LOGD("alt candidate alt=%d ep=%d addr=0x%02x wMaxPacketSize=0x%04x "
                            "transactions=%u endpoint_bytes=%lu max_allowed=%lu target=%lu\n",
                            alt_idx, ep_idx, endpoint->bEndpointAddress,
                            endpoint->wMaxPacketSize, transaction_bits + 1,
                            (unsigned long)endpoint_bytes_per_packet,
                            (unsigned long)max_endpoint_bytes_per_packet,
                            (unsigned long)target_endpoint_bytes_per_packet);

            break;
          }
        }
      }

      #if 1   //!note : hichip porting for hcrtos/hclinux
      if (endpoint_bytes_per_packet == 0 ||
          endpoint_bytes_per_packet > max_endpoint_bytes_per_packet)
        continue;

      if (target_endpoint_bytes_per_packet &&
          endpoint_bytes_per_packet < target_endpoint_bytes_per_packet)
        continue;

      if (best_endpoint_bytes_per_packet == 0 ||
          (target_endpoint_bytes_per_packet ?
             endpoint_bytes_per_packet < best_endpoint_bytes_per_packet :
             endpoint_bytes_per_packet > best_endpoint_bytes_per_packet)) {
        best_alt_idx = alt_idx;
        best_endpoint_bytes_per_packet = endpoint_bytes_per_packet;
      }
      #endif
    }

    #if 1   //!note : hichip porting for hcrtos/hclinux
    if (best_endpoint_bytes_per_packet == 0) {
      ret = UVC_ERROR_INVALID_MODE;
      goto fail;
    }

    alt_idx = best_alt_idx;
    altsetting = interface->altsetting + alt_idx;
    endpoint_bytes_per_packet = best_endpoint_bytes_per_packet;
    if (strmh->frame_format == UVC_FRAME_FORMAT_MJPEG ||
        strmh->frame_format == UVC_FRAME_FORMAT_H264) {
      packets_per_transfer = 32;
    } else {
      packets_per_transfer = (ctrl->dwMaxVideoFrameSize +
                              endpoint_bytes_per_packet - 1) / endpoint_bytes_per_packet;
    }
    if (packets_per_transfer > 32)
      packets_per_transfer = 32;
    /* Declared length is the packet slot pitch; pad it for the host DMA. */
    slot_bytes_per_packet = libusb_iso_aligned_length(endpoint_bytes_per_packet);
    total_transfer_size = libusb_iso_buffer_size(packets_per_transfer, endpoint_bytes_per_packet);

    #endif

    /* If we searched through all the altsettings and found nothing usable */
    if (alt_idx == interface->num_altsetting) {
      ret = UVC_ERROR_INVALID_MODE;
      goto fail;
    }

    UVC_STREAM_LOGD("selected alt=%d bAlternateSetting=%d endpoint_bytes=%lu slot=%lu "
                    "target=%lu packets_per_transfer=%lu total_transfer_size=%lu format=%d\n",
                    alt_idx, altsetting->bAlternateSetting,
                    (unsigned long)endpoint_bytes_per_packet,
                    (unsigned long)slot_bytes_per_packet,
                    (unsigned long)target_endpoint_bytes_per_packet,
                    (unsigned long)packets_per_transfer,
                    (unsigned long)total_transfer_size,
                    strmh->frame_format);

    /* Select the altsetting */
    ret = libusb_set_interface_alt_setting(strmh->devh->usb_devh,
                                           altsetting->bInterfaceNumber,
                                           altsetting->bAlternateSetting);
    if (ret != UVC_SUCCESS) {
      UVC_DEBUG("libusb_set_interface_alt_setting failed");
      goto fail;
    }

    /* Set up the transfers */
    for (transfer_id = 0; transfer_id < LIBUVC_NUM_TRANSFER_BUFS; ++transfer_id) {
      transfer = libusb_alloc_transfer(packets_per_transfer);
      strmh->transfers[transfer_id] = transfer;      
      strmh->transfer_bufs[transfer_id] = malloc(total_transfer_size);

      libusb_fill_iso_transfer(
        transfer, strmh->devh->usb_devh, format_desc->parent->bEndpointAddress,
        strmh->transfer_bufs[transfer_id],
        total_transfer_size, packets_per_transfer, _uvc_stream_callback, (void*) strmh, 5000);

      libusb_set_iso_packet_lengths(transfer, slot_bytes_per_packet);
    }
  } else {
    bulk_transfer_size = strmh->cur_ctrl.dwMaxPayloadTransferSize;
    if (bulk_transfer_size > UVC_HICHIP_BULK_TRANSFER_MAX_BYTES)
      bulk_transfer_size = UVC_HICHIP_BULK_TRANSFER_MAX_BYTES;
    if (bulk_transfer_size == 0)
      bulk_transfer_size = 1;
    transfer_count = UVC_HICHIP_BULK_TRANSFER_BUFS;

    UVC_STREAM_LOGD("selected bulk endpoint=0x%02x transfer_size=%lu "
                    "negotiated_payload=%" PRIu32 " num_transfers=%d "
                    "format=%d frame=%ux%u\n",
                    format_desc->parent->bEndpointAddress,
                    (unsigned long)bulk_transfer_size,
                    strmh->cur_ctrl.dwMaxPayloadTransferSize,
                    transfer_count, strmh->frame_format,
                    frame_desc->wWidth, frame_desc->wHeight);

    for (transfer_id = 0; transfer_id < transfer_count;
        ++transfer_id) {
      transfer = libusb_alloc_transfer(0);
      if (!transfer) {
        ret = UVC_ERROR_NO_MEM;
        goto fail_alloc;
      }
      strmh->transfers[transfer_id] = transfer;
      strmh->transfer_bufs[transfer_id] = malloc(bulk_transfer_size);
      if (!strmh->transfer_bufs[transfer_id]) {
        ret = UVC_ERROR_NO_MEM;
        goto fail_alloc;
      }
      libusb_fill_bulk_transfer ( transfer, strmh->devh->usb_devh,
          format_desc->parent->bEndpointAddress,
          strmh->transfer_bufs[transfer_id],
          bulk_transfer_size, _uvc_stream_callback,
          ( void* ) strmh, 5000 );
    }
  }

  strmh->user_cb = cb;
  strmh->user_ptr = user_ptr;

  /* If the user wants it, set up a thread that calls the user's function
   * with the contents of each frame.
   */
  if (cb) {
    pthread_create(&strmh->cb_thread, NULL, _uvc_user_caller, (void*) strmh);
  }

  for (transfer_id = 0; transfer_id < transfer_count;
      transfer_id++) {
    ret = libusb_submit_transfer(strmh->transfers[transfer_id]);
    if (ret != UVC_SUCCESS) {
      strmh->stats.transfer_submit_failures++;
      UVC_STREAM_LOGW("initial submit failed id=%d/%d ret=%d endpoint=0x%02x "
                      "length=%d iso_packets=%d\n",
                      transfer_id, transfer_count, ret,
                      strmh->transfers[transfer_id]->endpoint,
                      strmh->transfers[transfer_id]->length,
                      strmh->transfers[transfer_id]->num_iso_packets);
      break;
    }
  }

  if (ret != UVC_SUCCESS) {
    int submitted_count = transfer_id;

    for (; transfer_id < transfer_count; transfer_id++) {
      if (strmh->transfers[transfer_id]) {
        free(strmh->transfers[transfer_id]->buffer);
        libusb_free_transfer(strmh->transfers[transfer_id]);
        strmh->transfers[transfer_id] = NULL;
        strmh->transfer_bufs[transfer_id] = NULL;
      }
    }
    if (submitted_count == 0) {
      strmh->running = 0;
      pthread_mutex_lock(&strmh->cb_mutex);
      pthread_cond_broadcast(&strmh->cb_cond);
      pthread_mutex_unlock(&strmh->cb_mutex);
      if (cb)
        pthread_join(strmh->cb_thread, NULL);
      UVC_EXIT(ret);
      return ret;
    }

    UVC_STREAM_LOGW("continuing with %d/%d submitted transfers\n",
                    submitted_count, transfer_count);
    ret = UVC_SUCCESS;
  }

  UVC_EXIT(ret);
  return ret;
fail_alloc:
  for (transfer_id = 0; transfer_id < transfer_count; transfer_id++) {
    if (!strmh->transfers[transfer_id])
      continue;
    free(strmh->transfers[transfer_id]->buffer);
    libusb_free_transfer(strmh->transfers[transfer_id]);
    strmh->transfers[transfer_id] = NULL;
    strmh->transfer_bufs[transfer_id] = NULL;
  }
fail:
  strmh->running = 0;
  UVC_EXIT(ret);
  return ret;
}

/** Begin streaming video from the stream into the callback function.
 * @ingroup streaming
 *
 * @deprecated The stream type (bulk vs. isochronous) will be determined by the
 * type of interface associated with the uvc_stream_ctrl_t parameter, regardless
 * of whether the caller requests isochronous streaming. Please switch to
 * uvc_stream_start().
 *
 * @param strmh UVC stream
 * @param cb   User callback function. See {uvc_frame_callback_t} for restrictions.
 */
uvc_error_t uvc_stream_start_iso(
    uvc_stream_handle_t *strmh,
    uvc_frame_callback_t *cb,
    void *user_ptr
) {
  return uvc_stream_start(strmh, cb, user_ptr, 0);
}

/** @internal
 * @brief User callback runner thread
 * @note There should be at most one of these per currently streaming device
 * @param arg Device handle
 */
void *_uvc_user_caller(void *arg) {
  uvc_stream_handle_t *strmh = (uvc_stream_handle_t *) arg;

  uint32_t last_seq = 0;

  do {
    pthread_mutex_lock(&strmh->cb_mutex);

    while (strmh->running && last_seq == strmh->hold_seq) {
      pthread_cond_wait(&strmh->cb_cond, &strmh->cb_mutex);
    }

    if (!strmh->running) {
      pthread_mutex_unlock(&strmh->cb_mutex);
      break;
    }
    
    last_seq = strmh->hold_seq;
    if (_uvc_populate_frame(strmh) != UVC_SUCCESS) {
      pthread_mutex_unlock(&strmh->cb_mutex);
      continue;
    }
    
    pthread_mutex_unlock(&strmh->cb_mutex);
    
    strmh->user_cb(&strmh->frame, strmh->user_ptr);
  } while(1);

  return NULL; // return value ignored
}

/** @internal
 * @brief Populate the fields of a frame to be handed to user code
 * must be called with stream cb lock held!
 */
uvc_error_t _uvc_populate_frame(uvc_stream_handle_t *strmh) {
  uvc_frame_t *frame = &strmh->frame;
  uvc_frame_desc_t *frame_desc;
  uint8_t *new_buf;

  /** @todo this stuff that hits the main config cache should really happen
   * in start() so that only one thread hits these data. all of this stuff
   * is going to be reopen_on_change anyway
   */

  frame_desc = uvc_find_frame_desc(strmh->devh, strmh->cur_ctrl.bFormatIndex,
					   strmh->cur_ctrl.bFrameIndex);
  if (!frame_desc)
    return UVC_ERROR_INVALID_PARAM;

  frame->frame_format = strmh->frame_format;
  
  frame->width = frame_desc->wWidth;
  frame->height = frame_desc->wHeight;
  
  switch (frame->frame_format) {
  case UVC_FRAME_FORMAT_BGR:
    frame->step = frame->width * 3;
    break;
  case UVC_FRAME_FORMAT_YUYV:
    frame->step = frame->width * 2;
    break;
  case UVC_FRAME_FORMAT_NV12:
    frame->step = frame->width;
    break;
  case UVC_FRAME_FORMAT_P010:
    frame->step = frame->width * 2;
        break;
  case UVC_FRAME_FORMAT_MJPEG:
    frame->step = 0;
    break;
  case UVC_FRAME_FORMAT_H264:
    frame->step = 0;
    break;
  default:
    frame->step = 0;
    break;
  }

  frame->sequence = strmh->hold_seq;
  frame->capture_time_finished = strmh->capture_time_finished;

  /* copy the image data from the hold buffer to the frame (unnecessary extra buf?) */
  if (frame->data_bytes < strmh->hold_bytes) {
    new_buf = realloc(frame->data, strmh->hold_bytes);
    if (!new_buf) {
      strmh->stats.frame_copy_errors++;
      if (strmh->stats.frame_copy_errors == 1)
        UVC_STREAM_LOGE("frame copy allocation failed: bytes=%lu\n",
                        (unsigned long)strmh->hold_bytes);
      return UVC_ERROR_NO_MEM;
    }
    frame->data = new_buf;
  }
  frame->data_bytes = strmh->hold_bytes;
  memcpy(frame->data, strmh->holdbuf, frame->data_bytes);

  if (strmh->meta_hold_bytes > 0)
  {
      if (frame->metadata_bytes < strmh->meta_hold_bytes)
      {
          new_buf = realloc(frame->metadata, strmh->meta_hold_bytes);
          if (!new_buf) {
              strmh->stats.frame_copy_errors++;
              if (strmh->stats.frame_copy_errors == 1)
                  UVC_STREAM_LOGE("metadata copy allocation failed: bytes=%lu\n",
                                  (unsigned long)strmh->meta_hold_bytes);
              return UVC_ERROR_NO_MEM;
          }
          frame->metadata = new_buf;
      }
      frame->metadata_bytes = strmh->meta_hold_bytes;
      memcpy(frame->metadata, strmh->meta_holdbuf, frame->metadata_bytes);
  }

  return UVC_SUCCESS;
}

/** Poll for a frame
 * @ingroup streaming
 *
 * @param devh UVC device
 * @param[out] frame Location to store pointer to captured frame (NULL on error)
 * @param timeout_us >0: Wait at most N microseconds; 0: Wait indefinitely; -1: return immediately
 */
uvc_error_t uvc_stream_get_frame(uvc_stream_handle_t *strmh,
			  uvc_frame_t **frame,
			  int32_t timeout_us) {
  time_t add_secs;
  time_t add_nsecs;
  struct timespec ts;

  if (!strmh->running)
    return UVC_ERROR_INVALID_PARAM;

  if (strmh->user_cb)
    return UVC_ERROR_CALLBACK_EXISTS;

  pthread_mutex_lock(&strmh->cb_mutex);

  if (strmh->last_polled_seq < strmh->hold_seq) {
    uvc_error_t populate_ret = _uvc_populate_frame(strmh);
    if (populate_ret != UVC_SUCCESS) {
      *frame = NULL;
      pthread_mutex_unlock(&strmh->cb_mutex);
      return populate_ret;
    }
    *frame = &strmh->frame;
    strmh->last_polled_seq = strmh->hold_seq;
  } else if (timeout_us != -1) {
    if (timeout_us == 0) {
      pthread_cond_wait(&strmh->cb_cond, &strmh->cb_mutex);
    } else {
      add_secs = timeout_us / 1000000;
      add_nsecs = (timeout_us % 1000000) * 1000;
      ts.tv_sec = 0;
      ts.tv_nsec = 0;

#if _POSIX_TIMERS > 0
      clock_gettime(CLOCK_REALTIME, &ts);
#else
      struct timeval tv;
      gettimeofday(&tv, NULL);
      ts.tv_sec = tv.tv_sec;
      ts.tv_nsec = tv.tv_usec * 1000;
#endif

      ts.tv_sec += add_secs;
      ts.tv_nsec += add_nsecs;

      /* pthread_cond_timedwait FAILS with EINVAL if ts.tv_nsec > 1000000000 (1 billion)
       * Since we are just adding values to the timespec, we have to increment the seconds if nanoseconds is greater than 1 billion,
       * and then re-adjust the nanoseconds in the correct range.
       * */
      ts.tv_sec += ts.tv_nsec / 1000000000;
      ts.tv_nsec = ts.tv_nsec % 1000000000;

      int err = pthread_cond_timedwait(&strmh->cb_cond, &strmh->cb_mutex, &ts);

      //TODO: How should we handle EINVAL?
      if (err) {
        *frame = NULL;
        pthread_mutex_unlock(&strmh->cb_mutex);
        return err == ETIMEDOUT ? UVC_ERROR_TIMEOUT : UVC_ERROR_OTHER;
      }
    }

    if (strmh->last_polled_seq < strmh->hold_seq) {
      uvc_error_t populate_ret = _uvc_populate_frame(strmh);
      if (populate_ret != UVC_SUCCESS) {
        *frame = NULL;
        pthread_mutex_unlock(&strmh->cb_mutex);
        return populate_ret;
      }
      *frame = &strmh->frame;
      strmh->last_polled_seq = strmh->hold_seq;
    } else {
      *frame = NULL;
    }
  } else {
    *frame = NULL;
  }

  pthread_mutex_unlock(&strmh->cb_mutex);

  return UVC_SUCCESS;
}

/** @brief Stop streaming video
 * @ingroup streaming
 *
 * Closes all streams, ends threads and cancels pollers
 *
 * @param devh UVC device
 */
void uvc_stop_streaming(uvc_device_handle_t *devh) {
  uvc_stream_handle_t *strmh, *strmh_tmp;

  DL_FOREACH_SAFE(devh->streams, strmh, strmh_tmp) {
    uvc_stream_close(strmh);
  }
}

/** @brief Stop stream.
 * @ingroup streaming
 *
 * Stops stream, ends threads and cancels pollers
 *
 * @param devh UVC device
 */
uvc_error_t uvc_stream_stop(uvc_stream_handle_t *strmh) {
  int i;

  if (!strmh->running)
    return UVC_ERROR_INVALID_PARAM;

  strmh->running = 0;

  pthread_mutex_lock(&strmh->cb_mutex);

  /* Attempt to cancel any running transfers, we can't free them just yet because they aren't
   *   necessarily completed but they will be free'd in _uvc_stream_callback().
   */
  for(i=0; i < LIBUVC_NUM_TRANSFER_BUFS; i++) {
    if(strmh->transfers[i] != NULL)
      libusb_cancel_transfer(strmh->transfers[i]);
  }

  /* Wait for transfers to complete/cancel */
  do {
    for(i=0; i < LIBUVC_NUM_TRANSFER_BUFS; i++) {
      if(strmh->transfers[i] != NULL)
        break;
    }
    if(i == LIBUVC_NUM_TRANSFER_BUFS )
      break;
    pthread_cond_wait(&strmh->cb_cond, &strmh->cb_mutex);
  } while(1);
  // Kick the user thread awake
  pthread_cond_broadcast(&strmh->cb_cond);
  pthread_mutex_unlock(&strmh->cb_mutex);

  /** @todo stop the actual stream, camera side? */

  if (strmh->user_cb) {
    /* wait for the thread to stop (triggered by
     * LIBUSB_TRANSFER_CANCELLED transfer) */
    pthread_join(strmh->cb_thread, NULL);
  }

  if (strmh->got_bytes != 0) {
    strmh->stats.frames_discarded++;
    strmh->got_bytes = 0;
  }

  _uvc_print_stream_stats(strmh);

  return UVC_SUCCESS;
}

/** @brief Close stream.
 * @ingroup streaming
 *
 * Closes stream, frees handle and all streaming resources.
 *
 * @param strmh UVC stream handle
 */
void uvc_stream_close(uvc_stream_handle_t *strmh) {
  if (strmh->running)
    uvc_stream_stop(strmh);

  uvc_release_if(strmh->devh, strmh->stream_if->bInterfaceNumber);

  if (strmh->frame.data)
    free(strmh->frame.data);

  free(strmh->outbuf);
  free(strmh->holdbuf);

  free(strmh->meta_outbuf);
  free(strmh->meta_holdbuf);

  pthread_cond_destroy(&strmh->cb_cond);
  pthread_mutex_destroy(&strmh->cb_mutex);

  DL_DELETE(strmh->devh->streams, strmh);
  free(strmh);
}
