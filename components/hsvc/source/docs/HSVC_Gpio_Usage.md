# HSVC GPIO 服务使用指南

## 0. 文档编写经验要点回顾

- 明确服务是否使用 SAMGR 会话；GPIO 为全局单例，所有客户端共享状态。
- 列出消息与数据结构，解释参数意义及资源释放方法（例如 IRQ 引用计数）。
+- 涉及异步事件时，说明通知类型、载荷格式和建议处理方式。
- C/C++ API 需提供参数说明与示例，帮助快速落地。
- 结合源码总结内部实现细节和常见问题，提示调用时机与限制。

## 1. 功能概述

`HSVC_GPIO_SERVICE` 提供 GPIO 口的统一管理：

- 配置引脚方向与初始电平。
- 配置并启用 GPIO 中断（上升沿/下降沿），支持多客户端共享。
- 查询引脚输入状态。
- 在中断发生时通过 `TOPIC_HSVC_GPIO_NOTIFY` 发布异步事件。

内部使用 `hcuapi/gpio.h` 提供的底层接口，并通过队列任务把硬件中断转换为 SAMGR 通知。服务为全局单例，不维护会话状态。

## 2. 运行前提

- 平台需支持 `hcuapi` GPIO 驱动及中断回调。
- 若期望收到中断通知，应提前订阅 `TOPIC_HSVC_GPIO_NOTIFY`。
- 中断回调通过高优先级工作队列执行，业务层订阅后需快速处理，避免阻塞。

## 3. C 接口

头文件：`include/hsvc_gpio.h`

### 3.1 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_GPIO_MSG_CONFIG_GPIO` | 配置引脚方向及输出值，参数：`HsvcGpioConfigReq` |
| `HSVC_GPIO_MSG_CONFIG_IRQ` | 配置中断触发类型并注册回调，参数：`HsvcGpioConfigIrqReq` |
| `HSVC_GPIO_MSG_FREE` | 释放中断资源，参数：`pinpad`（整型） |
| `HSVC_GPIO_MSG_GET_INPUT` | 读取输入电平，参数：`pinpad`，响应：`bool` |

### 3.2 结构体

| 结构体 | 字段 | 说明 |
| --- | --- | --- |
| `HsvcGpioConfigReq` | `pinpad` | 引脚编号 |
|  | `value` | 输出模式下的初始电平 |
|  | `dir` | `HSVC_GPIO_DIR_INPUT` 或 `HSVC_GPIO_DIR_OUTPUT` |
| `HsvcGpioConfigIrqReq` | `pinpad` | 引脚编号 |
|  | `irqType` | 触发选项，按位组合 `HSVC_GPIO_IRQ_RISING` / `HSVC_GPIO_IRQ_FALLING` |
| `HsvcGpioNotifyTopic`* | 数据为 `int` pinpad | 通知载荷为触发中断的 `pinpad`（通过指针形式传输） |

\* 头文件未单独定义 `HsvcGpioNotifyTopic` 结构，通知直接携带 `int` 型引脚号。

### 3.3 会话说明

所有消息都直接作用于全局 GPIO 状态；`msgValue` 中的 `sessionId` 未被使用。

## 4. 通知机制

主题：`TOPIC_HSVC_GPIO_NOTIFY`

| 通知类型 | 说明 | 建议处理 |
| --- | --- | --- |
| `GPIO_IRQ`（固定载荷） | 内容为触发中断的 `pinpad`，通过 `SAMGR_Publish` 投递 | 在回调中根据 `pinpad` 查询输入状态或派发业务逻辑；需尽快返回 |

由于通知数据直接使用指针传递的 `int` 值，订阅回调中应立即拷贝该值，避免后续栈空间失效导致未定义行为。

## 5. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_gpio.h>
#include <stdio.h>

static void GpioNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
    (void)consumer;
    (void)topic;
    int pinpad = *((int *)request->data);
    printf("[GPIO notify] pinpad=%d\n", pinpad);
}

void GpioClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_GPIO_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_GPIO_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = GpioNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    HsvcGpioConfigReq cfg = { .pinpad = 10, .value = true, .dir = HSVC_GPIO_DIR_OUTPUT };
    Request req = { .msgId = HSVC_GPIO_MSG_CONFIG_GPIO, .data = &cfg, .len = sizeof(cfg) };
    SAMGR_SendRequestSync(&id, &req, NULL);

    HsvcGpioConfigIrqReq irq = { .pinpad = 11, .irqType = HSVC_GPIO_IRQ_FALLING };
    Request irqReq = { .msgId = HSVC_GPIO_MSG_CONFIG_IRQ, .data = &irq, .len = sizeof(irq) };
    SAMGR_SendRequestSync(&id, &irqReq, NULL);
}
```

## 6. C++ API（`HSVC::GpioApi`）

头文件：`api/include/hsvc_gpio_api.hpp`  
实现：`api/hsvc_gpio_api.cpp`

| 方法 | 参数 | 说明 |
| --- | --- | --- |
| `GpioApi(int pinpad)` | `pinpad`：目标引脚编号 | 构造并绑定目标 GPIO |
| `void SetIrq(int irqType)` | `irqType`：触发类型（`HSVC_GPIO_IRQ_*` 组合） | 配置中断并启用 |
| `void FreeIrq()` | 无 | 释放当前引脚的 IRQ 注册 |
| `void SetInput()` | 无 | 将引脚配置为输入 |
| `void SetOutput(bool value)` | `value`：输出电平 | 设置为输出并写入电平 |
| `bool GetInput()` | 无 | 读取输入电平（同步请求） |

### 6.1 使用示例

```c++
#include <hsvc_gpio_api.hpp>
#include <samgr/samgr_lite.h>
#include <cstdio>

using namespace HSVC;

void GpioCppDemo()
{
    GpioApi led(10);
    led.SetOutput(true);

    GpioApi button(11);
    button.SetInput();
    button.SetIrq(HSVC_GPIO_IRQ_FALLING);

    bool state = button.GetInput();
    printf("button state=%d\n", state);

    // 中断不用时释放
    button.FreeIrq();
}
```

## 7. 内部实现要点

- **全局 IRQ 列表 `HsvcGpioActive`**：记录已注册中断的引脚与引用计数，避免重复配置。
- **中断回调**：底层触发后通过 `work_queue` 切换到高优先级工作队列，再 `SAMGR_Publish` 通知业务层。
- **资源释放**：`HSVC_GPIO_MSG_FREE` 会递减引用计数，为 0 时调用 `gpio_irq_free` 并移除节点。
- **输入读取**：`HSVC_GPIO_MSG_GET_INPUT` 直接调用 `gpio_get_input`，并通过同步响应返回电平。
- **调试输出**：默认回调中包含调试打印（`printf("abc\n")`），在量产环境可考虑关闭或重定向日志。

## 8. 常见问题与建议

- **重复注册中断**：服务会复用同一引脚的 IRQ，调用方应在不再使用时调用 `FreeIrq()` 或发送 `HSVC_GPIO_MSG_FREE`。
- **通知数据生命周期**：通知中传递的是指针内容，回调中需立即复制 `pinpad` 值，避免离开函数后地址失效。
- **输入读取延迟**：若需在中断回调中读取电平，可重新调用 `GetInput()`，确保获取最新状态。
- **线程上下文**：中断通知在工作队列上下文触发，处理逻辑勿阻塞过久，必要时另起任务。
- **输出初始化**：`SetOutput(true)` 会在配置引脚后立即写值，注意外设对电平变化的敏感度。

GPIO 服务通过统一的消息和通知机制，对底层引脚操作进行了封装。遵循上述流程并妥善管理中断资源，可在 SAMGR 架构中稳定地实现按键、指示灯等硬件控制。 


