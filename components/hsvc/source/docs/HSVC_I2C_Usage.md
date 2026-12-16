# HSVC I2C 服务使用指南

## 0. 文档编写经验要点回顾

- 先确认模块的职责、依赖和生命周期；明确是否需要 SAMGR 会话、资源释放方式。
- 列出全部消息、结构体和通知（若有），对参数和返回值做逐条说明。
- C / C++ API 章节给出方法列表和参数含义，配合示例代码帮助快速上手。
- 结合源码阐述内部实现要点、约束与常见坑点，必要时提醒调用时机。
- 若存在异步回调或通知，说明数据格式和处理建议，保证上层正确消费。

## 1. 功能概述

`HSVC_I2C_SERVICE` 提供对底层 I2C 控制器的访问封装，能力包括：

- 打开/关闭指定 I2C 总线（`/dev/i2cN`），内部维护引用计数，支持多客户端共享。
- 通过 `I2CIOC_TRANSFER` 发起 I2C 复合消息（最多 3 条），支持写、读或写后读等常见模式。
- 返回读取结果给调用方，由调用侧负责解析协议。

服务不依赖会话，全局单例管理；客户端无需创建 SAMGR session，只需直接发送消息。

## 2. 运行前提

- 底层系统需提供 `/dev/i2cN` 字符设备（由驱动或 NuttX I2C 框架创建）。
- `nuttx/i2c/i2c_master.h` 中的 ioctl 操作可用。
- 若在 Linux 用户态使用，请确保进程拥有对设备节点的访问权限。

## 3. C 接口

头文件：`include/hsvc_i2c.h`

### 3.1 消息 ID

| 消息 | 说明 | `msg->data` |
| --- | --- | --- |
| `HSVC_I2C_MSG_OPEN` | 打开指定总线 | `HsvcI2cId`（`HSVC_I2C_ID_0/1/2/3`） |
| `HSVC_I2C_MSG_CLOSE` | 关闭指定总线（引用计数到 0 时真正关闭） | 同上 |
| `HSVC_I2C_MSG_TRANSFER` | 发起 I2C 传输 | 指向 `HsvcI2cReq` 结构体 |

### 3.2 结构体

- `HsvcI2cReq`
  - `id`：I2C 控制器编号（`HSVC_I2C_ID_*`）。
  - `msgc`：消息数量（最大 3）。
  - `msgv[i]`：每条消息包含：
    - `addr`：7/10 位从设备地址。
    - `flags`：与 `I2C_M_*` 一致，`0` 表示写，`I2C_M_READ`（值为 1）表示读。
    - `length`：缓冲区长度。
  - `buffer[]`：可变长度写缓冲区，按消息顺序紧凑排列。
- `HsvcI2cTransferResp`
  - `HsvcI2cReadData[]`：读消息返回的数据，长度由响应 `len` 指示。

> 注意：当前实现仅支持 **一条读消息**，若存在多条读消息，后续读缓冲会覆盖前一条，需在上层避免该模式。

## 4. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_i2c.h>

void I2cSample(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_I2C_SERVICE, NULL);

    // 打开 I2C1（/dev/i2c0）
    Request open = { .msgId = HSVC_I2C_MSG_OPEN, .data = (void *)HSVC_I2C_ID_1 };
    SAMGR_SendRequestSync(&id, &open, NULL);

    uint8_t payload[1] = {0x00};    // 写寄存器地址
    HsvcI2cReq *req = malloc(sizeof(HsvcI2cReq) + sizeof(payload));
    req->id = HSVC_I2C_ID_1;
    req->msgc = 2;
    req->msgv[0] = (typeof(req->msgv[0])){ .addr = 0x50, .flags = 0, .length = sizeof(payload) };
    req->msgv[1] = (typeof(req->msgv[1])){ .addr = 0x50, .flags = I2C_M_READ, .length = 8 };
    memcpy(req->buffer, payload, sizeof(payload));

    Response resp = {0};
    Request transfer = { .msgId = HSVC_I2C_MSG_TRANSFER, .data = req, .len = sizeof(*req) + sizeof(payload) };
    SAMGR_SendRequestSync(&id, &transfer, &resp);
    if (resp.data && resp.len == 8) {
        uint8_t *readBuf = ((HsvcI2cTransferResp *)resp.data)->HsvcI2cReadData;
        // 解析 readBuf
    }

    Request close = { .msgId = HSVC_I2C_MSG_CLOSE, .data = (void *)HSVC_I2C_ID_1 };
    SAMGR_SendRequestSync(&id, &close, NULL);
}
```

## 5. C++ API（`HSVC::I2cApi`）

头文件：`api/include/hsvc_i2c_api.hpp`  
实现：`api/hsvc_i2c_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `I2cApi()` | 构造函数 | 默认 `id` 为 `HSVC_I2C_ID_NONE` |
| `I2cApi(HsvcI2cId id)` | 构造函数 | 绑定指定 I2C |
| `int Open()` | `0` 成功 | 使用当前 `id` 打开总线 |
| `int Open(HsvcI2cId id)` | 同上 | 同时更新内部 `id` |
| `int Close()` | `0` 成功 | 关闭当前总线 |
| `int Transfer(I2cTransferData &data)` | `0` 成功 | 发送复合消息，读结果写回 `buffer` |

### 5.1 使用示例

```c++
#include <hsvc_i2c_api.hpp>
#include <cstdio>

using namespace HSVC;

void I2cCppDemo()
{
    I2cApi i2c(HSVC_I2C_ID_1);
    i2c.Open();

    uint8_t writeBuf[1] = {0x00};
    uint8_t readBuf[8] = {0};

    I2cApi::I2cTransferData data{};
    data.msgc = 2;
    data.msgv[0] = { .addr = 0x50, .flags = 0, .length = sizeof(writeBuf), .buffer = writeBuf };
    data.msgv[1] = { .addr = 0x50, .flags = I2C_M_READ, .length = sizeof(readBuf), .buffer = readBuf };

    if (i2c.Transfer(data) == 0) {
        printf("read byte[0]=0x%02x\n", readBuf[0]);
    }

    i2c.Close();
}
```

## 6. 内部实现要点

- **设备文件引用计数**：`fd_group[]` 存储每个 I2C 控制器的文件描述符，`fd_refs[]` 记录打开次数；只有引用计数降到 0 时才真正 `close`。
- **写缓冲布局**：`HsvcI2cReq->buffer` 按写消息顺序紧凑排布，读消息不占用写缓冲。
- **读结果分配**：若存在读消息，服务端分配 `HsvcI2cTransferResp`，填充 `HsvcI2cReadData` 后随响应返回。当前实现一次传输只保留最后一条读消息的数据。
- **同步请求**：`HSVC_I2C_MSG_TRANSFER` 使用同步响应返回结果；调用方在 C++ 封装中通过回调将读数据写入调用者提供的缓冲。
- **无通知机制**：该服务不发布 SAMGR 主题，所有操作均为请求-响应模式。
- **错误处理**：`Open` 返回负值表示设备不存在或已关闭；`Transfer` 返回 NULL 表示未打开或请求非法。

## 7. 常见问题与建议

- **总线编号**：`HSVC_I2C_ID_1` 对应 `/dev/i2c0`，以此类推；`HSVC_I2C_ID_NONE` 为非法值。
- **读写顺序**：当前实现仅支持一次读消息，若协议需要多段读，请分多次调用。
- **缓冲区长度**：`I2cTransferData::msgv[i].buffer` 必须至少包含 `length` 字节空间，读缓冲由调用方预先分配。
- **并发访问**：引用计数允许多客户端共享同一总线，但数据访问需自行加锁，避免多线程同时操作同一从设备。
- **出错返回**：当 I2C 传输失败（如无应答）时，底层 ioctl 会返回错误；当前实现未将 errno 透传，可在上层结合日志判断。

通过 HSVC I2C 服务，可在 SAMGR 架构内统一管理总线资源并执行常见的写读操作。正确设置消息参数并合理管理缓冲，可快速集成传感器、存储器等 I2C 设备。 


