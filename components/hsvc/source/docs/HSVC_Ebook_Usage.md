# HSVC Ebook 服务使用指南

本文档介绍 `HSVC` 电子书服务（Ebook）的功能、接口与示例，帮助开发者在系统中加载文本文件并实现分页阅读。

## 1. 功能概述

`Ebook/ebook.c` 提供一个基于 SAMGR 的后台服务 `HSVC_EBOOK_SERVICE`，为终端应用封装文本解析、编码判别与分页显示等能力。核心特性包括：

- 以 session 为单位隔离状态，支持多个客户端并发访问同一服务；
- 管理多会话上下文，缓存每个会话最近 `MAX_MEMORY_NUM` 本图书；
- 初始化编码解析器，自动识别 UTF-8/UTF-16/GBK 等格式；
- 打开文本文件、推算页码，返回当前/上一页/下一页内容；
- 以 UTF-8 字符串形式输出分页数据，并返回阅读进度百分比；
- 通过 `TOPIC_HSVC_EBOOK_NOTIFY` 提供扩展通知能力（例如播放结束）。

## 2. 运行前提

- 构建时需开启 `HSVC_EBOOK`；
- 编码支持由以下宏控制：
  - `CONFIG_HSVC_EBOOK_ENCODER_UTF8`
  - `CONFIG_HSVC_EBOOK_ENCODER_GBK`
  - `CONFIG_HSVC_EBOOK_ENCODER_UTF16LE`
  - `CONFIG_HSVC_EBOOK_ENCODER_UTF16BE`
- `EbookEncodingInit()` 会根据上述配置注册相应解码器；若缺失对应开关则无法解析该编码文本。

## 3. C 接口

头文件：`include/hsvc_ebook.h`

### 3.1 数据结构

- `HsvcEbookCreateReq`：创建/打开书籍的参数，包含字体尺寸、显示区域、URI 偏移等。
- `HsvcEbookCutPageResp`：翻页响应，内含阅读进度 `percent` 与当前页 UTF-8 内容 `buf`。
- `HsvcEbookNotifyTopic`：通知结构，包含 `sessionId`、`notifyType` 及扩展数据。

### 3.2 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_EBOOK_MSG_OPEN_SESSION` | 创建或复用会话，分配资源 |
| `HSVC_EBOOK_MSG_CREATE` | 打开指定图书并准备第一页 |
| `HSVC_EBOOK_MSG_CUR_PAGE` | 获取当前页内容 |
| `HSVC_EBOOK_MSG_NEXT_PAGE` | 跳至下一页 |
| `HSVC_EBOOK_MSG_PRE_PAGE` | 返回上一页 |

### 3.3 C 端调用流程示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_ebook.h>

static void PageCallback(const Request *req, const Response *resp)
{
    const HsvcEbookCutPageResp *page = (const HsvcEbookCutPageResp *)resp->data;
    if (!page) {
        printf("get page failed\n");
        return;
    }
    printf("percent=%.2f%%\n", page->percent * 100);
    printf("content:\n%s\n", page->buf);
}

int main(void)
{
    int32_t sessionId = SAMGR_CreateSession("ebook_client");
    Identity id = SAMGR_GetIdentity(HSVC_EBOOK_SERVICE, NULL);

    Request openReq = {
        .msgId = HSVC_EBOOK_MSG_OPEN_SESSION,
        .msgValue = sessionId,
    };
    SAMGR_SendRequestSync(&id, &openReq, NULL);

    const char *path = "/media/usb0/novel.txt";
    size_t len = sizeof(HsvcEbookCreateReq) + strlen(path) + 1;
    HsvcEbookCreateReq *createReq = (HsvcEbookCreateReq *)malloc(len);
    memset(createReq, 0, len);
    createReq->fontHeight = 32;
    createReq->fontWidth = 16;
    createReq->displayHeight = 480;
    createReq->displayWidth = 800;
    createReq->offsetUri = offsetof(HsvcEbookCreateReq, buf);
    strcpy(createReq->buf, path);

    Request create = {
        .msgId = HSVC_EBOOK_MSG_CREATE,
        .msgValue = sessionId,
        .data = createReq,
        .len = (uint16_t)len,
    };
    SAMGR_SendRequestSync(&id, &create, NULL);

    Request nextPage = {
        .msgId = HSVC_EBOOK_MSG_NEXT_PAGE,
        .msgValue = sessionId,
    };
    SAMGR_SendRequestSync(&id, &nextPage, PageCallback);

    SAMGR_CloseSession(sessionId);
    free(createReq);
    return 0;
}
```

- `HSVC_EBOOK_MSG_CREATE` 返回值（`response->data`）为文件大小（字节），可用于前端进度显示。
- `HSVC_EBOOK_MSG_CUR_PAGE/NEXT_PAGE/PRE_PAGE` 需要在回调中解析 `HsvcEbookCutPageResp`，读取 `buf` 字段。

## 4. C++ API（`HSVC::EbookApi`）

头文件：`api/include/hsvc_ebook_api.hpp`  
实现：`api/hsvc_ebook_api.cpp`

### 4.1 常用方法

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 绑定会话 ID |
| `int Create(const char *uri, int fontHeight, int fontWidth, int displayHeight, int displayWidth)` | 文件大小或错误码 | 打开图书，预读第一页 |
| `int CurPage(std::vector<char> &content, float &percent)` | `0` 成功 | 读取当前页 |
| `int NextPage(std::vector<char> &content, float &percent)` | `0` 成功 | 跳转下一页后返回内容 |
| `int PrevPage(std::vector<char> &content, float &percent)` | `0` 成功 | 返回上一页内容 |

`content` 会以 UTF-8 字节数组形式返回，尾部包含 `\0`，可以直接用于构建字符串。

### 4.2 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_ebook_api.hpp>
#include <iostream>

using namespace HSVC;

void DemoEbook()
{
    uint32_t sessionId = SAMGR_CreateSession("ebook_client");
    EbookApi ebook;

    if (ebook.OpenSession(sessionId) != 0) {
        std::cerr << "open session failed\n";
        return;
    }

    int size = ebook.Create("/media/usb0/novel.txt", 32, 16, 480, 800);
    if (size <= 0) {
        std::cerr << "create ebook failed: " << size << "\n";
        return;
    }

    std::vector<char> page;
    float percent = 0.0f;
    if (ebook.CurPage(page, percent) == 0) {
        std::cout << "percent: " << percent * 100 << "%\n";
        std::cout << "content: " << page.data() << "\n";
    }

    if (ebook.NextPage(page, percent) == 0) {
        std::cout << "next page percent: " << percent * 100 << "%\n";
    }

    SAMGR_CloseSession(sessionId);
}
```

### 4.3 参数说明

- **OpenSession(sessionId)**：`sessionId` 需由 `SAMGR_CreateSession()` 创建；同一 ID 重复调用会重用既有会话上下文。
- **Create(uri, fontHeight, fontWidth, displayHeight, displayWidth)**：  
  - `uri` 为文本文件路径，推荐使用绝对路径并保证存储已挂载；  
  - `fontHeight` / `fontWidth` 为排版用的字体像素高与宽；  
  - `displayHeight` / `displayWidth` 为可显示区域像素尺寸，决定每页最多容纳的字符量。  
  调整这些参数会影响分页算法，必要时可重新调用 `Create()` 以应用新的布局。
- **CurPage / NextPage / PrevPage(std::vector<char> &pageContent, float &percent)**：  
  - `pageContent` 为输出容器，函数成功时会被填充为 UTF-8 字节序列，并附带结尾 `\0` 以便直接转为 `std::string`;  
  - `percent` 为当前阅读进度，范围 `[0.0, 1.0]`。
- **返回值约定**：所有分页接口返回 `0` 表示成功；负值对应底层错误码（如文件访问失败、参数非法等）。

- `fontHeight/fontWidth`：影响分页排版，应与前端渲染一致；
- `displayHeight/displayWidth`：决定页面最大容纳字符数；
- 若需要重新设置字体或窗口尺寸，可重复调用 `Create()`。

## 5. PDF 接口

在保持原有 txt ebook 接口不变的前提下，`HSVC_EBOOK_SERVICE` 追加了一组 PDF 文档接口，供后续 LVGL 以 RGB 图方式显示页面。

### 5.1 C 接口

新增结构位于 `include/hsvc_ebook.h`：

- `HsvcPdfEbookCreateReq`
- `HsvcPdfEbookPageReq`
- `HsvcPdfEbookInfoResp`
- `HsvcPdfEbookPageImageResp`

新增消息：

- `HSVC_EBOOK_MSG_PDF_CREATE`
- `HSVC_EBOOK_MSG_PDF_GET_INFO`
- `HSVC_EBOOK_MSG_PDF_CUR_PAGE`
- `HSVC_EBOOK_MSG_PDF_NEXT_PAGE`
- `HSVC_EBOOK_MSG_PDF_PRE_PAGE`
- `HSVC_EBOOK_MSG_PDF_GOTO_PAGE`

接口说明：

- `HSVC_EBOOK_MSG_PDF_CREATE` 返回 PDF 总页数。
- `displayWidth/displayHeight` 用于估算输出页面尺寸；当 `dpi > 0` 时优先按显式 DPI 渲染。
- `pixfmt` 支持 `BGRA8888`、`RGB888`、`RGB565`，默认建议使用 `BGRA8888` 以匹配当前 LVGL 32 位 `lv_color_t` 的内存布局。
- `storeLimitBytes` 传 `0` 时默认使用 `8MB` MuPDF store。
- `HsvcPdfEbookPageImageResp::data` 为紧跟结构体尾部的像素缓冲，可直接给上层图像模块消费。

### 5.2 C++ API

`api/include/hsvc_ebook_api.hpp` 中新增 `HSVC::PdfEbookApi`：

- `int OpenSession(uint32 sessionId)`
- `int Create(const char *uri, int displayHeight, int displayWidth, int dpi = 0, HsvcPdfEbookPixfmt format = HSVC_PDF_EBOOK_PIXFMT_BGRA8888, uint32_t storeLimitBytes = 0)`
- `int GetInfo(HsvcPdfEbookInfoResp &info)`
- `int CurPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData)`
- `int NextPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData)`
- `int PrevPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData)`
- `int GotoPage(int pageIndex, PageInfo &pageInfo, std::vector<unsigned char> &pageData)`

`PageInfo` 返回页数、当前页号、进度、宽高、stride、size 和像素格式；`pageData` 为实际页面像素数据。

## 6. 通知机制

服务在初始化时添加 `TOPIC_HSVC_EBOOK_NOTIFY`，当前仅定义了 `HSVC_EBOOK_NOTIFY_STATE_EOS` 等通知类型。客户端可注册 `Consumer` 订阅主题，以获取播放结束、转码等事件。

示例：

```c
static void EbookNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    const HsvcEbookNotifyTopic *notify = (const HsvcEbookNotifyTopic *)req->data;
    printf("ebook notify session=%d type=%d\n", notify->sessionId, notify->notifyType);
}

void SubscribeEbookNotify(void)
{
    Topic topic = TOPIC_HSVC_EBOOK_NOTIFY;
    Consumer c = { .identity = INVALID_IDENTITY, .Notify = EbookNotify };
    SAMGR_SubscribeTopic(&topic, &c);
}
```

## 7. 资源管理与缓存策略

- 服务维持一个 `EbookSession` 链表，为每个会话单独维护当前书籍与页缓存；
- 每次 `Create()` 会检查是否已存在同名缓存，若无则在达到 `MAX_MEMORY_NUM` 时自动淘汰最早的缓存；
- PDF 文档会在同一 session 内独立缓存最近打开的 MuPDF 文档对象；
- `EbookStop()` 会清除会话内所有缓存，并在最后一个会话关闭时释放全局解码缓存；
- 调用 `SAMGR_CloseSession()` 或会话异常结束时，`OnSessionCloseEbook()` 负责资源回收。

## 8. 常见问题

- **乱码或无法打开**：确认启用了对应编码宏，并确保文本文件编码一致；也可以在构建阶段添加缺失的 `CONFIG_HSVC_EBOOK_ENCODER_*`。
- **分页内容为空**：检查 `Create()` 返回值是否为负；若需获取第一页内容，建议先调用 `CurPage()` 再 `NextPage()`。
- **内存不足**：`EbookMallocDataMem()` 将申请 `EBOOK_DATA_MEM_LENGTH` 与 `EBOOK_PAGE_CONTENT_LENGTH`，请在配置中合理设置大小。
- **PDF 功能未启用**：需要打开 `BR2_PACKAGE_HSVC_EBOOK_PDF`。


