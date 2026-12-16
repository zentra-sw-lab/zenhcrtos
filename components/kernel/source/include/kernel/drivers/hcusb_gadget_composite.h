/* SPDX-License-Identifier: GPL-2.0 */
/*
 * hcusb_gadget_composite.h - HcRTOS USB Composite Manager 应用层公共头文件
 *
 * 用法：应用层填写各 function 的参数结构体，然后声明一个 hcusb_composite_gadget
 * 并调用 hcusb_composite_init() 即可自由组合任意 USB function。
 *
 * 示例（UVC + UAC1 音视频复合）：
 *
 *   static struct hcusb_uvc_cfg uvc = {
 *       .streaming_maxpacket = 3072,
 *       .stream_ctx = &my_stream_ctx,
 *   };
 *   static struct hcusb_uac1_cfg uac = {
 *       .mic_ctx = &my_mic_ctx,
 *       .spk_ctx = &my_spk_ctx,
 *       .switch_cb = my_switch_cb,
 *   };
 *   static struct hcusb_composite_gadget gadget = {
 *       .idVendor  = 0xABCD,
 *       .idProduct = 0x0001,
 *       .functions = {
 *           { .type = &hcusb_func_uvc,  .cfg = &uvc },
 *           { .type = &hcusb_func_uac1, .cfg = &uac },
 *       },
 *       .num_functions = 2,
 *   };
 *   hcusb_composite_init("musb-hdrc.0", &gadget);
 */

 #ifndef __HCUSB_GADGET_COMPOSITE_H__
 #define __HCUSB_GADGET_COMPOSITE_H__
 
 #include <linux/types.h>
//  #include <linux/usb/ch9.h>
 #include <stdbool.h>
 #include <stdint.h>
 #include <kernel/drivers/hcusb_gadget_uvc.h>
 #include <kernel/drivers/hcusb_gadget_winusb.h>

 
#ifndef USB_CONFIG_ATT_ONE
#define USB_CONFIG_ATT_ONE		(1 << 7)	/* must be set */
#endif
#ifndef USB_CONFIG_ATT_SELFPOWER
#define USB_CONFIG_ATT_SELFPOWER	(1 << 6)	/* self powered */
#endif
#ifndef USB_CONFIG_ATT_WAKEUP
#define USB_CONFIG_ATT_WAKEUP		(1 << 5)	/* can wakeup */
#endif
#ifndef USB_CONFIG_ATT_BATTERY
#define USB_CONFIG_ATT_BATTERY		(1 << 4)	/* battery powered */
#endif

 
 /* =========================================================================
  * 前向声明（内部类型，应用层通过指针引用即可）
  * ========================================================================= */
 struct hcusb_func_type;
 
 /* =========================================================================
  * UVC function 参数
  * ========================================================================= */
 
 /**
  * hcusb_uvc_cfg - UVC function 配置参数
  *
  * 数值参数约定：0 表示使用 Kconfig / weak 函数的默认值。
  *
  * 回调路径二选一：
  *   - 新接口（推荐）：填写 stream_ctx，驱动通过 uvc_stream_context 接收帧数据
  *   - 旧接口（兼容）：填写 get_frame_cb + switch_cb
  */
 struct hcusb_uvc_cfg {
     uint32_t streaming_maxpacket;       /* ISO 流端点最大包大小，0 = Kconfig 默认 */
     uint32_t streaming_interval;        /* 微帧间隔，0 = 默认 1 */
 
     /* ---- 新接口（v2）---- */
     struct uvc_stream_context *stream_ctx;  /* 若非 NULL，走 v2 路径 */
 
     /* ---- 旧接口（向后兼容）---- */
     uvc_get_frame_cb_t  get_frame_cb;   /* 获取帧数据回调 */
     av_switch_cb_t      switch_cb;      /* 流开关回调 */
 };
 
 /* =========================================================================
  * UAC1 function 参数
  * ========================================================================= */
 
 /* UAC v2 上下文前向声明（来自 hcusb_gadget_uac.h，如已 include 则忽略） */
 struct uac_microphone_context;
 struct uac_speaker_context;
 
 /*
  * 旧接口回调类型，在 hcusb.h 和 porting.h 中均有定义。
  * 若两者均未 include（如纯驱动构建环境），在此补充定义，保持头文件自洽。
  */
 /* 仅在 hcusb.h 未被 include 时定义（如纯驱动构建环境），避免与 hcusb.h 中的定义冲突 */
 #ifndef __HCUSB_H__
 typedef int (*uac_microphone_cb_t)(uint8_t **frame, int *frame_sz);
 typedef int (*uac_speaker_cb_t)(uint8_t *frame, int frame_sz);
 #endif
 
 /**
  * hcusb_uac1_cfg - UAC1 function 配置参数
  *
  * Playback 方向 = USB IN = 麦克风（device 向 host 发送音频）
  * Capture  方向 = USB OUT = 扬声器（host 向 device 发送音频）
  *
  * 方向开关约定：
  *   - mic_ctx == NULL : 禁用麦克风方向（USB IN）
  *   - spk_ctx == NULL : 禁用扬声器方向（USB OUT）
  *
  * 采样率/通道/位深参数由 UAC 内部参数管理层维护（v2 config 回调同步），
  * 这里不再向应用层暴露 p_* / c_* 裸参数，避免双配置不一致。
  */
struct hcusb_uac1_cfg {
    /* ---- 新接口（v2，可选）---- */
    struct uac_microphone_context *mic_ctx;
    struct uac_speaker_context    *spk_ctx;

    /* ---- 旧接口（向后兼容，与 v2 二选一）---- */
    uac_microphone_cb_t mic_cb;
    uac_speaker_cb_t    spk_cb;
    av_switch_cb_t      switch_cb;

    const char          *function_name; /* UAC gadget function name */
};
 
 /* =========================================================================
  * MSC (Mass Storage) function 参数
  * ========================================================================= */
 #define HCUSB_MSC_MAX_LUNS  8
 
 /**
  * hcusb_msc_cfg - MSC function 配置参数
  *
  * 框架默认（应用层 memset 0 后未设置时）：removable=true, cdrom=false, ro=false，
  * 便于 PC 端识别盘符。应用层可显式设置以覆盖。
  */
 struct hcusb_msc_cfg {
     const char *lun_paths[HCUSB_MSC_MAX_LUNS]; /* 后备块设备/文件路径 */
     int         num_luns;                       /* 有效 LUN 数量，最多 HCUSB_MSC_MAX_LUNS */
     bool        removable;                      /* LUN 是否声明为可移除介质 */
     bool        cdrom;                          /* 是否模拟 CD-ROM */
     bool        ro;                             /* 是否只读 */
 };
 
 /* =========================================================================
  * HID function 参数
  * ========================================================================= */
 
 /**
  * hcusb_hid_cfg - HID function 配置参数
  */
 struct hcusb_hid_feature_report {
     uint8_t  report_id;       /* Feature report ID */
     uint16_t feature_length;   /* Feature report length, including report_id */
    uint8_t  feature_report[]; /* Feature report payload returned to Host */
};

#define HCUSB_HID_REPORT_TYPE_INPUT   1
#define HCUSB_HID_REPORT_TYPE_OUTPUT  2
#define HCUSB_HID_REPORT_TYPE_FEATURE 3

typedef int (*hcusb_hid_get_report_cb_t)(uint8_t report_type,
                                         uint8_t report_id,
                                         uint8_t *buf,
                                         uint16_t buf_len,
                                         uint16_t *report_len,
                                         void *priv);
typedef int (*hcusb_hid_set_report_cb_t)(uint8_t report_type,
                                         uint8_t report_id,
                                         const uint8_t *buf,
                                         uint16_t len,
                                         void *priv);

struct hcusb_hid_cfg {
    const uint8_t *report_desc;         /* HID Report Descriptor 数据 */
    uint16_t       report_desc_length;  /* Report Descriptor 长度（字节） */
    uint16_t       report_length;       /* 单次 IN report 长度（字节） */
    uint8_t        subclass;            /* 0 = no subclass, 1 = boot interface */
    uint8_t        protocol;            /* 0 = none, 1 = keyboard, 2 = mouse */
    const char    *device_name;         /* NULL = hidg-kbd/mouse/other */
    uint8_t        feature_cnt;         /* Optional feature report count */
    struct hcusb_hid_feature_report **features; /* Optional static feature reports */
    hcusb_hid_get_report_cb_t get_report_cb; /* Optional dynamic GET_REPORT handler */
    hcusb_hid_set_report_cb_t set_report_cb; /* Optional SET_REPORT handler */
    void *priv;                         /* Private callback context */
};

/* =========================================================================
 * CDC ACM function 参数
 * ========================================================================= */

#define HCUSB_ACM_PORT_AUTO (-1)

struct hcusb_acm_line_coding {
    uint32_t baud_rate;
    uint8_t stop_bits;
    uint8_t parity;
    uint8_t data_bits;
};

/**
 * hcusb_acm_cfg - CDC ACM function 配置参数
 *
 * cfg == NULL 时使用全部驱动默认值并自动分配端口。
 * 非 NULL cfg 时，function_name、control_interface_name 和
 * data_interface_name 分别在对应字段为 NULL 时使用 "CDC Serial"、
 * "CDC Abstract Control Model (ACM)" 和 "CDC ACM Data"。
 * 非 NULL cfg 时，port_num == HCUSB_ACM_PORT_AUTO（-1）表示自动分配，
 * port_num == 0 明确选择 port 0。
 * 非 NULL cfg 时，除 port_num 外的数值字段为 0 时使用默认值：
 * baud_rate=9600、stop_bits=USB_CDC_1_STOP_BITS、
 * parity=USB_CDC_NO_PARITY、data_bits=8；rx_buffer_size 和
 * tx_buffer_size（rings）为 4096；rx_request_count 和
 * tx_request_count（requests）为 16；notify_interval_ms（notify）为 32。
 * 配置结构体及其中的字符串指针须在 hcusb_composite_deinit() 返回前保持有效。
 */
struct hcusb_acm_cfg {
    const char *function_name;
    const char *control_interface_name;
    const char *data_interface_name;
    int port_num;
    struct hcusb_acm_line_coding initial_line_coding;
    uint32_t rx_buffer_size;
    uint32_t tx_buffer_size;
    uint16_t rx_request_count;
    uint16_t tx_request_count;
    uint16_t notify_interval_ms;
};

 /* =========================================================================
  * Composite Gadget 描述符
  * ========================================================================= */
 #define HCUSB_COMPOSITE_MAX_FUNCTIONS  8

 /**
  * hcusb_function_slot - 单个 function 槽位
  * @type: 指向 function 类型适配器（如 &hcusb_func_uvc）
  * @cfg:  指向 function 参数结构体（如 &my_uvc_cfg）
  */
 struct hcusb_function_slot {
     const struct hcusb_func_type *type;
     const void                   *cfg;
 };
 
 /**
  * hcusb_composite_gadget - 应用层组合描述符
  *
  * 使用方式：
  *   1. 静态或动态分配此结构体（保证 init 期间有效）
  *   2. 填写设备/配置描述符参数（均可置 0/NULL 使用默认值）
  *   3. 填写 functions[] 数组和 num_functions
  *   4. 调用 hcusb_composite_init()
  *
  * 注意：_fi / _f / _priv 为驱动内部字段，**应用层不得访问**。
  */
 struct hcusb_composite_gadget {
     /* ---- 设备/配置描述符参数（0/NULL = 使用默认值）---- */
     uint16_t    idVendor;       /* 0 = get_config_usb_gadget_vid() */
     uint16_t    idProduct;      /* 0 = get_config_usb_gadget_pid() */
     const char *manufacturer;   /* NULL = "HcChip" */
     const char *product;        /* NULL = "Composite Device" */
     const char *serial;         /* NULL = "20260318" */
     int         max_speed;      /* 0 = USB_SPEED_HIGH；取值见 enum usb_device_speed */
     const char *config_label;   /* NULL = "RTOS Composite" */
     uint8_t     config_bmAttributes; /* 0 = USB_CONFIG_ATT_ONE, bit7 is forced */
     uint16_t    config_max_power_ma; /* 0 = legacy default 250mA, unit is mA */
 
     /* ---- Function 槽位 ---- */
     struct hcusb_function_slot functions[HCUSB_COMPOSITE_MAX_FUNCTIONS];
     int num_functions;
 
     /* ---- 内部字段（驱动层使用，应用层禁止访问）---- */
     void *_fi[HCUSB_COMPOSITE_MAX_FUNCTIONS];   /* usb_function_instance* */
     void *_f[HCUSB_COMPOSITE_MAX_FUNCTIONS];    /* usb_function* */
     void *_priv;                                /* composite_manager 私有数据 */
 };
 
 /* =========================================================================
  * FunctionFS function 参数
  * ========================================================================= */
 
 /**
  * hcusb_ffs_cfg - FunctionFS function 配置参数
  *
  * FunctionFS 允许用户空间通过文件系统接口（/dev/ffs-<dev_name>/ep0 等）实现 USB 功能。
  * 设备枚举完成后，应用层打开 ep1/ep2 等进行数据 I/O。
  *
  * 注意：使用 FunctionFS function 时，调用 hcusb_composite_init() 之前须在独立
  * 任务中等待 /dev/ffs-<dev_name>/ep0 出现，然后写入描述符与字符串，否则初始化将超时失败。
  */
 struct hcusb_ffs_cfg {
     const char *dev_name;  /**< FFS 设备名称，NULL 时使用默认值 "loopback" */
     /* 内部字段：由 func_ffs 适配器在 pre_bind 中设置，应用层禁止访问 */
     void *_fi;
 };
 
 /* =========================================================================
  * Function 类型适配器指针（供应用层在 functions[] 中引用）
  * ========================================================================= */
 
 /** UVC function 适配器 */
 extern const struct hcusb_func_type hcusb_func_uvc;
 
 /** UAC1 function 适配器 */
 extern const struct hcusb_func_type hcusb_func_uac1;
 
 /** MSC function 适配器 */
 extern const struct hcusb_func_type hcusb_func_msc;
 
 /** HID function 适配器 */
 extern const struct hcusb_func_type hcusb_func_hid;
 
 /** FunctionFS function 适配器 */
 extern const struct hcusb_func_type hcusb_func_ffs;

 /** WinUSB function 适配器（v2 风格，使用 /dev/winusbN 节点） */
 extern const struct hcusb_func_type hcusb_func_winusb;

 /** CDC ACM function 适配器 */
 extern const struct hcusb_func_type hcusb_func_acm;

 /* =========================================================================
  * 公共 API
  * ========================================================================= */
 
 /**
  * hcusb_composite_init - 启动 USB Composite Gadget
  * @udc_name: UDC 控制器名称（如 "musb-hdrc.0"），NULL 时使用系统默认 UDC
  * @gadget:   已填写完毕的 hcusb_composite_gadget 描述符
  *
  * 返回值：0 = 成功，负值 = 错误码
  *
 * 注意：先调用本函数创建并注册 gadget，再通过 hcusb_set_mode() 将对应端口
 * 切换为 PERIPHERAL 模式；停止时先 deinit，再切回 HOST。
  */
 int hcusb_composite_init(const char *udc_name,
                          struct hcusb_composite_gadget *gadget);
 
 /**
  * hcusb_composite_deinit - 停止 USB Composite Gadget
  * @gadget: 传入与 hcusb_composite_init() 相同的描述符指针
  *
  * 断开 USB 连接并清理所有已分配的内部资源。
  */
 void hcusb_composite_deinit(struct hcusb_composite_gadget *gadget);
 
 #endif /* __HCUSB_GADGET_COMPOSITE_H__ */
