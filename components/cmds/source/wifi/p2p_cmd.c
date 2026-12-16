/*
 * p2p_cmd.c - RTL8733BU (wext 路线) P2P client 配对测试工具
 *
 * 与 Linux 版 p2p_cmd (wpa_supplicant ctrl 接口) 的差异:
 *   这套 RTOS 方案里 P2P 协议栈跑在 rtl8733bu 驱动内部, 通过
 *   iwpriv p2p0 p2p_set/p2p_get 私有 ioctl 控制, 没有 P2P-* 事件,
 *   只能轮询 p2p_get status 拿状态机变迁 (参照 hccast_p2p_ctrl_wext.c)。
 *   wpa_supplicant (udp ctrl, 端口 9890) 只负责组建立后的 WPS:
 *     PBC  -> WPS_PBC <bssid>
 *     PIN  -> WPS_PIN <bssid> <pin>   (enrollee, 普通 EAP-WSC, wext 可支撑)
 *
 * 本工具只支持 client 角色 (intent 固定 0), 两种典型场景:
 *   -m pin (默认): 本机显示 PIN, 手机端输入。
 *       驱动用 p2p_set wps_cm=display 只广播 display 能力, 手机不会
 *       直接走 PBC, 而是弹 PIN 输入框 (用户输入与 WPS_PIN 相同的 PIN)。
 *   -m keypad: 手机显示 PIN, 本机用 "p2p_cmd pin <n>" 输入后再发 WPS_PIN。
 *   -m pbc:    按键配对 (wps_cm=pbc)。
 *   -m auto:   全能力广播 (wps_cm=all), 收到 prov disc 后按对端请求
 *              的方式 (p2p_get req_cm) 自适应。
 *
 * 标准用法:
 *   p2p_cmd start                 # = start -m pin, 自动生成 8 位 PIN
 *   p2p_cmd start -m pbc
 *   p2p_cmd start -m keypad
 *   p2p_cmd pin 22980205          # keypad/auto 方式下输入手机显示的 PIN
 *   p2p_cmd status                # 打印驱动状态机/角色/对端信息
 *   p2p_cmd stop
 *
 * start 的选项:
 *   -m <pin|keypad|pbc|auto>   配对方式, 同时决定广播的 WPS config methods
 *   -p <pin>                   指定 PIN (pin/display 方式); 传 7 位自动补
 *                              WPS 校验位, 8 位校验位不符自动修正末位,
 *                              4 位原样使用(部分手机会拒); 缺省自动生成
 *   -n <name>                  设备名 (缺省 HC-P2P-SINK)
 *   -c <ch>                    listen/oper 信道 (缺省 1)
 *   -w                         使能 WFD (Miracast, 部分手机要求 WFD IE 才列出)
 *
 * 依赖:
 *   - wpa_supplicant 已在 p2p0 上运行 (udp ctrl 端口 9890), 只影响
 *     GONEGO_OK 之后的 WPS 阶段; 设备发现/GO 协商纯驱动即可工作。
 *   - 驱动支持 p2p_set wps_cm= (见 rtl8733bu os_dep/linux/ioctl_linux.c)。
 *   - hccast (HCCAST_NET): 组建立后用 udhcpc_start() 向手机 GO 取 IP。
 *
 * 注: persistent=1 + 配对成功后自动保存持久组 profile (hccast 同款方案):
 *     同一台手机再次投屏时走 Invitation 秒连(无协商/无 WPS/不弹 PIN),
 *     与 Linux wpas 的持久组重连行为一致; 换手机或 profile 不匹配时,
 *     手机回退重新走 prov disc/PIN 配对。profile 只存内存, 重启即清。
 *     PIN 授权策略: profile 绑定配对时的 PIN, 改 PIN 后旧 PIN 配对的手机
 *     失授权(删 profile, 需重输新 PIN), 配对 PIN 相同的保持秒连;
 *     p2p_cmd forget 可全量清空。换回旧 PIN 不会恢复已清的记录。
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <errno.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdint.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
/* 注意: 只包含 <iwlib.h> (参照 hccast_wifi_iw.c), 它自带 sysroot 的
 * <wireless.h>/<linux/if.h>; 再包含 <uapi/linux/wireless.h> 或
 * <net/if.h> 会与它们重复定义冲突 */
#include <iwlib.h>
#include <wpa_ctrl.h>
#include <hccast/hccast_dhcpd.h>
#include <hccast/hccast_net.h>
#include <kernel/lib/console.h>

/* .......................... config .......................... */

#define P2P_IFNAME          "p2p0"
#define WPA_CTRL_P2P_PORT   9890
#define WPA_CTRL_DIR        "/var/run/wpa_supplicant"

#define POLL_INTERVAL_US    (200 * 1000)
/* prov disc/GO 协商阶段超时; WPS 阶段手机端要人工输入 PIN, 给足时间 */
#define NEGO_TIMEOUT_MS     (2 * 60 * 1000)
#define WPS_TIMEOUT_MS      (90 * 1000)

#define DEFAULT_DEV_NAME    "HC-P2P-SINK"
#define DEFAULT_LISTEN_CH   1

/* 驱动 P2P 状态机 (rtl8733bu include/wifi.h), 本地副本避免依赖内核头 */
enum {
    P2P_STATE_NONE                    = 0,
    P2P_STATE_IDLE                    = 1,
    P2P_STATE_LISTEN                  = 2,
    P2P_STATE_SCAN                    = 3,
    P2P_STATE_FIND_PHASE_LISTEN       = 4,
    P2P_STATE_FIND_PHASE_SEARCH       = 5,
    P2P_STATE_TX_PROVISION_DIS_REQ    = 6,
    P2P_STATE_RX_PROVISION_DIS_RSP    = 7,
    P2P_STATE_RX_PROVISION_DIS_REQ    = 8,
    P2P_STATE_GONEGO_ING              = 9,
    P2P_STATE_GONEGO_OK               = 10,
    P2P_STATE_GONEGO_FAIL             = 11,
    P2P_STATE_RECV_INVITE_REQ_MATCH   = 12,
    P2P_STATE_PROVISIONING_ING        = 13,
    P2P_STATE_PROVISIONING_DONE       = 14,
    P2P_STATE_RECV_INVITE_REQ_DISMATCH = 17,
    P2P_STATE_RECV_INVITE_CONNECT_FAIL = 23,
};

/* 驱动 role (include/wifi.h): P2P_ROLE_CLIENT=2, P2P_ROLE_GO=3 */
#define P2P_ROLE_CLIENT     2
#define P2P_ROLE_GO         3

/* got_wpsinfo 语义 (rtw_p2p_got_wpsinfo): 1=对端显示PIN(本机输入)
 * 2=本机显示PIN(对端输入) 3=PBC */
#define GOT_WPSINFO_KEYPAD  1
#define GOT_WPSINFO_DISPLAY 2
#define GOT_WPSINFO_PBC     3

/* req_cm 返回的 3 字符配对方式 (process_p2p_provdisc_req) */
#define CM_STR_DISPLAY      "dis"   /* 对端要输入 PIN -> 本机显示 */
#define CM_STR_KEYPAD       "pad"   /* 对端显示 PIN -> 本机输入 */
#define CM_STR_PBC          "pbc"

enum {
    METHOD_PIN = 0,     /* 本机显示 PIN, 手机端输入 */
    METHOD_KEYPAD,      /* 手机端显示 PIN, 本机输入 */
    METHOD_PBC,
    METHOD_AUTO,
};

static const char *method_name(int m)
{
    switch (m) {
    case METHOD_PIN:    return "pin";
    case METHOD_KEYPAD: return "keypad";
    case METHOD_PBC:    return "pbc";
    case METHOD_AUTO:   return "auto";
    default:            return "?";
    }
}

/* -m 同时决定驱动广播的 WPS config methods (p2p_set wps_cm=) */
static const char *wps_cm_for(int m)
{
    switch (m) {
    case METHOD_PIN:    return "display";
    case METHOD_KEYPAD: return "keypad";
    case METHOD_PBC:    return "pbc";
    default:            return "all";
    }
}

static int got_wpsinfo_for(int m)
{
    switch (m) {
    case METHOD_PIN:    return GOT_WPSINFO_DISPLAY;
    case METHOD_KEYPAD: return GOT_WPSINFO_KEYPAD;
    case METHOD_PBC:    return GOT_WPSINFO_PBC;
    default:            return GOT_WPSINFO_DISPLAY;
    }
}

typedef struct {
    int  method;
    char pin[16];
    char dev_name[33];
    int  listen_ch;
    int  oper_ch;
    bool wfd;
} p2p_cfg_t;

static p2p_cfg_t g_cfg = {
    .method     = METHOD_PIN,
    .pin        = {0},
    .dev_name   = DEFAULT_DEV_NAME,
    .listen_ch  = DEFAULT_LISTEN_CH,
    .oper_ch    = DEFAULT_LISTEN_CH,
    .wfd        = false,
};

/* .......................... runtime state .......................... */

static pthread_t g_tid;
static volatile bool g_thread_running;
static volatile bool g_enabled;
static struct wpa_ctrl *g_wpas;
static struct wpa_ctrl *g_wpas_evt;     /* 事件通道(attach): WPS-FAIL 精确定位 */

static int  g_state_last = 0;
static bool g_connected = false;
static bool g_wps_started = false;
static bool g_wps_pending = false;      /* keypad 方式等 "p2p_cmd pin <n>" */
static int64_t g_wps_deadline_ms = 0;   /* 组建立后 WPS 总兜底 */
static char g_pending_bssid[18] = {0};
static int64_t g_state8_ms = 0;
static int64_t g_state9_ms = 0;
static int64_t g_state13_ms = 0;
static int64_t g_last_state_log_ms = 0;

static char g_peer_mac[18] = {0};       /* 对端 prov disc 的 device address */
static char g_peer_ssid[33] = {0};      /* 对端组 SSID (peer_ifa) */
static char g_cm[8] = {0};              /* 对端请求的配对方式 dis/pad/pbc */
static char g_pin[16] = {0};
static volatile bool g_got_ip = false;

/* .......................... dhcp client (hccast udhcpc) .......................... */

/* 组建立后本机是 client, 向手机 GO 取地址; 序列与 hccast_p2p_ctrl_wext.c
 * 的 udhcpc_start() 一致 (单次租约, 不续租, 测试工具够用) */
static void dhcpc_result_cb(unsigned int data)
{
    hccast_udhcp_result_t *in = (hccast_udhcp_result_t *)data;

    if (in && in->stat) {
        hccast_net_ifconfig(in->ifname, in->ip, in->mask, NULL);
        printf("\n[DHCP ] GOT-IP: %s mask %s gw %s (ifname %s)\n",
               in->ip, in->mask, in->gw, in->ifname);
        printf("[DHCP ] p2p0 数据通路就绪, 手机端可发起投屏会话\n\n");
        g_got_ip = true;
    } else {
        printf("[DHCP ] no lease from GO\n");
    }
}

static udhcp_conf_t g_dhcpc_conf = {
    .func   = dhcpc_result_cb,
    .ifname = UDHCP_IF_P2P0,
    .pid    = 0,
    .run    = 0,
    .option = UDHCPC_QUIT_AFTER_LEASE | UDHCPC_ABORT_IF_NO_LEASE,
};

static void p2p_dhcpc_start(void)
{
    g_got_ip = false;
    udhcpc_stop(&g_dhcpc_conf);
    udhcpc_start(&g_dhcpc_conf);
    printf("[DHCP ] udhcpc started on " P2P_IFNAME ", waiting lease...\n");
}

static void p2p_dhcpc_stop(void)
{
    udhcpc_stop(&g_dhcpc_conf);
    g_got_ip = false;
}

/* .......................... helpers .......................... */

static int64_t now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

/* 从应答里取 "Key=value" 行的 value。必须行首匹配:
 * 否则找 "ssid=" 会误命中 "bssid=" 的后半截 */
static int resp_line(const char *resp, const char *key, char *val, size_t vlen)
{
    const char *p;
    size_t i = 0;

    if (!resp || !key || !val || vlen == 0)
        return -1;

    p = resp;
    for (;;) {
        p = strstr(p, key);
        if (!p)
            return -1;
        if (p == resp || p[-1] == '\n' || p[-1] == '\r')
            break;
        p += 1;
    }

    p += strlen(key);
    while (p[i] && p[i] != '\n' && p[i] != '\r' && i < vlen - 1) {
        val[i] = p[i];
        i++;
    }
    val[i] = '\0';

    return 0;
}

/* .......................... iwpriv (wext 私有 ioctl) .......................... */

/*
 * 与 hccast_wifi_iw.c 的 set_private_cmd 同一套路, 只保留 CHAR 类型参数
 * (p2p_set/p2p_get 都是 IW_PRIV_TYPE_CHAR|1024), 参数超过 IFNAMSIZ,
 * 走 wrq.u.data.pointer 通路; 应答由驱动写回同一 buffer。
 */
static int iwpriv_char(const char *ifname, const char *cmdname, const char *arg,
                       char *resp, size_t resp_len)
{
    struct iwreq wrq;
    iwprivargs *priv = NULL;
    char buf[1024];
    int skfd, n, k = -1, ret = -1;

    skfd = iw_sockets_open();
    if (skfd < 0) {
        printf("[IWPRIV] socket open failed: %s\n", strerror(errno));
        return -1;
    }

    n = iw_get_priv_info(skfd, (char *)ifname, &priv);
    if (n <= 0) {
        printf("[IWPRIV] %s: no private ioctls (driver up?)\n", ifname);
        goto out;
    }

    while (++k < n && strcmp(priv[k].name, cmdname));
    if (k == n) {
        printf("[IWPRIV] %s: no such priv cmd\n", cmdname);
        goto out;
    }

    memset(&wrq, 0, sizeof(wrq));
    strncpy(wrq.ifr_name, ifname, IFNAMSIZ - 1);

    memset(buf, 0, sizeof(buf));
    if (arg && arg[0])
        snprintf(buf, sizeof(buf), "%s", arg);

    wrq.u.data.length = strlen(buf) + 1;
    wrq.u.data.pointer = (caddr_t)buf;
    wrq.u.data.flags = 0;

    if (ioctl(skfd, priv[k].cmd, &wrq) < 0) {
        printf("[IWPRIV] %s %s %s failed: %s\n", ifname, cmdname,
               arg ? arg : "", strerror(errno));
        goto out;
    }

    if (resp && resp_len) {
        size_t len = wrq.u.data.length;
        if (len > resp_len - 1)
            len = resp_len - 1;
        if (len)
            memcpy(resp, wrq.u.data.pointer, len);
        resp[len] = '\0';
    }

    ret = 0;

out:
    if (priv)
        free(priv);
    iw_sockets_close(skfd);

    return ret;
}

/* iwpriv p2p0 p2p_set <arg>; 返回 0 成功 */
static int p2p_set(const char *arg)
{
    int ret;

    ret = iwpriv_char(P2P_IFNAME, "p2p_set", arg, NULL, 0);
    if (ret < 0)
        printf("[P2P ] p2p_set FAILED: %s (ret=%d)\n", arg ? arg : "<null>", ret);
    else
        printf("[P2P ] p2p_set: %s -> OK\n", arg ? arg : "<null>");

    return ret;
}

/* iwpriv p2p0 p2p_get <key>, 应答形如 "\n\nStatus=06\n" */
static int p2p_get(const char *key, char *resp, size_t resp_len)
{
    return iwpriv_char(P2P_IFNAME, "p2p_get", key, resp, resp_len);
}

static int p2p_get_int(const char *key, const char *field, int *out)
{
    char resp[128] = {0};
    char val[16] = {0};

    if (p2p_get(key, resp, sizeof(resp)) < 0)
        return -1;
    if (resp_line(resp, field, val, sizeof(val)) < 0)
        return -1;

    *out = atoi(val);
    return 0;
}

static int p2p_get_status(void)
{
    int st = 0;

    if (p2p_get_int("status", "Status=", &st) < 0)
        return -1;

    return st;
}

/* .......................... wpa_supplicant ctrl (udp) .......................... */

static int wpas_open(void)
{
    char ctrl_path[64];

    if (g_wpas)
        return 0;

    snprintf(ctrl_path, sizeof(ctrl_path), "%s/%s", WPA_CTRL_DIR, P2P_IFNAME);
    g_wpas = wpa_ctrl_open(ctrl_path, WPA_CTRL_P2P_PORT);
    if (!g_wpas) {
        printf("[WPAS ] wpa_ctrl_open(%s, %d) failed\n", ctrl_path, WPA_CTRL_P2P_PORT);
        printf("[WPAS ] wpa_supplicant 未在 p2p0 上运行, 设备发现/GO 协商不受影响,\n");
        printf("[WPAS ] 但 GONEGO_OK 之后的 WPS 阶段会失败!\n");
        return -1;
    }

    /* 事件通道(独立连接 + attach): WSC 失败的准确定位来源 --
     * 错 PIN 时 wpas 上报 "WPS-FAIL ... config_error=18(DEV_PASSWORD_AUTH_FAILURE)" */
    g_wpas_evt = wpa_ctrl_open(ctrl_path, WPA_CTRL_P2P_PORT);
    if (!g_wpas_evt) {
        printf("[WPAS ] event channel open failed, WPS-FAIL 事件不可用\n");
    } else if (wpa_ctrl_attach(g_wpas_evt)) {
        printf("[WPAS ] event attach failed, WPS-FAIL 事件不可用\n");
        wpa_ctrl_close(g_wpas_evt);
        g_wpas_evt = NULL;
    }

    return 0;
}

static void wpas_close(void)
{
    if (g_wpas_evt) {
        wpa_ctrl_detach(g_wpas_evt);
        wpa_ctrl_close(g_wpas_evt);
        g_wpas_evt = NULL;
    }
    if (g_wpas) {
        wpa_ctrl_close(g_wpas);
        g_wpas = NULL;
    }
}

/* 非阻塞收 wpas 事件并打印。返回 1 = 收到 WSC 失败事件(reason 已填),
 * 0 = 无失败事件。只在 WPS 窗口期调用。 */
static int wpas_drain_events(char *reason, size_t rlen)
{
    int fd, wsc_fail = 0;
    char buf[512];

    if (!g_wpas_evt)
        return 0;

    fd = wpa_ctrl_get_fd(g_wpas_evt);
    if (fd < 0)
        return 0;

    for (;;) {
        fd_set fds;
        struct timeval tv = {0, 0};
        size_t n = sizeof(buf) - 1;
        char *p;

        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        if (select(fd + 1, &fds, NULL, NULL, &tv) <= 0)
            break;
        if (!FD_ISSET(fd, &fds))
            break;
        if (wpa_ctrl_recv(g_wpas_evt, buf, &n))
            break;
        buf[n] = '\0';

        p = buf;
        if (p[0] == '<') {              /* 去掉 "<3>" 优先级前缀 */
            char *q = strchr(p, '>');
            if (q)
                p = q + 1;
        }
        printf("[EVT ] %s\n", p);

        if (!strncmp(p, WPS_EVENT_FAIL, strlen(WPS_EVENT_FAIL))) {
            int msg = 0, cerr = 0;

            sscanf(p, "WPS-FAIL msg=%d config_error=%d", &msg, &cerr);
            snprintf(reason, rlen,
                     "WPS-FAIL msg=%d config_error=%d%s", msg, cerr,
                     cerr == 18 ? " (DEV_PASSWORD_AUTH_FAILURE: PIN 被对端拒绝)" : "");
            wsc_fail = 1;
        } else if (!strncmp(p, WPS_EVENT_TIMEOUT, strlen(WPS_EVENT_TIMEOUT))) {
            snprintf(reason, rlen, "WPS-TIMEOUT (WSC 超时未完成)");
            wsc_fail = 1;
        }
    }

    return wsc_fail;
}

/* 发 ctrl 命令; 返回 0 成功(应答非 FAIL)。应答同时存到 g_wpas_last_reply */
static char g_wpas_last_reply[512] = {0};

static int wpas_cmd(const char *fmt, ...)
{
    char cmd[256];
    char reply[1024] = {0};
    size_t len = sizeof(reply) - 1;
    va_list ap;
    int ret;

    g_wpas_last_reply[0] = '\0';

    if (!g_wpas) {
        printf("[WPAS ] ctrl not open, drop '%s'\n", fmt);
        return -1;
    }

    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);

    ret = wpa_ctrl_request(g_wpas, cmd, strlen(cmd), reply, &len, NULL);
    if (ret < 0) {
        printf("[WPAS ] '%s' -> send error: %s\n", cmd, strerror(errno));
        return -1;
    }

    reply[len] = '\0';
    while (len > 0 && (reply[len - 1] == '\n' || reply[len - 1] == '\r'))
        reply[--len] = '\0';

    printf("[WPAS ] '%s' -> '%s'\n", cmd, reply);
    snprintf(g_wpas_last_reply, sizeof(g_wpas_last_reply), "%s", reply);

    if (!strncmp(reply, "FAIL", 4))
        return -1;

    return 0;
}

/* .......................... PIN .......................... */

/* 标准 WPS PIN 校验位 */
static unsigned int wps_pin_checksum(unsigned int pin7)
{
    unsigned int accum = 0, i, d, div = 1000000;

    for (i = 0; i < 7; i++) {
        d = (pin7 / div) % 10;
        div /= 10;
        accum += (i % 2 == 0) ? (3 * d) : d;
    }

    return (10 - accum % 10) % 10;
}

static void gen_pin(char *buf, size_t len)
{
    struct timeval tv;
    unsigned int seed, pin7;

    gettimeofday(&tv, NULL);
    seed = (unsigned int)tv.tv_sec ^ (unsigned int)tv.tv_usec;
    srand(seed);

    pin7 = (unsigned int)(rand() % 10000000);
    snprintf(buf, len, "%07u%u", pin7, wps_pin_checksum(pin7));
}

static bool pin_valid(const char *pin)
{
    size_t i;

    if (!pin)
        return false;

    for (i = 0; pin[i]; i++) {
        if (pin[i] < '0' || pin[i] > '9')
            return false;
    }

    return (i == 4 || i == 8);
}

/*
 * 用户指定 PIN 的归一化 (手机端对 8 位 PIN 会校验末位校验位):
 *   4 位: 原样使用 (部分手机会拒, 仅供调试)
 *   7 位: 末位自动补标准 WPS 校验位
 *   8 位: 校验位不符时自动修正末位
 * 返回有效 PIN 长度, 非法输入返回 -1。
 */
static int pin_normalize(const char *in, char *out, size_t outlen)
{
    size_t n = 0, i;
    unsigned int v = 0, chk;

    while (in[n]) {
        if (in[n] < '0' || in[n] > '9')
            return -1;
        n++;
    }

    if (n == 4) {
        snprintf(out, outlen, "%s", in);
        return 4;
    }

    if (n != 7 && n != 8)
        return -1;

    for (i = 0; i < 7; i++)
        v = v * 10 + (unsigned int)(in[i] - '0');
    chk = wps_pin_checksum(v);

    if (n == 8 && (unsigned int)(in[7] - '0') == chk)
        snprintf(out, outlen, "%s", in);
    else
        snprintf(out, outlen, "%07u%u", v, chk);

    return 8;
}

/* .......................... persistent profiles .......................... */

/*
 * 持久组 profile (参考 hccast_p2p_ctrl_wext.c):
 *   首轮配对(WPS)成功后, 把 wpas 里的 [P2P-PERSISTENT] 凭据(SSID/PSK)存成
 *   本地 profile, 并同步登记到驱动 (iwpriv p2p0 p2p_set profilefound=1...)。
 *   手机再次投屏时发 Invitation, 驱动匹配 profile 到状态 12, 工具补发
 *   P2P_GROUP_ADD persistent=<id> -- wpas 用存的 PSK 直接关联入组,
 *   无 GO 协商、无 WPS、不弹 PIN, 行为与 Linux wpas 的持久组重连一致。
 *   仅存于内存, 重启后清空(首个连接总是走 PIN 配对)。
 */

#define P2P_PROFILE_MAX   4

typedef struct {
    char ssid[33];
    char bssid[18];      /* GO 接口地址 (LIST_NETWORKS 条目 / peer_ifa 的 MAC=) */
    char mac[18];        /* GO 设备地址 (peer_ifa 的 PEER_ADDR=) */
    char psk[80];        /* GET_NETWORK psk 原文(含引号) */
    char pairwise[24];
    int  wpas_id;        /* 重放后在 wpas 里的 network id, -1 = 未注册 */
    char pin[16];        /* 配对时的 PIN (授权标签: 当前 PIN 与它不同则失授权) */
} p2p_profile_t;

static p2p_profile_t g_profiles[P2P_PROFILE_MAX];
static int g_profile_cnt = 0;

static int profile_find(const char *ssid, const char *bssid)
{
    int i;

    if (!ssid || !bssid || !ssid[0] || strlen(bssid) < 17)
        return -1;

    /* hccast 同款匹配: ssid 相同 + bssid 忽略首字节比较 */
    for (i = 0; i < g_profile_cnt; i++) {
        if (!strncmp(g_profiles[i].ssid, ssid, sizeof(g_profiles[i].ssid)) &&
            !strncasecmp(g_profiles[i].bssid + 3, bssid + 3,
                         sizeof(g_profiles[i].bssid) - 3))
            return i;
    }

    return -1;
}

/* LIST_NETWORKS 里找 ssid 匹配且带 [P2P-PERSISTENT] 的条目;
 * 成功返回 wpas network id, bssid 输出该条目的 bssid 域 */
static int wpas_find_persistent_net(const char *ssid, char *bssid, size_t blen)
{
    char reply[512];
    char *line, *save = NULL;

    if (wpas_cmd("LIST_NETWORKS") < 0)
        return -1;
    snprintf(reply, sizeof(reply), "%s", g_wpas_last_reply);

    for (line = strtok_r(reply, "\n", &save); line;
         line = strtok_r(NULL, "\n", &save)) {
        char *f_ssid, *f_bssid, *f_flags;

        if (!strncmp(line, "network id", 10))
            continue;

        /* 行格式: id \t ssid \t bssid \t flags */
        f_ssid = strchr(line, '\t');
        if (!f_ssid)
            continue;
        f_bssid = strchr(f_ssid + 1, '\t');
        if (!f_bssid)
            continue;
        f_flags = strchr(f_bssid + 1, '\t');

        *f_ssid = '\0';
        *f_bssid = '\0';
        if (f_flags)
            *f_flags = '\0';

        if (f_flags && strstr(f_flags + 1, "[P2P-PERSISTENT]") &&
            !strncmp(f_ssid + 1, ssid, 32)) {
            if (bssid && blen)
                snprintf(bssid, blen, "%s", f_bssid + 1);
            return atoi(line);
        }
    }

    return -1;
}

/* 连接成功(state 14)后, 把当前组的持久凭据存入 profile 表 */
static void profile_store_current(void)
{
    char resp[512] = {0};
    char ssid[33] = {0}, status_bssid[18] = {0}, use_bssid[18] = {0};
    char mac[18] = {0}, psk[80] = {0}, pairwise[24] = {0};
    int id, idx;

    if (!g_wpas)
        return;

    if (wpas_cmd("STATUS") < 0)
        return;
    snprintf(resp, sizeof(resp), "%s", g_wpas_last_reply);
    resp_line(resp, "ssid=", ssid, sizeof(ssid));
    resp_line(resp, "bssid=", status_bssid, sizeof(status_bssid));
    if (!ssid[0]) {
        printf("[P2P ] store profile: no ssid in STATUS\n");
        return;
    }

    id = wpas_find_persistent_net(ssid, use_bssid, sizeof(use_bssid));
    if (id < 0) {
        printf("[P2P ] store profile: no [P2P-PERSISTENT] net for '%s'\n", ssid);
        return;
    }
    /* LIST_NETWORKS 条目的 bssid 异常时(如 any), 用 STATUS 的 bssid 兜底 */
    if (strlen(use_bssid) < 17)
        snprintf(use_bssid, sizeof(use_bssid), "%s", status_bssid);

    if (p2p_get("peer_ifa", resp, sizeof(resp)) == 0)
        resp_line(resp, "PEER_ADDR=", mac, sizeof(mac));

    if (wpas_cmd("GET_NETWORK %d psk", id) == 0)
        snprintf(psk, sizeof(psk), "%s", g_wpas_last_reply);
    if (wpas_cmd("GET_NETWORK %d pairwise", id) == 0)
        snprintf(pairwise, sizeof(pairwise), "%s", g_wpas_last_reply);

    idx = profile_find(ssid, use_bssid);
    if (idx < 0) {
        idx = (g_profile_cnt < P2P_PROFILE_MAX) ? g_profile_cnt++ : 0;
    }

    snprintf(g_profiles[idx].ssid, sizeof(g_profiles[idx].ssid), "%s", ssid);
    snprintf(g_profiles[idx].bssid, sizeof(g_profiles[idx].bssid), "%s",
             use_bssid);
    snprintf(g_profiles[idx].mac, sizeof(g_profiles[idx].mac), "%s", mac);
    snprintf(g_profiles[idx].psk, sizeof(g_profiles[idx].psk), "%s", psk);
    snprintf(g_profiles[idx].pairwise, sizeof(g_profiles[idx].pairwise), "%s",
             pairwise);
    g_profiles[idx].wpas_id = id;   /* 当前 wpas 里的 network id (重放时会重新分配) */
    snprintf(g_profiles[idx].pin, sizeof(g_profiles[idx].pin), "%s", g_pin);

    printf("[P2P ] profile stored: ssid='%s' bssid=%s pin=%s (slot %d/%d)\n",
           ssid, g_profiles[idx].bssid,
           g_pin[0] ? g_pin : "<none>", idx + 1, P2P_PROFILE_MAX);
}

/* 向驱动登记一条 profile (profilefound 紧凑格式 1<bssid><mac><len><ssid>,
 * hccast 同款); 驱动收到 Invitation 时按它匹配(状态 12) */
static void profile_register_driver(const p2p_profile_t *p)
{
    char arg[192];

    snprintf(arg, sizeof(arg), "profilefound=1%s%s%u%s",
             p->bssid, p->mac, (unsigned)strlen(p->ssid), p->ssid);
    p2p_set(arg);
}

/* enable 时把所有 profile 重放回 wpas(网络块)和驱动(profilefound) */
static void profiles_replay(void)
{
    int i;

    for (i = 0; i < g_profile_cnt; i++) {
        char arg[192];

        if (wpas_cmd("ADD_NETWORK") < 0)
            break;
        g_profiles[i].wpas_id = atoi(g_wpas_last_reply);

        snprintf(arg, sizeof(arg), "SET_NETWORK %d ssid \"%s\"",
                 g_profiles[i].wpas_id, g_profiles[i].ssid);
        wpas_cmd("%s", arg);
        snprintf(arg, sizeof(arg), "SET_NETWORK %d bssid %s",
                 g_profiles[i].wpas_id, g_profiles[i].bssid);
        wpas_cmd("%s", arg);
        snprintf(arg, sizeof(arg), "SET_NETWORK %d psk %s",
                 g_profiles[i].wpas_id, g_profiles[i].psk);
        wpas_cmd("%s", arg);
        snprintf(arg, sizeof(arg), "SET_NETWORK %d pairwise %s",
                 g_profiles[i].wpas_id,
                 g_profiles[i].pairwise[0] ? g_profiles[i].pairwise : "CCMP");
        wpas_cmd("%s", arg);
        wpas_cmd("SET_NETWORK %d disabled 2", g_profiles[i].wpas_id);
        wpas_cmd("SET_NETWORK %d pbss 0", g_profiles[i].wpas_id);
        wpas_cmd("SET_NETWORK %d key_mgmt WPA-PSK", g_profiles[i].wpas_id);
        wpas_cmd("SET_NETWORK %d auth_alg OPEN", g_profiles[i].wpas_id);

        profile_register_driver(&g_profiles[i]);
    }

    if (g_profile_cnt)
        printf("[P2P ] %d persistent profile(s) replayed\n", g_profile_cnt);
}

/*
 * PIN 绑定策略 (授权标签):
 *   协议上 PIN 只在配对(WSC)时使用, 持久组凭据(PSK)与 PIN 无关; 这里在
 *   工具层把 profile 与"配对时的 PIN"绑定 -- 当前 PIN 变更时, 配对 PIN
 *   不同的 profile 视为失授权: 删除(含 wpas 网络块与驱动登记), 对应手机
 *   下次投屏走全新配对(重新输 PIN); 配对 PIN 相同的保留, 继续免 PIN 秒连。
 *   注意撤销是单向的: 换回旧 PIN 不会恢复已被清的 profile, 需重新配对。
 */
static void profile_sync_pin(const char *newpin)
{
    int i = 0, dropped = 0;

    if (!newpin)
        return;

    while (i < g_profile_cnt) {
        if (strcmp(g_profiles[i].pin, newpin)) {
            printf("[P2P ] pin changed to %s, drop profile '%s' (paired with pin %s)\n",
                   newpin, g_profiles[i].ssid,
                   g_profiles[i].pin[0] ? g_profiles[i].pin : "<none>");
            if (g_profiles[i].wpas_id >= 0 && g_wpas)
                wpas_cmd("REMOVE_NETWORK %d", g_profiles[i].wpas_id);
            memmove(&g_profiles[i], &g_profiles[i + 1],
                    (g_profile_cnt - 1 - i) * sizeof(p2p_profile_t));
            g_profile_cnt--;
            dropped++;
        } else {
            i++;
        }
    }

    if (!dropped)
        return;

    /* 刷新驱动 profilefound 匹配表: 清空后重登记保留项 */
    p2p_set("profilefound=0");
    for (i = 0; i < g_profile_cnt; i++)
        profile_register_driver(&g_profiles[i]);
    printf("[P2P ] %d profile(s) authorized for pin %s\n",
           g_profile_cnt, newpin);
}

/* 全量清空 (p2p_cmd forget): 所有手机下次投屏都重新配对 */
static void profiles_clear_all(void)
{
    int i;

    for (i = 0; i < g_profile_cnt; i++) {
        if (g_profiles[i].wpas_id >= 0 && g_wpas)
            wpas_cmd("REMOVE_NETWORK %d", g_profiles[i].wpas_id);
    }
    g_profile_cnt = 0;
    p2p_set("profilefound=0");
}

/* .......................... p2p device .......................... */

/* 使能并初始化 P2P 属性 (序列参照 hccast_p2p_ctrl_wext.c 的 wpas_attr_init,
 * 增加了 wps_cm= 广播能力设置) */
static int p2p_device_enable(void)
{
    char arg[128];
    int st;

    wpas_cmd("REMOVE_NETWORK all");
    wpas_cmd("DISCONNECT");

    p2p_set("enable=0");
    usleep(50 * 1000);
    (void)p2p_get_status();   /* 与 hccast 相同, enable=0/1 之间读一次 status 同步 */

    p2p_set("enable=1");
    usleep(50 * 1000);

    p2p_set("intent=0");    /* 只当 client */

    snprintf(arg, sizeof(arg), "op_ch=%d", g_cfg.oper_ch);
    p2p_set(arg);
    snprintf(arg, sizeof(arg), "listen_ch=%d", g_cfg.listen_ch);
    p2p_set(arg);

    snprintf(arg, sizeof(arg), "ssid=%s", g_cfg.dev_name);
    p2p_set(arg);
    snprintf(arg, sizeof(arg), "setDN=%s", g_cfg.dev_name);
    p2p_set(arg);

    snprintf(arg, sizeof(arg), "got_wpsinfo=%d", got_wpsinfo_for(g_cfg.method));
    p2p_set(arg);

    /* 广播的 WPS config methods: 只声明期望方式, 引导手机不直接选 PBC */
    snprintf(arg, sizeof(arg), "wps_cm=%s", wps_cm_for(g_cfg.method));
    p2p_set(arg);

    if (g_cfg.wfd) {
        p2p_set("wfd_type=1");
        p2p_set("wfd_enable=1");
    }

    /* persistent=1: 驱动按 profilefound 列表匹配手机的 Invitation(状态 12),
     * 已配对过的手机重连时免协商免 WPS (首次仍走 PIN 配对) */
    p2p_set("persistent=1");

    profiles_replay();

    g_enabled = true;

    st = p2p_get_status();
    if (st >= 0)
        printf("[P2P ] enabled, state=%d, method=%s, wps_cm=%s\n",
               st, method_name(g_cfg.method), wps_cm_for(g_cfg.method));

    return 0;
}

static int p2p_device_disable(void)
{
    g_enabled = false;

    wpas_cmd("DISCONNECT");
    usleep(10 * 1000);
    /* 清驱动 profilefound 匹配表 (下次 enable 由 profiles_replay 重新登记) */
    p2p_set("profilefound=0");
    p2p_set("enable=0");
    usleep(10 * 1000);

    return 0;
}

/* 连接失败/断开后复位: 完整走一遍 disable -> enable, 清驱动状态机残留 */
static void p2p_rearm(void)
{
    printf("[P2P ] === rearm (reset & re-listen) ===\n");

    g_connected = false;
    g_wps_started = false;
    g_wps_pending = false;
    g_wps_deadline_ms = 0;
    g_pending_bssid[0] = '\0';
    g_state_last = 0;
    g_state8_ms = 0;
    g_state9_ms = 0;
    g_state13_ms = 0;
    g_last_state_log_ms = 0;

    p2p_dhcpc_stop();
    p2p_device_enable();
}

/* .......................... WPS .......................... */

static int start_wps(const char *bssid, const char *pin)
{
    printf("[P2P ] group formed (ssid=%s), starting WPS on %s\n",
           g_peer_ssid, bssid);

    if (g_cfg.method == METHOD_PBC || (g_cfg.method == METHOD_AUTO &&
        !strcmp(g_cm, CM_STR_PBC))) {
        return wpas_cmd("WPS_PBC %s", bssid);
    }

    return wpas_cmd("WPS_PIN %s %s", bssid, pin);
}

/* GONEGO_OK 后取对端接口地址并发起 WPS; keypad 方式下 PIN 未就绪则挂起,
 * 等 "p2p_cmd pin <n>" 补发 */
static void on_group_formed(void)
{
    char resp[1024] = {0};
    char bssid[18] = {0};
    char ssid[33] = {0};
    const char *pin = g_pin;

    /* 等驱动把协商确认帧发完 (hccast 同款延时) */
    usleep(200 * 1000);

    if (p2p_get("peer_ifa", resp, sizeof(resp)) < 0) {
        printf("[P2P ] peer_ifa read failed\n");
        return;
    }

    resp_line(resp, "MAC=", bssid, sizeof(bssid));
    resp_line(resp, "SSID=", ssid, sizeof(ssid));

    if (ssid[0])
        snprintf(g_peer_ssid, sizeof(g_peer_ssid), "%s", ssid);
    if (bssid[0])
        snprintf(g_pending_bssid, sizeof(g_pending_bssid), "%s", bssid);

    if (g_cfg.method == METHOD_KEYPAD ||
        (g_cfg.method == METHOD_AUTO && !strcmp(g_cm, CM_STR_KEYPAD))) {
        if (!g_pin[0]) {
            printf("\n[P2P ] ================ NEED PIN =================\n");
            printf("[P2P ] peer %s is showing a PIN, enter it with:\n", bssid);
            printf("[P2P ]   p2p_cmd pin <PIN>\n");
            printf("[P2P ] ==============================================\n\n");
            g_wps_pending = true;
            g_wps_started = true;
            g_wps_deadline_ms = now_ms() + WPS_TIMEOUT_MS;
            return;
        }
    }

    if (!pin_valid(pin)) {
        printf("[P2P ] no valid pin to start WPS\n");
        return;
    }

    g_wps_started = true;
    g_wps_deadline_ms = now_ms() + WPS_TIMEOUT_MS;
    start_wps(bssid, pin);
}

/* .......................... state machine thread .......................... */

static void on_state_change(int st)
{
    char resp[1024] = {0};
    char val[64] = {0};

    switch (st) {
    case P2P_STATE_RX_PROVISION_DIS_REQ:
        /* 对端发来 provision discovery 请求 */
        g_state8_ms = now_ms();
        g_cm[0] = '\0';

        if (p2p_get("req_cm", resp, sizeof(resp)) == 0)
            resp_line(resp, "CM=", g_cm, sizeof(g_cm));

        if (p2p_get("peer_deva", resp, sizeof(resp)) == 0) {
            resp_line(resp, "peer_addr=", val, sizeof(val));
            if (val[0]) {
                /* 驱动输出 12 个连写 hex, 转成冒号格式便于查看 */
                char mac[18] = {0};
                int i, j = 0;
                for (i = 0; i < 12 && j < 17; i++) {
                    mac[j++] = val[i];
                    if (i % 2 == 1 && i != 11)
                        mac[j++] = ':';
                }
                mac[j] = '\0';
                snprintf(g_peer_mac, sizeof(g_peer_mac), "%s", mac);
            }
        }

        printf("\n[P2P ] ================ PROV-DISC-REQ ================\n");
        printf("[P2P ] peer        : %s\n", g_peer_mac[0] ? g_peer_mac : "?");
        printf("[P2P ] peer wants  : %s (%s)\n",
               g_cm[0] ? g_cm : "?",
               !strcmp(g_cm, CM_STR_PBC)    ? "push button" :
               !strcmp(g_cm, CM_STR_KEYPAD) ? "peer shows PIN, we input" :
               !strcmp(g_cm, CM_STR_DISPLAY)? "we show PIN, peer inputs" : "?");

        if (g_cfg.method == METHOD_PIN)
            printf("[P2P ] PIN         : %s  (请在手机端输入此 PIN)\n", g_pin);
        printf("[P2P ] ==============================================\n\n");

        /* auto 方式: 按对端请求的方式重设 got_wpsinfo (GO 协商前生效) */
        if (g_cfg.method == METHOD_AUTO) {
            int info = GOT_WPSINFO_DISPLAY;
            if (!strcmp(g_cm, CM_STR_PBC))
                info = GOT_WPSINFO_PBC;
            else if (!strcmp(g_cm, CM_STR_KEYPAD))
                info = GOT_WPSINFO_KEYPAD;
            snprintf(val, sizeof(val), "got_wpsinfo=%d", info);
            p2p_set(val);
        }

        if (g_cfg.method == METHOD_KEYPAD ||
            (g_cfg.method == METHOD_AUTO && !strcmp(g_cm, CM_STR_KEYPAD)))
            printf("[P2P ] 等待手机端 GO 协商...拿到 PIN 后用 p2p_cmd pin <n> 提交\n");
        else
            printf("[P2P ] 等待手机端 GO 协商...\n");
        break;

    case P2P_STATE_GONEGO_ING:
        g_state9_ms = now_ms();
        printf("[P2P ] GO negotiation in progress...\n");
        break;

    case P2P_STATE_GONEGO_OK:
        printf("[P2P ] GO negotiation OK\n");
        on_group_formed();
        break;

    case P2P_STATE_GONEGO_FAIL:
        printf("[P2P ] GO negotiation failed, waiting for peer retry...\n");
        break;

    case P2P_STATE_RECV_INVITE_REQ_MATCH:
        /* 手机邀请复用持久组: 驱动已按 profilefound 匹配成功(状态 12),
         * 这里补 wpas 侧入组 -- 用存的凭据直接关联, 无协商无 WPS 不弹 PIN
         * (hccast 状态 12 同款流程, 对应 Linux 上 wpas 自动接受邀请的行为) */
        usleep(200 * 1000);   /* 等驱动发完 Invitation 响应帧 */
        {
            char inv_ssid[33] = {0}, inv_bssid[18] = {0};
            int idx;

            if (p2p_get("peer_ifa", resp, sizeof(resp)) == 0) {
                resp_line(resp, "SSID=", inv_ssid, sizeof(inv_ssid));
                resp_line(resp, "MAC=", inv_bssid, sizeof(inv_bssid));
            }

            idx = profile_find(inv_ssid, inv_bssid);
            if (idx >= 0 && g_profiles[idx].wpas_id >= 0) {
                printf("[P2P ] invitation matched profile '%s', joining persistent group\n",
                       g_profiles[idx].ssid);
                g_wps_started = true;   /* 无 WPS 阶段, 防超时误复位 */
                g_wps_deadline_ms = now_ms() + WPS_TIMEOUT_MS;
                wpas_cmd("P2P_GROUP_ADD persistent=%d", g_profiles[idx].wpas_id);
            } else {
                printf("[P2P ] driver matched but no local profile ('%s' / %s), "
                       "wait peer fallback\n", inv_ssid, inv_bssid);
            }
        }
        break;

    case P2P_STATE_RECV_INVITE_REQ_DISMATCH:
        /* 手机带持久组邀请来, 但不匹配我们登记的任何 profile
         * (如手机残留了旧组记录), 手机应退回重新配对 */
        printf("[P2P ] invitation not matched (no such profile), "
               "peer should restart pairing\n");
        break;

    case P2P_STATE_PROVISIONING_ING:
        g_state13_ms = now_ms();
        printf("[P2P ] WPS in progress...\n");
        break;

    case P2P_STATE_PROVISIONING_DONE:
        break;  /* 连接成功统一在轮询里处理 */

    case P2P_STATE_RECV_INVITE_CONNECT_FAIL:
        printf("[P2P ] connect failed (state 23)\n");
        break;

    default:
        break;
    }
}

static void *p2p_thread(void *arg)
{
    (void)arg;

    printf("[P2P ] state machine thread started\n");

    while (g_thread_running) {
        int st;

        usleep(POLL_INTERVAL_US);

        if (!g_enabled)
            continue;

        st = p2p_get_status();
        if (st < 0)
            continue;

        if (st != g_state_last) {
            /* Action-frame retries can make states 8/9/11 toggle rapidly. */
            if (st != P2P_STATE_RX_PROVISION_DIS_REQ &&
                st != P2P_STATE_GONEGO_ING &&
                st != P2P_STATE_GONEGO_FAIL) {
                printf("[P2P ] state %d -> %d\n", g_state_last, st);
            } else if (!g_last_state_log_ms || now_ms() - g_last_state_log_ms >= 1000) {
                printf("[P2P ] state %d -> %d (retry)\n", g_state_last, st);
                g_last_state_log_ms = now_ms();
            }
            on_state_change(st);
            g_state_last = st;
        }

        /* 连接成功判定: 状态到达 PROVISIONING_DONE(14) */
        if (st == P2P_STATE_PROVISIONING_DONE && !g_connected) {
            int role = 0;

            g_connected = true;
            p2p_get_int("role", "Role=", &role);
            printf("\n[P2P ] ================ CONNECTED ==================\n");
            printf("[P2P ] role: %s\n",
                   role == P2P_ROLE_GO ? "GO (unexpected, tool is client-only)" :
                   role == P2P_ROLE_CLIENT ? "client" : "?");
            if (role == P2P_ROLE_CLIENT) {
                p2p_dhcpc_start();
            } else {
                printf("[P2P ] GO 角色未支持, 不启动 DHCP\n");
            }
            /* 存持久组凭据: 下次该手机投屏时走 Invitation 秒连 (无 PIN) */
            profile_store_current();
            printf("[P2P ] ==============================================\n\n");
        }

        /* 断开判定: 连接后状态离开 14, 或 WPS 阶段收到连接失败(23) */
        if (g_connected && st != P2P_STATE_PROVISIONING_DONE) {
            printf("[P2P ] disconnected (state %d)\n", st);
            p2p_rearm();
            continue;
        }

        /* HC: wpas 事件通道 -- WSC 失败的准确定位来源。错 PIN 时 wpas 上报
         * "WPS-FAIL msg=8 config_error=18"(DEV_PASSWORD_AUTH_FAILURE),
         * 成功流程只上报 WPS-SUCCESS 不会误报; 200ms 内响应 */
        if (!g_connected && g_wps_started) {
            char why[160] = {0};

            if (wpas_drain_events(why, sizeof(why))) {
                printf("[P2P ] WSC failed: %s\n", why);
                p2p_rearm();
                continue;
            }
        }

        /* 邀请路径失败(驱动原厂语义 23): 复位回监听 */
        if (!g_connected && g_wps_started &&
            st == P2P_STATE_RECV_INVITE_CONNECT_FAIL) {
            printf("[P2P ] pairing failed, re-listen\n");
            p2p_rearm();
            continue;
        }

        /* 超时兜底 */
        if (st == P2P_STATE_RX_PROVISION_DIS_REQ && g_state8_ms &&
            now_ms() - g_state8_ms > NEGO_TIMEOUT_MS) {
            printf("[P2P ] prov disc without go-nego in %ds, rearm\n",
                   (int)(NEGO_TIMEOUT_MS / 1000));
            p2p_rearm();
            continue;
        }

        if (st == P2P_STATE_GONEGO_ING && g_state9_ms &&
            now_ms() - g_state9_ms > NEGO_TIMEOUT_MS) {
            printf("[P2P ] go-nego stuck in %ds, rearm\n",
                   (int)(NEGO_TIMEOUT_MS / 1000));
            p2p_rearm();
            continue;
        }

        if (st == P2P_STATE_PROVISIONING_ING && !g_connected && g_state13_ms &&
            now_ms() - g_state13_ms > WPS_TIMEOUT_MS) {
            printf("[P2P ] WPS stuck in %ds, rearm\n",
                   (int)(WPS_TIMEOUT_MS / 1000));
            p2p_rearm();
            continue;
        }

        /* 组建立后的总兜底(含停在状态 13 的场景 -- PIN 流程里 wpas 没有
         * WPS 超时兜底): 长时间既没连上也回不到发现流程, 复位防挂死 */
        if (!g_connected && g_wps_started && g_wps_deadline_ms &&
            now_ms() > g_wps_deadline_ms) {
            printf("[P2P ] WPS deadline exceeded (state %d), rearm\n", st);
            p2p_rearm();
            continue;
        }
    }

    printf("[P2P ] state machine thread exit\n");

    return NULL;
}

/* .......................... console command .......................... */

static void p2p_usage(void)
{
    printf("Usage:\n"
           "  p2p_cmd start [-m pin|keypad|pbc|auto] [-p pin] [-n name] [-c ch] [-w]\n"
           "  p2p_cmd pin <pin>        运行中改 PIN (keypad 方式也是提交手机 PIN)\n"
           "  p2p_cmd forget           清空全部配对记录, 所有手机需重新配对\n"
           "  p2p_cmd status           打印驱动状态机/角色/配置\n"
           "  p2p_cmd stop\n"
           "\n"
           "  -p/<pin> 可指定 PIN: 传 7 位自动补 WPS 校验位, 传 8 位校验位不符\n"
           "  会自动修正末位, 4 位原样使用(部分手机会拒); 缺省自动生成 8 位。\n"
           "  默认 client 角色 (intent=0), -m pin 时打印 PIN 供手机端输入\n"
           "  (需驱动支持 p2p_set wps_cm=)。\n"
           "  持久组: 首次配对存 profile, 同一手机再次投屏 Invitation 秒连\n"
           "  (无协商无 WPS 不弹 PIN)。\n"
           "  PIN 授权: profile 绑定配对时的 PIN, 改 PIN 后旧 PIN 配对的手机\n"
           "  失授权(需重输新 PIN), 新 PIN 配对的保持秒连; 换回旧 PIN 不恢复\n"
           "  已清记录。stop 不清记录, forget 全清, 重启全清。\n");
}

static int p2p_do_start(int argc, char *argv[])
{
    pthread_attr_t attr;
    int i;

    if (g_thread_running) {
        printf("p2p_cmd already running, stop it first\n");
        return -1;
    }

    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-m") && i + 1 < argc) {
            i++;
            if (!strcasecmp(argv[i], "pin") || !strcasecmp(argv[i], "display"))
                g_cfg.method = METHOD_PIN;
            else if (!strcasecmp(argv[i], "keypad"))
                g_cfg.method = METHOD_KEYPAD;
            else if (!strcasecmp(argv[i], "pbc"))
                g_cfg.method = METHOD_PBC;
            else if (!strcasecmp(argv[i], "auto"))
                g_cfg.method = METHOD_AUTO;
            else {
                printf("unknown method: %s\n", argv[i]);
                return -1;
            }
        } else if (!strcmp(argv[i], "-p") && i + 1 < argc) {
            i++;
            if (pin_normalize(argv[i], g_cfg.pin, sizeof(g_cfg.pin)) < 0) {
                printf("invalid pin: %s (4/7/8 digits)\n", argv[i]);
                return -1;
            }
            if (strcmp(argv[i], g_cfg.pin) != 0)
                printf("[P2P ] PIN adjusted for WPS checksum: %s -> %s\n",
                       argv[i], g_cfg.pin);
        } else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
            i++;
            snprintf(g_cfg.dev_name, sizeof(g_cfg.dev_name), "%s", argv[i]);
        } else if (!strcmp(argv[i], "-c") && i + 1 < argc) {
            i++;
            g_cfg.listen_ch = atoi(argv[i]);
            g_cfg.oper_ch = g_cfg.listen_ch;
            if (g_cfg.listen_ch < 1 || g_cfg.listen_ch > 165) {
                printf("invalid channel: %s\n", argv[i]);
                return -1;
            }
        } else if (!strcmp(argv[i], "-w")) {
            g_cfg.wfd = true;
        } else {
            printf("unknown option: %s\n", argv[i]);
            p2p_usage();
            return -1;
        }
    }

    /* PIN 就绪: pin 方式没指定则自动生成; keypad 方式等运行时提交 */
    if ((g_cfg.method == METHOD_PIN || g_cfg.method == METHOD_AUTO) && !g_cfg.pin[0])
        gen_pin(g_cfg.pin, sizeof(g_cfg.pin));
    snprintf(g_pin, sizeof(g_pin), "%s", g_cfg.pin);

    memset(g_peer_mac, 0, sizeof(g_peer_mac));
    memset(g_cm, 0, sizeof(g_cm));
    g_state_last = 0;
    g_connected = false;
    g_wps_started = false;
    g_wps_pending = false;

    if (wpas_open() < 0)
        printf("[WPAS ] continue without wpa_supplicant ctrl\n");

    /* start 带 -p 换 PIN 时同样执行授权同步 (g_cfg.pin 跨 stop/start 保留,
     * 未换 PIN 时此处为空操作, 不会误删) */
    profile_sync_pin(g_pin);

    if (p2p_device_enable() < 0) {
        wpas_close();
        return -1;
    }

    if ((g_cfg.method == METHOD_PIN || g_cfg.method == METHOD_AUTO) && g_pin[0]) {
        printf("\n[P2P ] >>>>>>>>>>>>>> PIN: %s <<<<<<<<<<<<<<\n", g_pin);
        printf("[P2P ] 手机连接本设备并选择键盘输入 PIN 时, 输入上面的 PIN\n\n");
    } else if (g_cfg.method == METHOD_KEYPAD) {
        printf("\n[P2P ] keypad 方式: 手机显示 PIN 后用 p2p_cmd pin <n> 提交\n\n");
    }

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x4000);
    g_thread_running = true;
    if (pthread_create(&g_tid, &attr, p2p_thread, NULL) != 0) {
        printf("create p2p thread failed\n");
        g_thread_running = false;
        p2p_device_disable();
        wpas_close();
        pthread_attr_destroy(&attr);
        return -1;
    }
    pthread_attr_destroy(&attr);

    return 0;
}

static int p2p_do_stop(void)
{
    if (!g_thread_running) {
        printf("p2p_cmd not running\n");
        return 0;
    }

    g_thread_running = false;
    pthread_join(g_tid, NULL);
    g_tid = 0;

    p2p_dhcpc_stop();
    p2p_device_disable();
    wpas_close();

    printf("p2p_cmd stopped\n");

    return 0;
}

static int p2p_do_status(void)
{
    int st = 0, role = 0;
    char resp[1024] = {0};
    char val[64] = {0};

    p2p_get_int("status", "Status=", &st);
    p2p_get_int("role", "Role=", &role);

    printf("tool    : %s (thread %s) %s\n", g_thread_running ? "running" : "stopped",
           g_thread_running ? "alive" : "none",
           g_got_ip ? "got-ip" : "no-ip");
    printf("method  : %s, pin: %s\n", method_name(g_cfg.method),
           g_pin[0] ? g_pin : "<not set>");
    printf("driver  : state=%d role=%d (%s) %s\n", st, role,
           role == P2P_ROLE_GO ? "GO" : role == P2P_ROLE_CLIENT ? "client" : "?",
           g_enabled ? "enabled" : "disabled");

    if (p2p_get("peer_ifa", resp, sizeof(resp)) == 0) {
        if (resp_line(resp, "SSID=", val, sizeof(val)) == 0 && val[0])
            printf("peer    : ssid=%s", val);
        if (resp_line(resp, "MAC=", val, sizeof(val)) == 0 && val[0])
            printf(" bssid=%s", val);
        if (resp_line(resp, "DEVICE_NAME=", val, sizeof(val)) == 0 && val[0])
            printf(" name=\"%s\"", val);
        printf("\n");
    }

    printf("last cm : %s\n", g_cm[0] ? g_cm : "-");

    return 0;
}

static int p2p_do_pin(const char *pin)
{
    char norm[16];

    if (!pin || pin_normalize(pin, norm, sizeof(norm)) < 0) {
        printf("invalid pin: %s (4/7/8 digits)\n", pin ? pin : "");
        return -1;
    }

    snprintf(g_pin, sizeof(g_pin), "%s", norm);
    printf("[P2P ] pin set to %s\n", g_pin);
    profile_sync_pin(g_pin);

    if (g_wps_pending && g_pending_bssid[0] && !g_connected) {
        g_wps_pending = false;
        printf("[P2P ] pending WPS resuming with %s on %s\n", g_pin, g_pending_bssid);
        return start_wps(g_pending_bssid, g_pin);
    }

    /* A runtime PIN change starts a new pairing transaction. */
    if (g_enabled) {
        printf("[P2P ] PIN changed: reset P2P negotiation\n");
        p2p_rearm();
    }

    return 0;
}

static int p2p_cmd_main(int argc, char *argv[])
{
    if (argc < 2) {
        p2p_usage();
        return 0;
    }

    if (!strcmp(argv[1], "start"))
        return p2p_do_start(argc, argv);

    if (!strcmp(argv[1], "stop"))
        return p2p_do_stop();

    if (!strcmp(argv[1], "status"))
        return p2p_do_status();

    if (!strcmp(argv[1], "pin"))
        return p2p_do_pin(argc > 2 ? argv[2] : NULL);

    if (!strcmp(argv[1], "forget")) {
        profiles_clear_all();
        printf("[P2P ] all persistent profiles cleared, "
               "every phone must re-pair\n");
        return 0;
    }

    p2p_usage();
    return (strcmp(argv[1], "help") == 0) ? 0 : -1;
}

CONSOLE_CMD(p2p_cmd, "wifi", p2p_cmd_main, CONSOLE_CMD_MODE_SELF,
            "RTL8733BU wext P2P client pairing test (PIN/PBC)")
