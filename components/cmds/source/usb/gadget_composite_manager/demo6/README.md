# demo6: UAC1 Speaker + HID Multi-Touch Panel

`demo6` 演示如何基于 USB Composite Manager 框架，把两个不同的 USB gadget function 组合成一个复合设备：

- UAC1 Speaker function：PC 端把板端识别为 USB 播放设备，PC 播放的 PCM 音频由板端保存成 WAV 文件。
- HID function：板端把真实触摸屏 input event 转换成 HID multi-touch report，或者用调试命令发送合成触摸报文。

代码入口：

- 主 demo：`speaker_with_hid_tp.c`
- HID 调试发送器：`hid_tp_debug_square.c`
- 构建入口：上一级 `Makefile`

更完整的框架和 UAC 说明可继续参考：

- `document/HcRTOS USB Gadget Composite Manager 用户使用说明.md`
- `document/HcRTOS USB Gadget UAC 用户使用说明.md`

## 快速运行

控制台命令注册在 `usb` 命令组下，实际使用时通常需要带上 `usb` 前缀：

```sh
usb g_cm_demo6 -p 0 /media/sda1/out.wav
usb g_cm_demo6 -p 0 -i /dev/input/event0 /media/sda1/out.wav
usb g_cm_demo6 -p 0 -n "xxxx USB Speaker" /media/sda1/out.wav
usb g_cm_demo6 -s
```

参数含义：

- `-p <port>`：选择 USB gadget 端口，默认 `0`，代码里通过 `get_udc_name()` 转成 UDC 名称。
- `-i </dev/input/eventN>`：指定真实触摸屏 input 设备。不传时 HID function 仍会枚举，但 demo 不会主动发送真实触摸报文。
- `-n <uac_name>`：配置 UAC gadget function 名称。不传时默认 `USB Audio Device`。
- `<wav_path>`：保存 PC 下发音频数据的 WAV 文件路径。
- `-s`：停止复合设备并释放资源。

如果手边没有触摸屏，可以先启动复合设备，再运行 HID 调试发送器：

```sh
usb g_cm_demo6 -p 0 /media/sda1/out.wav
usb g_cm_demo6_hid_debug
usb g_cm_demo6_hid_debug -2
usb g_cm_demo6 -s
```

`g_cm_demo6_hid_debug` 每 100 ms 发送一个 HID report。默认模式模拟一根手指从屏幕中心开始画一个 `200 x 200` 的正方形，走两圈后自动发送 release report 并退出；`-2` 模式会等待 1 秒后发送双指触摸移动报文，用于验证 Host 是否正确识别 multi-touch。它用于快速确认 PC 端是否枚举并接收 HID touch report。

## 从哪里看

建议按这个顺序阅读 `speaker_with_hid_tp.c`：

1. `demo6_setup()`
   这是主入口。它解析命令行参数，准备 UAC/HID 配置结构体，填充 `g_gadget.functions[]`，然后调用 `hcusb_composite_init()` 创建复合设备。

2. `g_tp_report_desc`
   这是 HID multi-touch 的自定义 report descriptor。它定义了 Host 看到的 HID 设备类型、Report ID、最多触点数、X/Y 坐标范围、Contact Count、Scan Time 等字段。

3. `tp_thread()`
   真实触摸屏转发线程。它打开 `-i` 指定的 `/dev/input/eventN`，读取 input event，并持续写 HID report 到 `/dev/hidg-other`。

4. `fill_hid_report()`
   把当前触摸状态填成 HID report buffer。这里的字段布局必须和 `g_tp_report_desc` 保持一致。

5. `demo6_prepare_spk()`、`spk_put_frame()`、`spk_on_config_changed()`、`spk_on_stream_switch()`
   这些函数负责 UAC speaker 侧的数据接收、WAV 保存和音频流状态通知。

## CM 组合方式

Composite Manager 的使用核心是准备一个 `struct hcusb_composite_gadget`，并在 `functions[]` 里列出要组合的 function：

```c
static struct hcusb_uac1_cfg uac_cfg;
static struct hcusb_hid_cfg hid_cfg;

uac_cfg.spk_ctx = &g_spk_ctx->ctx;
uac_cfg.function_name = g_uac_function_name;

hid_cfg.report_desc = g_tp_report_desc;
hid_cfg.report_desc_length = sizeof(g_tp_report_desc);
hid_cfg.report_length = demo6_REPORT_LEN;
hid_cfg.feature_cnt = sizeof(g_tp_feature_reports) / sizeof(g_tp_feature_reports[0]);
hid_cfg.features = g_tp_feature_reports;

g_gadget.functions[0].type = &hcusb_func_uac1;
g_gadget.functions[0].cfg = &uac_cfg;
g_gadget.functions[1].type = &hcusb_func_hid;
g_gadget.functions[1].cfg = &hid_cfg;
g_gadget.num_functions = 2;
```

这里的意思是：

- `hcusb_func_uac1` 使用 `uac_cfg`，创建 UAC1 speaker function。
- `hcusb_func_hid` 使用 `hid_cfg`，创建 HID multi-touch function。
- `hcusb_composite_init(udc_name, &g_gadget)` 会把这些 function 作为同一个 USB composite gadget 枚举给 Host。
- `hcusb_set_mode(port, MUSB_PERIPHERAL)` 会让 USB 控制器进入 gadget/peripheral 模式，PC 开始枚举设备。

新增其他 function 时，通常也是准备对应的 `xxx_cfg`，然后继续往 `g_gadget.functions[]` 里追加。

## HID Multi-Touch

HID 部分有三件事最关键：

1. 定义 report descriptor。
2. 按 descriptor 准备 feature report。
3. 运行时按 descriptor 的格式写入 input report。

在 demo6 中，report descriptor 是 `g_tp_report_desc`。它通过 `hid_cfg` 传给 CM HID function：

```c
hid_cfg.report_desc = g_tp_report_desc;
hid_cfg.report_desc_length = sizeof(g_tp_report_desc);
hid_cfg.report_length = demo6_REPORT_LEN;
hid_cfg.feature_cnt = sizeof(g_tp_feature_reports) / sizeof(g_tp_feature_reports[0]);
hid_cfg.features = g_tp_feature_reports;
```

`g_tp_report_desc` 把设备声明为 Digitizer / Touch Screen，并定义了以下主要内容：

- `Report ID 0x91`：input report，用来上报最多 5 个触点的 Tip Switch、Touch Valid、Contact Identifier、X/Y、Width/Height、Contact Count 和 Scan Time。
- `Feature Report ID 0x08`：Contact Count Maximum，告诉 Host 这个触摸设备最多支持几个 contact。
- `Feature Report ID 0x0b`：vendor-defined certificate blob。部分 Windows 触摸枚举流程会读取这类 feature report；demo6 保留这段内容，是为了和旧 HID touch panel gadget 的行为保持一致。

CM HID function 会在枚举阶段处理 Host 的 HID 请求：

- `GET_DESCRIPTOR(HID/REPORT)`：返回 HID 描述符和 `g_tp_report_desc`。
- `GET_REPORT(FEATURE, 0x08/0x0b)`：返回 `hid_cfg.features` 中配置的静态 feature report。
- `SET_REPORT`：默认没有回调时保持旧行为并 stall；如果应用层配置 `set_report_cb`，则可以接收 Host 下发的 output/feature report。
- 动态 `GET_REPORT`：如果静态 feature report 不够用，也可以通过 `get_report_cb` 按 report type/report id 动态生成返回数据。

用户如果要开发自己的 HID gadget，不需要固定成触摸屏。可以自定义 `report_desc`，再按需要配置 `subclass`、`protocol`、`device_name`、静态 `features`，或者通过 `get_report_cb/set_report_cb` 实现更复杂的 feature/output report 行为。例如一个 report descriptor 同时包含触摸屏、鼠标、键盘等不同 report ID 时，应用层只要保证写入 `/dev/hidg-other` 的 report 格式和 descriptor 一致即可。

运行时，真实触摸屏输入链路大致是：

```text
/dev/input/eventN
    -> tp_thread()
    -> read_input_events()
    -> update contact state
    -> fill_hid_report()
    -> write(/dev/hidg-other, report, demo6_REPORT_LEN)
    -> PC Host
```

其中几个关键函数如下：

- `read_input_frame()`：从 `-i /dev/input/eventN` 读取一帧 input event，通常以 `EV_SYN/SYN_REPORT` 作为一帧结束。
- `update_contact_status()`：解析 `ABS_MT_SLOT`、`ABS_MT_TRACKING_ID`、`ABS_MT_POSITION_X/Y` 等 multitouch event，更新每个 slot/contact 的当前状态。
- `fill_hid_report()`：把当前 contact 状态转换成 HID input report。这里会填充 `Report ID 0x91`、每个 contact 的 flags/id/x/y/width/height，以及本帧实际按下的 `contact_count`。
- `cleanup_contact_status()`：在一帧 report 写出后清理需要释放的 contact 状态。

开发时要注意：

- `demo6_REPORT_ID`、`demo6_CONTACT_TOTAL`、`demo6_REPORT_LEN` 必须和 descriptor/report 结构匹配。demo6 当前源码沿用了 demo6 的宏名前缀，只是命令名和目录已经是 demo6。
- 坐标范围由 `demo6_TP_WIDTH` 和 `demo6_TP_HEIGHT` 定义，Host 会按 descriptor 里的逻辑范围理解触摸坐标。
- 如果修改 `struct tp_report` 或触点字段，通常也需要同步修改 `g_tp_report_desc`。
- 如果修改 feature report ID、长度或内容，需要同步修改 descriptor 中的 `Feature` 项和 `g_tp_feature_reports`。
- `feature_report` 数据由 CM HID 适配层在初始化时拷贝到驱动侧，应用层静态数组不需要在 gadget 运行期间额外维护生命周期。
- 不带 `-i` 时不会启动真实触摸线程；此时可以用 `g_cm_demo6_hid_debug` 验证 HID function 本身是否正常。

调试命令提供两种模式：

```sh
usb g_cm_demo6_hid_debug
usb g_cm_demo6_hid_debug -2
```

- 默认模式：单指画正方形，适合快速确认 HID input report 是否能被 Host 接收。
- `-2`：双指触摸移动，适合确认 feature report 和 multi-touch 枚举是否完整。命令启动后会先等待 1 秒，方便在 PC 端切换到画板或触摸测试工具。

## UAC Speaker

UAC speaker 部分的目标是让 PC 把设备识别为播放设备，并把 PC 播放出来的 PCM 数据交给板端处理。demo6 中板端处理方式是保存为 WAV 文件。

应用层主要配置点在 `uac_cfg` 和 `g_spk_ctx->ctx`：

```c
uac_cfg.spk_ctx = &g_spk_ctx->ctx;
uac_cfg.function_name = g_uac_function_name;

g_spk_ctx->ctx.put_frame = spk_put_frame;
g_spk_ctx->ctx.on_config_changed = spk_on_config_changed;
g_spk_ctx->ctx.on_stream_switch = spk_on_stream_switch;
```

这些字段的意义：

- `spk_ctx` 非空表示启用 speaker 方向。demo6 没有配置 `mic_ctx`，所以它不是麦克风设备。
- `function_name` 是 UAC gadget function 的名字，Host 端可能会用它作为音频 function/interface 名称。
- `put_frame` 是音频数据回调。Host 下发 PCM 数据后，UAC 驱动会调用 `spk_put_frame()`，demo6 在这里把数据写入 WAV 文件。
- `on_config_changed` 用来通知当前音频格式，例如采样率、通道数、位宽和 streaming 状态。
- `on_stream_switch` 用来通知播放流开启或关闭。

数据流程大致是：

```text
PC 播放音频
    -> USB OUT endpoint
    -> UAC1 speaker function
    -> uac_speaker_context.put_frame
    -> spk_put_frame()
    -> WAV file
```

UAC speaker 的音频格式包括采样率、通道数、位宽等。当前 CM UAC1 适配层主要使用驱动/Kconfig 默认参数生成描述符，Host 枚举后会按支持的 alternate setting 选择实际播放格式。demo6 通过 `spk_on_config_changed()` 获取 Host 当前选择的格式，并用它更新 WAV header 信息。

如果需要调整 UAC 支持的音频格式，建议先阅读：

- `document/HcRTOS USB Gadget UAC 用户使用说明.md`
- `document/HcRTOS USB Gadget Composite Manager 用户使用说明.md`
- `output/build/usbdriver-*/drivers/usb/gadget/composite_manager/func_uac1.c`
- `output/build/usbdriver-*/drivers/usb/gadget/function/f_uac1.c`

## HID 扩展建议

当前 Composite Manager 的 HID 适配器使用通用 `hid` function，设备节点为 `/dev/hidg-other`。它已经支持应用层传入自定义 report descriptor、静态 feature report、subclass/protocol/device_name，以及可选的 `GET_REPORT/SET_REPORT` 回调。

后续如果客户需要更复杂的 HID 设备，推荐优先按这个方向扩展应用层 demo：

- 一个 HID interface 内支持多个 report ID，例如 touch + mouse + keyboard。
- 为不同 report ID 准备不同长度和格式的 input report，并确保 `report_length` 能覆盖写入的最大 report 长度。
- 静态 feature report 用 `hid_cfg.features` 配置；需要运行时变化的 feature/output report 用 `get_report_cb` 和 `set_report_cb` 处理。
- 如果要做 boot keyboard 或 boot mouse，再配置 `hid_cfg.subclass` 和 `hid_cfg.protocol`。
