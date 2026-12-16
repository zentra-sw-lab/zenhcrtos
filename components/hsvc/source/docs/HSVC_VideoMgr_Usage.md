# HSVC VideoMgr 服务使用指南

## 0. 文档编写经验要点回顾

- 明确模块实际职责与当前实现范围；若功能尚未实现或占位，也需记录这一事实。
- 确认消息、结构、通知、会话等基础信息，即便为空也应注明，避免调用方误解。
- 如果 C/C++ API 缺失或尚未定义，要在文档中标明，指导用户当前不应调用或需等待后续开发。
- 总结未来扩展建议与注意事项，为后续开发提供参考。

## 1. 功能概述

`HSVC_VIDEOMGR_SERVICE` 旨在提供视频管理相关能力（如多解码器调度、画面管理等）。然而在当前代码库中，该服务仅包含最小骨架：

- 注册服务并响应 `HSVC_VIDEOMGR_MSG_OPEN_SESSION` 消息。
- `MessageHandle` 内未实现任何逻辑，仅返回 `TRUE`。
- 无其他消息、数据结构、通知或硬件交互。

因此 VideoMgr 目前是一个占位模块，尚未提供可用功能。

## 2. 会话管理

- 存在 `HSVC_VIDEOMGR_MSG_OPEN_SESSION` 消息，但 `MessageHandle` 中未执行任何操作。
- 不能通过会话获得额外资源或状态；创建/关闭 session 仅产生空操作。

## 3. 消息与数据结构

| 消息 | 描述 | 备注 |
| --- | --- | --- |
| `HSVC_VIDEOMGR_MSG_OPEN_SESSION` | 预留，当前无实现 | 无参数处理 |

无其他消息或结构体。也没有通知主题（`SAMGR_AddTopic` 未调用）。

## 4. C 接口示例

由于服务尚未实现实际逻辑，调用 `HSVC_VIDEOMGR_MSG_OPEN_SESSION` 仅会返回默认值。示例仅演示骨架调用，不带实际效果：

```c
#include <samgr/samgr_lite.h>
#include <hsvc_video_mgr.h>

void VideoMgrDummyClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_VIDEOMGR_SERVICE, NULL);
    Request req = { .msgId = HSVC_VIDEOMGR_MSG_OPEN_SESSION, .msgValue = 0 };
    SAMGR_SendRequestSync(&id, &req, NULL); // 当前不会执行任何操作
}
```

## 5. C++ API

头文件 `api/include/hsvc_video_mgr_api.hpp` 仅包含空类定义，无方法可用；对应实现文件也不存在。这表明 C++ 封装尚未开始开发。

## 6. 通知机制

- 服务未注册任何通知主题，也不会向外发布事件。

## 7. 当前状态与注意事项

- VideoMgr 处于待开发状态。若上层模块依赖该服务提供视频管理功能，需要在后续版本中完善。
- 建议在调用前检查服务是否已实现所需接口；目前仅作为占位符，不建议集成到产品功能链路。
- 若需扩展，可参考其他服务的结构，依次添加消息、内部状态、通知和 C++ 封装。

## 8. 开发建议

- 完成业务需求定义：明确 VideoMgr 需要承担的具体职责（例如多视频窗口管理、场景切换、资源调度等）。
- 设计消息与数据结构：按功能划分命令（例如添加/移除视频源、布局调整、状态查询）。
- 实现状态管理与通知：借助 SAMGR session 管理多个客户端，必要时订阅相关服务（DisplayMgr、AV、Cast 等）。
- 补充 C/C++ API：与现有模块保持一致的接口风格，方便业务层调用。

当前文档记录了模块的现状和预期，引导开发者了解 VideoMgr 仍需后续实现。如需投入使用，请勿依赖该服务提供实际功能。 


