# HOS 代码规范

本规范总结了 HOS 项目在不同层的命名及排版习惯，适用于新建文件及新增代码片段。在维护既有文件时，应遵循原文件的编码风格。

---

## 1. HSVC 服务层编码规范

HSVC 服务基于 SAMGR 架构，实现代码采用“大驼峰 + 小驼峰”的混合命名风格。

### 1.1 结构体

- 结构体名：大驼峰（每个单词首字母大写）。
- 成员变量：小驼峰（首单词小写，后续单词首字母大写）。
- `typedef struct` 左花括号外保留一个空格。

```c
typedef struct {
    char name[HSVC_PROPERTY_MAX_NAME_LEN];
    unsigned int nameLen;
    unsigned int valueLen;
    char value[0];
} HsvcPropertyPutReq;
```

### 1.2 枚举

- 枚举类型名：大驼峰。
- 枚举值：全大写 + 下划线。
- 花括号外保留一个空格。

```c
typedef enum {
    HSVC_AV_MSG_OPEN_SESSION,
    HSVC_AV_MSG_CREATE,
    HSVC_AV_MSG_PLAY,
    HSVC_AV_MSG_CREATE_AND_PLAY,
} HsvcAvMsgType;
```

### 1.3 变量

- 全局 / 静态全局变量：小驼峰，必要时添加模块前缀或 `g_` 前缀。
- 局部变量：小驼峰。

```c
/* 全局变量 */
int g_initFlag;
static int g_msgId;
static bool g_msgThreadRunning;

/* 局部变量 */
int32_t sessionId;
AVSession *avSession;
int testCount;
```

### 1.4 函数

- 函数名：大驼峰。
- 形参列表左括号前不留空格。

```c
static void *AVMsgProc(void *arg);
static TaskConfig GetTaskConfig(Service *service);
int GetVolume(void);
```

---

## 2. Action 层应用规范

action 层负责与服务进行交互，遵循 Linux 常见的“全小写 + 下划线”命名方式。

```c
static int g_disk_num;
static char *g_full_path;
static int32_t g_bg_opacity = 255;
int pages;
int id;

static void update_disklist(void);
static void subscribe_notify_topic(bool subscribe);

struct filelist_item {
    int idx;
    unsigned int hash;
    unsigned int type;
};
```

---

## 3. 通用约定

### 3.1 文件命名

同一模块/服务中的文件建议使用统一前缀，便于识别归属。

```
SoundMgr/
├── snd_balance.c
├── snd_mgr.c
└── snd_twotone.c
```

### 3.2 函数命名

- 全局函数：采用“模块前缀 + 动词 + 名词”的动宾结构。
- 局部静态函数：可沿用全局规则，也可视需求简化。

```c
/* 全局函数 */
BOOL AudioPropMessageHandle(Service *service, Request *msg);
BOOL AudioPropSetVolume(void);
void snd_mgr_set_vol(int vol);
int snd_mgr_get_vol(void);

/* 局部函数 */
static int GetVolume(void);
static void SetVolume(int vol);
```

### 3.3 宏定义

- 使用全大写字母 + 下划线。
- 括号与常量之间保留单个空格。

```c
#define HSVC_PROPERTY_SERVICE "Property"
#define HSVC_PROPERTY_MAX_NAME_LEN (64)
```

### 3.4 控制语句排版

- 条件/循环关键字与左括号之间保留一个空格。
- 逻辑运算符两侧保留空格。

```c
if (fd >= 0) {
}

if (x > 15 || y < 30) {
}

switch (msg->msgId) {
case HSVC_PROPERTY_MSG_PUT: {
    int i = 0;
    break;
}
case HSVC_PROPERTY_MSG_GET: {
    int i = 0;
    break;
}
default:
    break;
}

for (i = 0; i < 100; i++) {
}

do {
} while (0);
```

---

## 4. 规范应用原则

- 新建文件或新增模块时，应遵循上述规范，保证整体一致性与可读性。
- 修改已有文件时，优先保持原有风格，避免造成风格混杂。
- 在团队协作中，规范优先于个人习惯；如需调整，请先沟通并在规范中更新说明。

