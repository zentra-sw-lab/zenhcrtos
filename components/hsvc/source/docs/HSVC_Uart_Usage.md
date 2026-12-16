# HSVC Uart 服务使用指南

## 0. 文档编写经验要点回顾

- 先确认模块职责、依赖和资源生命周期，明确是否存在 SAMGR 会话或通知。
- 罗列消息与数据结构，说明参数含义、返回值和可重入性，强调引用计数等共享机制。
- 提供 C / C++ API 列表与示例，帮助业务快速调用；指出未实现或已知限制。
- 总结内部实现要点（文件句柄管理、线程、同步）和常见问题，给出安全使用建议。
- 若模块无通知，也需说明并提示如何集成到更高层。

## 1. 功能概述

`HSVC_UART_SERVICE` 封装了 `/dev/uartN` 设备的基础操作，提供统一的打开/关闭/写入接口。模块特点：

- 支持 4 个 UART 控制器（`HSVC_UART_ID_0` ~ `HSVC_UART_ID_3`），ID 与设备号一一对应。
- 内部通过句柄数组 `fd_group[]` + 引用计数 `fd_refs[]` 管理文件描述符，可多客户端共享同一端口。
- 当前实现支持打开、关闭、写入；`READ` 消息和 C++ `Read` 方法尚未完成。
- 无 SAMGR 通知主题，业务层需自行处理数据接收（例如通过驱动回调或轮询）。

## 2. 运行前提

- 系统需创建 `/dev/uart0` 等字符设备节点，并保证应用具备访问权限。
- 默认以阻塞模式打开（`O_RDWR`），未设置波特率等串口属性；调用方需在外部配置（例如通过 termios 或驱动侧默认值）。
- 服务不负责中断接收或 DMA 传输，仅提供简单的 write 系统调用封装。

## 3. 会话管理

- 服务为全局单例，不维护 session；`msgValue` 未使用。
- 多客户端可同时打开同一 UART，引用计数确保最后一个关闭时释放文件描述符。
- 没有独立线程或回调机制，所有操作均在调用线程同步执行。

## 4. C 接口

头文件：`include/hsvc_uart.h`

| 消息 | 描述 | 参数 |
| --- | --- | --- |
| `HSVC_UART_MSG_OPEN` | 打开指定 UART 端口 | `msg->data`：`HsvcUartId` |
| `HSVC_UART_MSG_CLOSE` | 关闭端口（引用计数减 1） | `msg->data`：`HsvcUartId` |
| `HSVC_UART_MSG_WRITE` | 发送数据 | `msg->data`：`HsvcUartReq *` |
| `HSVC_UART_MSG_READ` | 预留，暂未实现 | - |

`HsvcUartReq` 结构：

```c
typedef struct {
    int id;     // HsvcUartId
    int len;    // 数据长度
    char buf[0];// 连续数据
} HsvcUartReq;
```

返回值：

- `OPEN/CLOSE/WRITE` 响应的 `Response.data` 为 `int`，`0` 成功，负值失败。

## 5. 通知机制

- 当前服务未注册任何 SAMGR 主题（`TOPIC_HSVC_*`），也不发布异步事件。
- 如果需要接收数据或异常事件，需在驱动层实现回调，或由上层定制消息扩展。

## 6. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_uart.h>
#include <stdio.h>

void UartClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_UART_SERVICE, NULL);

    // 打开 UART1 (/dev/uart0)
    Request open = { .msgId = HSVC_UART_MSG_OPEN, .data = (void *)HSVC_UART_ID_1 };
    Response resp = {0};
    SAMGR_SendRequestSync(&id, &open, &resp);
    if ((int)resp.data != 0) {
        printf("open uart fail\n");
        return;
    }

    const char msg[] = "hello uart\n";
    size_t reqLen = sizeof(HsvcUartReq) + sizeof(msg);
    HsvcUartReq *req = (HsvcUartReq *)malloc(reqLen);
    req->id = HSVC_UART_ID_1;
    req->len = sizeof(msg);
    memcpy(req->buf, msg, sizeof(msg));

    Request write = { .msgId = HSVC_UART_MSG_WRITE, .data = req, .len = (uint16_t)reqLen };
    SAMGR_SendRequestSync(&id, &write, NULL);

    Request close = { .msgId = HSVC_UART_MSG_CLOSE, .data = (void *)HSVC_UART_ID_1 };
    SAMGR_SendRequestSync(&id, &close, NULL);
}
```

注意事项：

- 写入请求结束后需释放 `HsvcUartReq` 缓冲。
- `HSVC_UART_MSG_READ` 目前仅打印测试日志，实际读取需扩展实现。

## 7. C++ API（`HSVC::UartApi`）

头文件：`api/include/hsvc_uart_api.hpp`  
实现：`api/hsvc_uart_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `UartApi()` | 构造函数 | 默认 `id=HSVC_UART_ID_NONE` |
| `UartApi(HsvcUartId id)` | 构造函数 | 指定默认 UART ID |
| `int Open()` | `0` 成功 | 使用内部 `id` 打开端口 |
| `int Open(HsvcUartId id)` | 同上 | 同时更新内部 ID |
| `int Close()` | `0` 成功 | 引用计数减 1 |
| `int Write(char *buf, int len)` | `0` 成功 | 分配 `HsvcUartReq` 并发送写入消息 |
| `int Read(char *buf, int len)` | 暂返回服务响应值 | 服务端未实现读取逻辑 |

### 7.1 C++ 使用示例

```c++
#include <hsvc_uart_api.hpp>
#include <cstdio>

using namespace HSVC;

void UartCppDemo()
{
    UartApi uart(HSVC_UART_ID_1);
    if (uart.Open() != 0) {
        printf("open uart failed\n");
        return;
    }
    const char msg[] = "uart write\n";
    uart.Write((char *)msg, sizeof(msg));
    uart.Close();
}
```

## 8. 内部实现要点

- **句柄数组**：`fd_group[4]` 存储 `/dev/uartN` 文件描述符，`fd_refs` 记录引用次数。打开已打开的端口仅增加引用计数，关闭时引用减 1，归零后真正 `close`。
- **设备路径**：`HSVC_UART_ID_1` 对应 `/dev/uart0`，以此类推。`HSVC_UART_ID_NONE` 被视为非法。
- **写入实现**：`write()` 直接写入缓冲长度，未检查返回值或处理短写，调用方需确认内核驱动支持阻塞写。
- **读取缺失**：`HSVC_UART_MSG_READ` 与 `UartApi::Read` 目前为空实现，仅输出调试信息；读操作需要扩展内核或服务端逻辑。
- **无通知/线程**：所有操作同步执行，没有后台线程或中断处理；若需要接收数据建议直接使用驱动或扩展服务。
- **引用计数安全**：当 `fd_refs[index]` 已为 0 时再次 `CLOSE` 返回 -2，调用方应避免重复关闭。

## 9. 常见问题与建议

- **缺少串口配置**：服务不提供波特率、奇偶校验等配置接口，应在驱动或外部应用中配置。
- **读取能力不足**：需要串口接收时，建议直接访问 `/dev/uartN` 或扩展服务端 `READ` 实现（例如增加缓冲与通知）。
- **多客户端访问**：引用计数允许共享端口，但并发写入需自行协调，避免数据交叉。
- **错误检查**：`OPEN` 返回 -1 表示非法 ID，-2 表示设备打开失败；`WRITE` 返回 -1 表示端口未打开，需先调用 `Open`。
- **资源释放**：写入请求使用 `malloc` 分配，业务层应在 `SimpleRequest` 前准备好缓冲并负责释放。
- **调试扩展**：源码中保留了 `uart_test/write_test` 控制台命令（`#if 0`），可参考实现自定义测试程序。

Uart 服务提供简洁的串口访问入口，适合在 SAMGR 架构下快速实现基础发送操作。若需更完善的串口通信（非阻塞读、波特率配置、异步通知），建议在当前实现基础上扩展或直接操作设备文件。 


