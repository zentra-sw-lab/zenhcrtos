# HBT 应用层 API 测试程序

## 概述

本目录为 HBT（HCRTOS Bluetooth）应用层 API 的交互式测试程序，通过控制台命令逐条调用封装 API，用于验证蓝牙栈功能与回归测试。

## 构建与运行

- **构建**：在工程根目录执行 `make cmds-rebuild`，会编译并安装 `cmds` 组件（含本测试程序）。
- **运行**：在 RTOS 控制台输入：
  ```text
  > bt_api_test
  ```
  进入后输入 `help` 可查看所有命令；输入 `quit` 或 `exit` 退出。

## 地址格式

所有需要设备地址的命令均使用 **AA:BB:CC:DD:EE:FF** 格式（大写十六进制、冒号分隔）。例如：`connect AA:BB:CC:DD:EE:FF`。

## 启动顺序

**必须先执行 `enable` 再执行 `init`**：先开启蓝牙适配器，再初始化栈并注册 A2DP/HFP 等。若先执行 `init` 而适配器未开启，会提示先运行 `enable` 后再执行 `init`。

---

## 命令分类：共用 / EDR 专用 / BLE 专用

输入 **help** 时每条命令前会显示 `[common]`、`[EDR]` 或 `[BLE]`。含义如下：

### 共用命令（common）

不区分传输类型，适配器或设备级操作，EDR 与 BLE 均可使用：

| 类型 | 命令 |
|------|------|
| 程序 | help, quit, exit, bg |
| 适配器 | init, enable, disable, getname, setname, getaddr, isenabled, getscanmode |
| 设备/配对 | bonded, clear, discoverable, connect, disconnect, isconnected, getinfo, unbond |
| 连接列表 | **connlist**（同时列出 EDR + BLE 当前连接） |
| 调试 | dump, trace |

说明：**connect** 为经典蓝牙 ACL；**disconnect** 会同时尝试经典 ACL 与 BLE 断开（BLE 连接如 bletest 后手机连入也可用 disconnect 断开）；**isconnected** / **getinfo** 可查任意已连接设备（含 BLE）；**bonded** / **unbond** 对 EDR 与 BLE 配对均有效。

### EDR 专用（经典蓝牙）

仅用于经典蓝牙（扫描、发现、SDP、AVRCP、EIR、COD 等）：

| 类型 | 命令 |
|------|------|
| 发现 | scan, scanstop, isdiscovering, list |
| 设备属性 | getcod, setcod, eirset, eirget, eirparse |
| 配对 | pair |
| SDP | sdpadd, sdpremove, sdpquery |
| AVRCP | play, pause, next, prev, testcoverart |

### BLE 专用（低功耗）

仅用于 BLE（扫描、连接、GATT、广播、白名单等）：

| 类型 | 命令 |
|------|------|
| 适配器 | setappearance |
| 扫描 | blescan, blescanstop, blescanning, blewhitelist |
| 连接 | bleconnect, bledisconnect, bleconn, bleconndisc, bleconninfo, bleconnparam, blerssi, blepair |
| 广播 | bleadvertise, bleadvertisestop, isbleadv |
| 综合 | bletest |
| GATT 服务端 | gattadd, gattreadcb, gattwritecb, gattnotify, gattindicate |
| GATT 客户端 | gattdiscsvc, gattdiscchar, gattread, gattwrite, gattsubscribe, gattmtu |
| 配对 | passkey |

---

## BLE 测试流程：先 bletest，手机连接，再用其它命令

典型用法：**enable** → **init** → **bletest**，然后手机扫描并连接本机。此时**本机是 GATT 服务端（从机）**，手机是 GATT 客户端。

在此场景下：

- **可直接使用的命令**（不依赖 GATT 客户端初始化）：
  - **connlist**：列出当前 EDR + BLE 连接（含手机连我们的那条）
  - **bleconninfo** \<addr\>：查看该连接的间隔、MTU 等
  - **bledisconnect** / **bleconndisc** \<addr\>：断开该 BLE 连接（已支持“手机连我们”的断开）
  - **gattmtu** \<addr\>：会显示**当前 MTU**（MTU 由手机端协商，本机仅展示）
  - **passkey** \<addr\> \<code\>：配对时输入 6 位数字
  - **bonded** / **unbond** \<addr\>：查看/删除配对（unbond 请用 **bonded** 列表里显示的地址）
  - **gattnotify** / **gattindicate**：向已连接的手机推送特征值（服务端操作）

- **会报 "Bluetooth not ready" 的命令**（依赖 GATT 客户端初始化，本流程未初始化）：
  - **bleconnect** \<addr\>：以 GATT 客户端身份发起连接（本流程是手机连我们，无需本机 bleconnect）
  - **gattdiscsvc** \<addr\>：发现远端 GATT 服务
  - **gattdiscchar** \<addr\> \<svc_handle\>：发现远端特征
  - **gattread** \<addr\> \<handle\>：读远端特征
  - **gattwrite** \<addr\> \<handle\> \<hex\>：写远端特征
  - **gattsubscribe** \<addr\> \<handle\>：订阅远端 Notify  
  以上均为“我们连别人”时的 GATT 客户端操作；手机连我们时由手机端做发现/读写，本机无需调用。
- **gattmtu** \<addr\>：本流程下**不会**再报 "Bluetooth not ready"，会改为显示当前 MTU；只有“请求更大 MTU”需先 **bleconnect** 到对方后再用。

若要先做“我们连别人”再测上述命令，流程为：**blescan** → **bleconnect** \<addr\> → **gattdiscsvc** / **gattread** / **gattwrite** / **gattmtu** 等。

---

## 命令参考

以下按功能分类列出每条命令的**功能说明**、**运行参数**和**预期结果**。

---

### 通用

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **help** | 显示所有命令及对应 API | 无 | 打印命令表（名称、说明、API）；提示参见 APP_API_TEST_PLAN.md |
| **quit** / **exit** | 退出测试程序 | 无 | 设置退出标志，主循环退出后打印 "Shutting down..." / "Goodbye!" |
| **bg** | 后台运行模式 | 无 | 设置 `bg_running=1`，无额外输出 |

---

### 适配器初始化与开关

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **enable** | 开启蓝牙适配器（**须最先执行**） | 无 | 成功：打印 "Bluetooth enable initiated"，随后回调上报 ON；失败：打印 "Failed to init adapter" 或 "Failed to enable" |
| **init** | 在 enable 之后执行：初始化栈并注册回调；若适配器已开启则继续初始化 A2DP Sink / HFP Client | 无 | 成功：打印 "Bluetooth adapter and stack initialized" 或 "A2DP/HFP profiles initialized"；若未先 enable：提示 "Run 'enable' first, then run 'init' again"；失败：打印 "Failed to init adapter: ..." |
| **disable** | 关闭蓝牙适配器 | 无 | 成功：打印 "Bluetooth disable initiated"；失败：打印 "Failed to disable: ..." |
| **getname** | 获取本地适配器名称 | 无 | 成功：打印 "Adapter name: xxx"；失败：打印 "Failed to get name: ..." |
| **setname** | 设置本地适配器名称 | `<name>` 必填 | 成功：打印 "Adapter name set to: xxx"；缺参：打印 "Usage: setname <name>"；失败：打印 "Failed to set name: ..." |
| **getaddr** | 获取本地适配器地址 | 无 | 成功：打印 "Adapter address: AA:BB:CC:DD:EE:FF"；失败：打印 "Failed to get address: ..." |
| **isenabled** | 查询适配器是否已开启 | 无 | 成功：打印 "Adapter enabled: yes" 或 "no"；失败：打印 "Failed to get enabled state: ..." |
| **getscanmode** | 获取当前扫描模式 | 无 | 成功：打印 "Scan mode: NONE/CONNECTABLE/CONNECTABLE_DISCOVERABLE (n)"；失败：打印 "Failed to get scan mode: ..." 。**注意**：扫描模式指**经典蓝牙**的可连接/可发现，与 BLE 广播无关；**如何确认结果**：先执行 `discoverable` 或 `discoverable 2`，再执行 `getscanmode`，若仍为 NONE(0) 则说明缓存未更新或栈未回传，当前输出不正确。 |
| **setappearance** | 设置 BLE 外观值 | `<val>` 0–65535 | 成功：打印 "BLE appearance set to 0xXXXX"；缺参/超范围：打印 "Usage: setappearance <0-65535> ..."；失败：打印 "Failed to set appearance: ..." |

---

### 经典蓝牙：发现与设备列表

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **scan** | 开始经典蓝牙设备发现 | 无 | 成功：打印 "Discovery started"；失败：打印 "Failed to start discovery: ..." |
| **scanstop** | 停止经典蓝牙发现 | 无 | 成功：打印 "Discovery stopped"；失败：打印 "Failed to stop discovery: ..." |
| **isdiscovering** | 查询经典蓝牙是否正在发现 | 无 | 成功：打印 "Discovering: yes" 或 "no"；失败：打印 "Failed to get discovering state: ..." |
| **list** | 列出当前已发现的设备 | 无 | 打印 "=== Classic Bluetooth Devices ===" 及设备列表（地址、名称、RSSI、COD）；无设备则仅表头 |
| **connlist** | 列出当前所有连接（EDR + BLE） | 无 | 先打印 Classic (EDR) 连接（遍历 bonded 查 is_connected），再打印 BLE 连接（mtu 等） |
| **bonded** | 列出已配对设备 | 无 | 打印 "=== Bonded Devices ===" 及列表；失败：打印 "Failed to get bonded devices: ..." |
| **clear** | 清空内存中的设备列表 | 无 | 打印 "Device list cleared" |
| **discoverable** | 设置可发现模式 | `[mode]` 可选，0/1/2，默认 2 | 成功：打印 "Discoverable set to X"；失败：打印 "Failed to set discoverable: ..." |
| **getcod** | 获取本地 Class of Device | 无 | 成功：打印 "COD: 0xXXXXXX"；失败：打印错误信息 |
| **setcod** | 将 COD 设为车载音频等测试值 | 无 | 成功：打印 "COD set to Car Audio (0x...)"；失败：打印错误信息 |

---

### 经典蓝牙：连接与配对

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **connect** | 连接指定经典设备 | `<addr>` 必填 | 成功：打印 "Connection initiated to AA:BB:..."；缺参：打印 "Usage: connect <addr>"；地址非法：打印 "Invalid address"；失败：打印 "Failed to connect: ..." |
| **disconnect** | 断开指定设备（经典 + BLE） | `<addr>` 必填 | 会同时尝试经典 ACL 与 BLE 断开；成功时打印 "Classic disconnection initiated" 和/或 "BLE disconnection initiated"；缺参：打印 "Usage: disconnect <addr>"；两者都失败时打印错误信息 |
| **isconnected** | 查询指定地址是否已连接 | `<addr>` 必填 | 成功：打印 "Connected: yes" 或 "no"；缺参：打印 "Usage: isconnected <addr>" |
| **getinfo** | 获取指定设备信息（名称、COD 等） | `<addr>` 必填 | 成功：打印设备信息；缺参：打印 "Usage: getinfo <addr>"；失败：打印 "Failed to get info: ..." |
| **unbond** | 删除与指定设备的配对信息 | `<addr>` 必填 | 成功：打印 "Bond removed for AA:BB:..."；缺参：打印 "Usage: unbond <addr>"；失败：打印 "Failed to unbond: ..." |
| **pair** | 对指定设备发起经典配对 | `<addr>` 必填 | 成功：打印 "Pairing initiated to AA:BB:..."；缺参：打印 "Usage: pair <addr>"；失败：打印 "Failed to start pairing: ..." |

---

### EIR（扩展查询响应）

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **eirset** | 设置本地 EIR 字段（名称、UUID 等） | `[name] [uuid...]` 可选，空格分隔 | 成功：打印 "EIR fields set" 或类似；失败：打印错误信息 |
| **eirget** | 获取远端设备 EIR（需已连接或近期可见） | `<addr>` 必填 | 成功：打印 EIR 内容；缺参：打印 "Usage: eirget <addr> ..."；地址非法或失败：打印错误信息 |
| **eirparse** | 解析一段 EIR 十六进制数据 | `<hex>` 必填 | 成功：打印解析出的名称、UUID 等；缺参：打印 "Usage: eirparse <hex> (e.g. eirparse 09084D794E616D65)" |

---

### SDP（服务发现）

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **sdpadd** | 添加一条测试用 SDP 服务记录 | 无 | 成功：打印 "SDP service added, handle=0xXXXX"；失败：打印 "Failed to add SDP service: ..." |
| **sdpremove** | 按句柄移除 SDP 服务 | `<handle>` 必填 | 成功：打印 "SDP service removed"；缺参：打印 "Usage: sdpremove <handle> ..."；失败：打印错误信息 |
| **sdpquery** | 查询远端设备 SDP（按 UUID） | `<addr> [uuid]`，uuid 默认 0x1101 | 成功：打印服务列表；缺参：打印 "Usage: sdpquery <addr> [uuid] (e.g. sdpquery AA:BB:... 0x1101)"；失败：打印 "Failed to query SDP: ..." |

---

### AVRCP（音视频控制）

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **play** | AVRCP 播放 | 无 | 成功：打印 "AVRCP Play sent" 或类似；失败：打印 "Failed to play: ..." |
| **pause** | AVRCP 暂停 | 无 | 成功：打印 "AVRCP Pause sent"；失败：打印错误信息 |
| **next** | AVRCP 下一曲 | 无 | 成功：打印 "AVRCP Next sent"；失败：打印错误信息 |
| **prev** | AVRCP 上一曲 | 无 | 成功：打印 "AVRCP Previous sent"；失败：打印错误信息 |
| **testcoverart** | 请求 AVRCP 封面图（测试） | 无 | 成功：打印 "Cover art request sent" 或回调收到图像；失败：打印错误信息 |

---

### BLE 扫描与白名单

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **blescan** | 开始 BLE 扫描 | 无 | 成功：打印 "BLE scan started"；失败：打印 "Failed to start BLE scan: ..." |
| **blescanstop** | 停止 BLE 扫描 | 无 | 成功：打印 "BLE scan stopped"；失败：打印错误信息 |
| **blescanning** | 查询是否正在 BLE 扫描 | 无 | 成功：打印 "BLE scanning: yes" 或 "no"；失败：打印错误信息 |
| **blewhitelist** | BLE 白名单增/删/清 | `add\|remove\|clear [addr]`，clear 无需 addr | 成功：打印 "Whitelist add/remove/clear ..."；缺参或格式错误：打印 "Usage: blewhitelist add\|remove\|clear [addr]" |

---

### BLE 连接（bt_ble_conn）

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **bleconnect** | 以 GATT 客户端身份连接 BLE 设备 | `<addr>` 必填 | 成功：打印 "GATT connect initiated to AA:BB:..."；缺参：打印 "Usage: bleconnect <addr>"；失败：打印 "Failed to connect: ..." |
| **bledisconnect** | GATT 客户端断开 BLE 连接 | `<addr>` 必填 | 成功：打印 "GATT disconnect initiated for AA:BB:..."；缺参：打印 "Usage: bledisconnect <addr>"；失败：打印错误信息 |
| **bleconn** | 建立 BLE 连接（底层） | `<addr>` 必填 | 成功：打印 "BLE connect initiated to AA:BB:..."；缺参：打印 "Usage: bleconn <addr>"；失败：打印错误信息 |
| **bleconndisc** | BLE 断开连接（**bledisconnect** 的别名） | `<addr>` 必填 | 与 bledisconnect 相同 |
| **bleconninfo** | 查询指定地址的 BLE 连接信息 | `<addr>` 必填 | 成功：打印连接间隔、从机延迟等；缺参：打印 "Usage: bleconninfo <addr>"；失败：打印 "Not connected" 或错误信息 |
| **bleconnparam** | 请求 BLE 连接参数更新 | `<addr> [min] [max] [lat] [to]`，单位见说明 | 成功：打印 "Connection parameter update requested"；缺参：打印 "Usage: bleconnparam <addr> [min_interval] ..."；失败：打印错误信息 |
| **blerssi** | 读取 BLE 连接 RSSI | `<addr>` 必填 | 成功：打印 "RSSI: -XX dBm"；缺参：打印 "Usage: blerssi <addr>"；失败：打印错误信息 |
| **blepair** | 对指定设备发起 BLE 配对 | `<addr>` 必填 | 成功：打印 "BLE pairing initiated to AA:BB:..."；缺参：打印 "Usage: blepair <addr>"；失败：打印错误信息 |

---

### BLE 广播与综合测试

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **bleadvertise** | 开始 BLE 广播 | 无 | 成功：打印 "BLE advertising started" 或类似；失败：打印错误信息 |
| **bleadvertisestop** | 停止 BLE 广播 | 无 | 成功：打印 "BLE advertising stopped"；失败：打印错误信息 |
| **isbleadv** | 查询是否正在 BLE 广播 | 无 | 成功：打印 "BLE advertising: yes" 或 "no"；失败：打印错误信息 |
| **bletest** | 一键配置 BLE 从机：设置名称、添加 GATT、启动广播 | `[name]` 可选；不填则用默认名 | 成功：打印 "BLE server setup: name + GATT + advertising" 及 gattadd 相关输出；失败：打印错误信息 |

---

### GATT 服务端（本机作为 BLE 从机）

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **gattadd** | 添加测试 GATT 服务（UUID 0xDD00，特征 0xDD01/0xDD02/0xDD03） | 无 | 成功：打印 service_handle 与各 char_handles；失败：打印 "Failed to add GATT service: ..." |
| **gattreadcb** | 为指定特征注册读回调 | `<handle>` 必填，如 0x0003 | 成功：打印 "Read callback registered for characteristic handle 0xXXXX"；缺参：打印 "Usage: gattreadcb <handle> ..." |
| **gattwritecb** | 为指定特征注册写回调 | `<handle>` 必填 | 成功：打印 "Write callback registered for characteristic handle 0xXXXX"；缺参：打印 "Usage: gattwritecb <handle> ..." |
| **gattnotify** | 对指定特征发送 Notify | `<handle> <hex>` 必填，如 0x0003 0102FF | 成功：打印 "GATT notify sent, handle=0xXXXX len=N"；缺参/非法 hex：打印 Usage 或 "Invalid hex data"；失败：打印 "Failed to send GATT notify: ..." |
| **gattindicate** | 对指定特征发送 Indicate | `<handle> <hex>` 必填 | 成功：打印 "GATT indicate sent ..."；缺参/非法 hex：打印 Usage；失败：打印错误信息 |

---

### GATT 客户端（本机连接远端 BLE 设备）

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **gattdiscsvc** | 发现远端 GATT 服务 | `<addr>` 必填 | 成功：打印 "GATT service discovery started for AA:BB:..."，回调中打印服务列表；缺参：打印 "Usage: gattdiscsvc <addr> ..."；失败：打印错误信息 |
| **gattdiscchar** | 发现指定服务的特征 | `<addr> <svc_handle>` 必填 | 成功：打印 "Discovering characteristics ..."，回调中打印特征；缺参：打印 "Usage: gattdiscchar <addr> <service_handle> ..."；失败：打印错误信息 |
| **gattread** | 读取远端特征值 | `<addr> <handle>` 必填 | 成功：打印 "GATT read requested ..."，回调中打印数据；缺参：打印 "Usage: gattread <addr> <char_handle>"；失败：打印错误信息 |
| **gattwrite** | 写远端特征值 | `<addr> <handle> <hex> [0\|1]`，最后 1=with response 默认 | 成功：打印 "GATT write requested ..."；缺参：打印 "Usage: gattwrite <addr> <char_handle> <hexdata> [0\|1] ..."；失败：打印错误信息 |
| **gattsubscribe** | 订阅远端特征 Notify | `<addr> <handle>` 必填 | 成功：打印 "Subscribed to notifications from AA:BB:... handle=0xXXXX"；缺参：打印 "Usage: gattsubscribe <addr> <char_handle> ..."；失败：打印错误信息 |
| **gattmtu** | 请求 GATT MTU 交换 | `<addr> [mtu]`，mtu 默认 256，范围 23–512 | 成功：打印 "MTU exchange requested for AA:BB:... mtu=XXX"；缺参：打印 "Usage: gattmtu <addr> [mtu] ..."；失败：打印 "Failed to request MTU: ..." |

---

### 配对与密钥

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **passkey** | 输入配对时显示的 6 位数字密钥（BLE 或经典） | `<addr> <code>` 必填，code 000000–999999 | 成功：打印 "Passkey input sent (BLE)" 或 "(Classic)"；缺参/非法：打印 "Usage: passkey <addr> <code>" 或 "Invalid passkey code"；失败：打印 "Failed to input passkey: ..." |

---

### 调试

| 命令 | 功能 | 参数 | 预期结果 |
|------|------|------|----------|
| **dump** | 导出栈内部状态（调试用） | 无 | 调用 bt_debug_dump_stack，输出依赖栈实现 |
| **trace** | 设置或查看调试跟踪级别 | `[all\|<module>] <level>` 或 `trace show`；level 0–6 | 无参：打印 Usage 与模块/级别说明；`trace show`：打印当前各级别；设置成功：打印 "Trace level set ..."；非法级别：打印 "Invalid trace level. Must be 0-6" |

**trace 模块示例**：all, btm, hci, l2cap, rfcomm, avdt, avrc, a2dp, sdp, smp, btapp。  
**trace 级别**：0=NONE, 1=ERROR, 2=WARNING, 3=API, 4=EVENT, 5=DEBUG, 6=VERBOSE。

---

## 典型流程示例

1. **经典蓝牙听歌**：`enable` → `init` → `setname MySpeaker` → `discoverable 2` → 手机连接并播放 → `list` / `connect` / `disconnect`。
2. **BLE 从机（先 bletest，手机连接）**：`bletest` → 手机扫描连接本机 → 用 `connlist` / `bleconninfo` / `bledisconnect` / `gattmtu`（查当前 MTU）/ `passkey` / `gattnotify` 等测试；详见上文「BLE 测试流程：先 bletest，手机连接，再用其它命令」。
3. **BLE 主机扫描连接**：`enable` → `init` → `blescan` → `bleconnect AA:BB:CC:DD:EE:FF` → `gattdiscsvc AA:BB:...` → `gattread` / `gattwrite` / `gattsubscribe`。

## 相关文档

- **APP_API_TEST_PLAN.md**：API 覆盖与测试策略、按模块的缺口与建议命令。
- 工程内其他 HBT 头文件：`components/hclib/hbt/source/app_api/include/hbt/*.h`。

## 注意事项

1. **异步与回调**：enable、scan、connect、GATT 发现等为异步，结果通过回调上报，日志中会看到 "Adapter state changed"、"Device found"、"GATT service discovery result" 等。
2. **设备列表**：`list` / `bonded` 等使用的是程序内维护的列表，退出后清空；配对信息由栈持久化。
3. **单线程**：测试程序为单线程，回调应尽快返回，避免阻塞。
4. **地址与格式**：地址必须为 `AA:BB:CC:DD:EE:FF`；GATT 写/通知中的 `<hex>` 为无空格十六进制，如 `0102FF`。
