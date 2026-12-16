#ifndef __HCUSB_GADGET_UVC_H__
#define __HCUSB_GADGET_UVC_H__

#include <linux/types.h>
#include <stdbool.h>
#include <stdint.h>

/* ========================================================================== */
/* UVC格式类型枚举                                                             */
/* ========================================================================== */
/**
 * UVC格式类型枚举
 * 参考 Linux video.h 中的 UVC_VS_FORMAT_* 定义（对应UVC规范的Format Descriptor Subtype）
 * 
 * 这些值对应UVC规范中的格式描述符子类型：
 * - UVC_VS_FORMAT_UNCOMPRESSED (0x04): 未压缩格式（YUV、RGB等）
 * - UVC_VS_FORMAT_MJPEG (0x06): MJPEG压缩格式
 * - UVC_VS_FORMAT_FRAME_BASED (0x10): 基于帧的压缩格式（H264、H265等）
 * - UVC_VS_FORMAT_STREAM_BASED (0x12): 基于流的压缩格式
 * 
 * 参考：/usr/include/linux/usb/video.h
 */
typedef enum {
    UVC_FORMAT_UNKNOWN = 0,
    UVC_FORMAT_UNCOMPRESSED = 0x04,      /* UVC_VS_FORMAT_UNCOMPRESSED */
    UVC_FORMAT_MJPEG = 0x06,             /* UVC_VS_FORMAT_MJPEG */
    UVC_FORMAT_FRAME_BASED = 0x10,       /* UVC_VS_FORMAT_FRAME_BASED (H264/H265等) */
    UVC_FORMAT_STREAM_BASED = 0x12,      /* UVC_VS_FORMAT_STREAM_BASED */
} uvc_format_type_t;

/* ========================================================================== */
/* 数据结构定义                                                                */
/* ========================================================================== */

/**
 * UVC格式信息（用于枚举支持的格式）
 */
typedef struct {
    uint8_t format_index;      /* 格式索引（bFormatIndex） */
    uvc_format_type_t format_type;  /* 格式类型 */
    uint8_t format_guid[16];   /* 格式GUID */
    uint8_t num_frames;        /* 支持的帧描述符数量（分辨率/帧率组合数） */
} uvc_format_info_t;

/**
 * UVC分辨率信息（用于枚举支持的分辨率）
 */
typedef struct {
    uint8_t frame_index;       /* 帧索引（bFrameIndex） */
    uint16_t width;            /* 分辨率宽度 */
    uint16_t height;           /* 分辨率高度 */
    uint32_t frame_intervals[8]; /* 支持的帧间隔列表（100ns单位） */
    int num_frame_intervals;   /* 支持的帧间隔数量 */
    uint32_t min_bitrate;      /* 最小比特率 */
    uint32_t max_bitrate;      /* 最大比特率 */
} uvc_resolution_info_t;

/**
 * UVC流配置信息
 * 由驱动层在Probe/Commit时更新，应用层只读
 * 
 * 设计说明：
 * - format_index: UVC描述符中的格式索引（bFormatIndex），PC端通过此索引选择格式
 *   这是UVC协议的一部分，用于在Probe/Commit请求中标识格式
 * - format_type: 格式类型（对应UVC规范的Format Descriptor Subtype）
 *   用于应用层识别格式类别（MJPEG、Frame Based、Uncompressed等）
 * - format_guid: 格式GUID（16字节），用于标识具体的格式变体
 *   - **Frame Based格式**：H264、H265等使用GUID标识
 *     例如H264的GUID: {34363248-0000-0010-8000-00AA00389B71}
 *   - **Uncompressed格式**：不同的YUV变体（YUY2、NV12、I420、M420等）也使用GUID标识
 *     这是UVC规范的要求，每种YUV格式都有对应的GUID
 *     例如YUY2的GUID: {59565955-0000-0010-8000-00AA00389B71} (0x59565955 = "YUY2")
 *     例如NV12的GUID: {3231564E-0000-0010-8000-00AA00389B71} (0x3231564E = "NV12")
 *   - **MJPEG格式**：通常不使用GUID（为全0），通过format_type即可识别
 */
typedef struct {
    /* ========== 格式标识 ========== */
    uint8_t format_index;      /* 格式索引（bFormatIndex）：描述符中的索引，1, 2, 3... */
    uvc_format_type_t format_type;  /* 格式类型：UVC_VS_FORMAT_* 子类型 */
    uint8_t format_guid[16];   /* 格式GUID：Frame Based格式（H264/H265）和Uncompressed格式（YUV变体）使用 */
    
    /* ========== 帧参数 ========== */
    uint8_t frame_index;       /* 帧索引（bFrameIndex）：对应分辨率/帧率组合 */
    uint16_t width;            /* 分辨率宽度（像素） */
    uint16_t height;           /* 分辨率高度（像素） */
    uint32_t frame_interval;   /* 帧间隔（100ns单位，例如333333=30fps） */
    uint32_t max_frame_size;   /* 最大帧大小（字节） */
    uint32_t min_bitrate;      /* 最小比特率（bps） */
    uint32_t max_bitrate;      /* 最大比特率（bps） */
    
    /* ========== 流状态 ========== */
    bool is_streaming;         /* 是否正在流传输 */
} uvc_stream_config_t;

/**
 * UVC流上下文
 * 应用层创建并注册，驱动层使用
 */
struct uvc_stream_context {
    /* ========== 只读字段（由驱动层更新） ========== */
    uvc_stream_config_t config;  /* 当前流配置 */
    
    /* ========== 应用层实现的回调接口 ========== */
    /**
     * 获取下一帧数据
     * @param ctx: Stream Context指针
     * @param frame: 输出帧数据指针（必须指向有效的帧数据）
     * @param frame_sz: 输出帧大小（字节）
     * @return: 0=成功, -1=失败或暂时无数据
     * 
     * 注意：
     * - 此函数在驱动线程中被调用，不应包含阻塞操作
     * - 返回的帧数据必须保持有效，直到下次调用
     * - 如果暂时无数据，返回-1，驱动层会保持UVC链路
     * - 可以通过 ctx->config 查询当前格式/分辨率
     */
    int (*get_frame)(struct uvc_stream_context *ctx,
                     uint8_t **frame, int *frame_sz);
    
    /**
     * 配置变更通知（可选）
     * @param ctx: Stream Context指针
     * @param new_config: 新的配置信息
     * @return: 0=成功, -1=失败（可能导致流停止）
     * 
     * 注意：
     * - 此函数在驱动线程中被调用，不应包含长时间阻塞操作
     * - 应用层可以在这里重新初始化编码器/数据源
     * - 如果返回-1，驱动层可能会停止流传输
     */
    int (*on_config_changed)(struct uvc_stream_context *ctx,
                            const uvc_stream_config_t *new_config);
    
    /**
     * 流开关通知（可选，用于兼容旧接口）
     * @param ctx: Stream Context指针
     * @param is_turn_on: true=PC开启流, false=PC关闭流
     * @return: 0=成功, -1=失败
     */
    int (*on_stream_switch)(struct uvc_stream_context *ctx,
                            bool is_turn_on);
    
    /* ========== 应用层私有数据 ========== */
    void *priv;  /* 应用层可以存储自己的数据 */
    
    /* ========== 内部字段（驱动层使用，应用层不应访问） ========== */
    void *priv_driver;  /* 驱动层内部数据（不透明指针，应用层不应访问） */
};

/* ========================================================================== */
/* 旧API回调函数类型定义（向后兼容）                                          */
/* ========================================================================== */

/**
 * 旧API：获取帧数据回调函数类型
 * @deprecated 使用 struct uvc_stream_context 替代
 */
typedef int (*uvc_get_frame_cb_t)(uint8_t **frame, int *frame_sz);

/**
 * 旧API：流开关回调函数类型
 * @deprecated 使用 struct uvc_stream_context 替代
 */
typedef int (*uvc_switch_cb_t)(bool in_on);

/* ========================================================================== */
/* 应用层API（新接口）                                                         */
/* ========================================================================== */

/**
 * 注册UVC流上下文
 * @param ctx: Stream Context指针（必须由应用层分配并初始化）
 * @return: 0=成功, -1=失败
 * 
 * 注意：
 * - ctx必须通过malloc或静态分配
 * - ctx->get_frame 必须实现
 * - ctx->on_config_changed 和 ctx->on_stream_switch 可选
 * - 注册后，ctx由驱动层管理，应用层不应释放
 */
int hcusb_gadget_uvc_register_stream(struct uvc_stream_context *ctx);

/**
 * 注销UVC流上下文
 * @param ctx: Stream Context指针
 * @return: 0=成功, -1=失败
 * 
 * 注意：
 * - 注销后，ctx可以安全释放
 */
void hcusb_gadget_uvc_unregister_stream(struct uvc_stream_context *ctx);

/**
 * 查询当前流配置（只读）
 * @param ctx: Stream Context指针
 * @param config: 输出配置信息
 * @return: 0=成功, -1=失败
 */
int hcusb_gadget_uvc_get_stream_config(struct uvc_stream_context *ctx,
                                      uvc_stream_config_t *config);

/**
 * 查询UVC gadget支持的格式列表
 * @param formats: 输出格式数组（由调用者分配）
 * @param max_count: 格式数组的最大容量
 * @param actual_count: 输出实际格式数量
 * @return: 0=成功, -1=失败
 * 
 * 注意：
 * - formats数组由调用者分配，建议至少分配16个元素
 * - actual_count返回实际支持的格式数量
 * - 每个格式包含format_index、format_type、format_guid等信息
 */
int hcusb_gadget_uvc_enum_formats(uvc_format_info_t *formats,
                                  int max_count, int *actual_count);

/**
 * 查询指定格式支持的分辨率和帧率列表
 * @param format_index: 格式索引（bFormatIndex）
 * @param resolutions: 输出分辨率数组（由调用者分配）
 * @param max_count: 分辨率数组的最大容量
 * @param actual_count: 输出实际分辨率数量
 * @return: 0=成功, -1=失败
 * 
 * 注意：
 * - 每个分辨率项包含width、height、支持的帧率列表等信息
 */
int hcusb_gadget_uvc_enum_resolutions(uint8_t format_index,
                                     uvc_resolution_info_t *resolutions,
                                     int max_count, int *actual_count);

/**
 * 设置指定格式和帧索引的分辨率和帧率（用于描述符）
 * @param format_index: 格式索引（bFormatIndex），通过hcusb_gadget_uvc_enum_formats()查询获得
 * @param frame_index: 帧索引（bFrameIndex），通过hcusb_gadget_uvc_enum_resolutions()查询获得
 *                     当前单分辨率设计下通常为1，但API设计考虑未来多分辨率扩展
 * @param width: 宽度（像素）
 * @param height: 高度（像素）
 * @param fps: 帧率（fps）
 * @return: 0=成功, -1=失败
 * 
 * 注意：
 * - **必须在USB初始化之前调用**（在hcusb_gadget_uvc_init_v2()之前）
 * - format_index是UVC描述符中的格式索引（bFormatIndex），不是format_type
 * - frame_index是帧描述符索引（bFrameIndex），用于标识同一格式下的不同分辨率选项
 * - 此函数更新描述符中对应的Frame Descriptor，不影响已注册的Stream Context
 */
int hcusb_gadget_uvc_set_resolution(uint8_t format_index, uint8_t frame_index,
                                   uint16_t width, uint16_t height, uint8_t fps);

/**
 * 初始化UVC gadget（新接口）
 * @param udc_name: UDC名称（NULL表示使用默认）
 * @return: 0=成功, -1=失败
 * 
 * 注意：
 * - **必须在调用此函数之前配置所有格式**（使用 hcusb_gadget_uvc_set_resolution()）
 * - 初始化后，描述符会被固定，无法再修改格式配置
 * - 然后注册Stream Context
 * - 最后切换到peripheral模式
 */
int hcusb_gadget_uvc_init_v2(const char *udc_name);

/**
 * 反初始化UVC gadget（新接口）
 * 
 * 注意：
 * - 会自动注销所有注册的Stream Context
 */
void hcusb_gadget_uvc_deinit_v2(void);

/* ========================================================================== */
/* 应用层API（旧接口，向后兼容）                                               */
/* ========================================================================== */

/**
 * 初始化UVC gadget（旧接口）
 * @param switch_hook: 流开关回调函数
 * @param get_frame_hook: 获取帧数据回调函数
 * @return: 0=成功, -1=失败
 * 
 * @deprecated 使用 hcusb_gadget_uvc_init_v2() 和 hcusb_gadget_uvc_register_stream() 替代
 */
int hcusb_gadget_uvc_init(uvc_switch_cb_t switch_hook,
                          uvc_get_frame_cb_t get_frame_hook);

/**
 * 反初始化UVC gadget（旧接口）
 * 
 * @deprecated 使用 hcusb_gadget_uvc_deinit_v2() 替代
 */
void hcusb_gadget_uvc_deinit(void);

/**
 * 初始化UVC gadget（指定UDC，旧接口）
 * @param udc_name: UDC名称
 * @param switch_hook: 流开关回调函数
 * @param get_frame_hook: 获取帧数据回调函数
 * @return: 0=成功, -1=失败
 * 
 * @deprecated 使用 hcusb_gadget_uvc_init_v2() 和 hcusb_gadget_uvc_register_stream() 替代
 */
int hcusb_gadget_uvc_specified_init(const char *udc_name,
                                    uvc_switch_cb_t switch_hook,
                                    uvc_get_frame_cb_t get_frame_hook);

/**
 * 设置分辨率（旧接口，仅MJPEG格式）
 * @param wWidth: 宽度（像素）
 * @param wHeight: 高度（像素）
 * @return: 0=成功, -1=失败
 * 
 * @deprecated 使用 hcusb_gadget_uvc_set_resolution() 替代
 */
int hcusb_gadget_uvc_resolution_setting(uint16_t wWidth, uint16_t wHeight);

/**
 * 设置H264格式的分辨率和帧率
 * 使用统一的配置管理机制，自动同步到所有使用这些参数的地方：
 * 1. 帧描述符（hc_uvc_frame_h264_1920_1080）
 * 2. Extension Unit响应（h264_golden_config）
 * 3. Probe/Commit响应（intf1中的dwFrameInterval、dwMaxVideoFrameSize等）
 * 
 * @param wWidth: 宽度（像素）
 * @param wHeight: 高度（像素）
 * @param fps: 帧率（fps，例如30表示30fps）
 * @return: 0表示成功，-1表示失败
 * 
 * @deprecated 使用 hcusb_gadget_uvc_set_resolution() 替代
 */
int hcusb_gadget_uvc_h264_setting(uint16_t wWidth, uint16_t wHeight, uint8_t fps);

/**
 * 设置MJPEG格式的分辨率和帧率
 * 使用统一的配置管理机制，自动同步到所有使用这些参数的地方：
 * 1. 帧描述符（hc_uvc_frame_mjpeg）
 * 2. Probe/Commit响应（intf1中的dwFrameInterval、dwMaxVideoFrameSize等）
 * 
 * @param wWidth: 宽度（像素）
 * @param wHeight: 高度（像素）
 * @param fps: 帧率（fps，例如30表示30fps）
 * @return: 0表示成功，-1表示失败
 */
int hcusb_gadget_uvc_mjpeg_setting(uint16_t wWidth, uint16_t wHeight, uint8_t fps);

#endif /* __HCUSB_GADGET_UVC_H__ */
