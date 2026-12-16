/*
 * demo5/hid_tp_debug_square.c - HID report sender for demo5 validation.
 *
 * This command is intentionally separated from the real demo path. Use it
 * when g_cm_demo6 is running without a physical touch input device.
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <getopt.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/time.h>

#include <kernel/lib/console.h>

#define DEMO5_DBG_HIDG_PATH       "/dev/hidg-other"
#define DEMO5_DBG_CONTACT_TOTAL   5
#define DEMO5_DBG_REPORT_ID       0x91
#define DEMO5_DBG_REPORT_INTERVAL_US (100 * 1000)
#define DEMO5_DBG_START_DELAY_US  (1000 * 1000)
#define DEMO5_DBG_TP_WIDTH        1920
#define DEMO5_DBG_TP_HEIGHT       1200
#define DEMO5_DBG_SQUARE_SIZE     200
#define DEMO5_DBG_STEPS_PER_SIDE  10
#define DEMO5_DBG_SQUARE_LOOPS    2
#define DEMO5_DBG_STEPS_PER_LOOP  (DEMO5_DBG_STEPS_PER_SIDE * 4)
#define DEMO5_DBG_TWO_FINGER_STEPS_PER_LOOP 40
#define DEMO5_DBG_TWO_FINGER_LOOPS 2
#define DEMO5_DBG_TWO_FINGER_MIN_SPAN 100
#define DEMO5_DBG_TWO_FINGER_MAX_SPAN 300
#define DEMO5_DBG_TWO_FINGER_LEAD_IN_STEPS 5
#define DEMO5_DBG_TWO_FINGER_RELEASE_STEPS 3

enum dbg_touch_pattern {
    DBG_TOUCH_PATTERN_SINGLE_SQUARE = 0,
    DBG_TOUCH_PATTERN_TWO_FINGER,
};

struct dbg_tp_contact_report {
    union {
        struct {
            uint8_t tip_switch : 1;
            uint8_t touch_valid : 1;
            uint8_t reserved : 6;
        };
        uint8_t flags;
    };
    uint8_t contact_identifier;
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
} __attribute__((packed));

struct dbg_tp_report {
    uint8_t report_id;
    struct dbg_tp_contact_report contact[DEMO5_DBG_CONTACT_TOTAL];
    uint8_t contact_count;
    uint16_t scan_time;
} __attribute__((packed));

static volatile bool g_dbg_stop;
static pthread_t g_dbg_tid;
static volatile bool g_dbg_tid_valid;
static char g_dbg_hidg_path[128] = DEMO5_DBG_HIDG_PATH;
static enum dbg_touch_pattern g_dbg_pattern = DBG_TOUCH_PATTERN_SINGLE_SQUARE;

static uint16_t dbg_scan_time_100us(void)
{
    struct timeval cur;

    gettimeofday(&cur, NULL);
    return (uint16_t)((uint32_t)cur.tv_sec * 10000U + (uint32_t)cur.tv_usec / 100U);
}

static void dbg_set_contact(struct dbg_tp_report *report, unsigned int idx,
                            uint16_t x, uint16_t y, bool down)
{
    if (idx >= DEMO5_DBG_CONTACT_TOTAL)
        return;

    report->contact[idx].tip_switch = down ? 1 : 0;
    report->contact[idx].touch_valid = down ? 1 : 0;
    report->contact[idx].contact_identifier = (uint8_t)idx;
    report->contact[idx].x = x;
    report->contact[idx].y = y;
    report->contact[idx].width = 1;
    report->contact[idx].height = 1;
    if (down)
        report->contact_count++;
}

static void dbg_init_report(struct dbg_tp_report *report)
{
    memset(report, 0, sizeof(*report));
    report->report_id = DEMO5_DBG_REPORT_ID;
    report->scan_time = dbg_scan_time_100us();
}

static void dbg_fill_one_finger_report(struct dbg_tp_report *report,
                                       uint16_t x, uint16_t y, bool down)
{
    dbg_init_report(report);
    dbg_set_contact(report, 0, x, y, down);
}

static void dbg_fill_two_finger_report(struct dbg_tp_report *report,
                                       uint16_t x0, uint16_t y0,
                                       uint16_t x1, uint16_t y1,
                                       bool down0, bool down1)
{
    dbg_init_report(report);
    dbg_set_contact(report, 0, x0, y0, down0);
    dbg_set_contact(report, 1, x1, y1, down1);
}

static void dbg_square_point(unsigned int step, uint16_t *x, uint16_t *y)
{
    const uint16_t cx = DEMO5_DBG_TP_WIDTH / 2;
    const uint16_t cy = DEMO5_DBG_TP_HEIGHT / 2;
    const uint16_t side = DEMO5_DBG_SQUARE_SIZE;
    const unsigned int edge = (step / DEMO5_DBG_STEPS_PER_SIDE) & 0x3;
    const unsigned int pos = step % DEMO5_DBG_STEPS_PER_SIDE;
    const uint16_t delta = (uint16_t)((side * pos) / DEMO5_DBG_STEPS_PER_SIDE);

    switch (edge) {
    case 0:
        *x = cx + delta;
        *y = cy;
        break;
    case 1:
        *x = cx + side;
        *y = cy + delta;
        break;
    case 2:
        *x = cx + side - delta;
        *y = cy + side;
        break;
    default:
        *x = cx;
        *y = cy + side - delta;
        break;
    }
}

static void dbg_two_finger_points(unsigned int step,
                                  uint16_t *x0, uint16_t *y0,
                                  uint16_t *x1, uint16_t *y1)
{
    const uint16_t cx = DEMO5_DBG_TP_WIDTH / 2;
    const uint16_t cy = DEMO5_DBG_TP_HEIGHT / 2;
    const unsigned int phase = step % DEMO5_DBG_TWO_FINGER_STEPS_PER_LOOP;
    const unsigned int half = DEMO5_DBG_TWO_FINGER_STEPS_PER_LOOP / 2;
    unsigned int pos = phase;
    uint16_t span;

    if (pos > half)
        pos = DEMO5_DBG_TWO_FINGER_STEPS_PER_LOOP - pos;

    span = (uint16_t)(DEMO5_DBG_TWO_FINGER_MIN_SPAN +
           ((DEMO5_DBG_TWO_FINGER_MAX_SPAN - DEMO5_DBG_TWO_FINGER_MIN_SPAN) * pos) / half);

    *x0 = cx - span;
    *y0 = cy - 80;
    *x1 = cx + span;
    *y1 = cy + 80;
}

static int dbg_write_report(int fd, struct dbg_tp_report *report)
{
    int ret = write(fd, report, sizeof(*report));

    if (ret != (int)sizeof(*report)) {
        printf("g_cm_demo6_hid_debug: write failed ret=%d errno=%d\n",
               ret, errno);
        return -EIO;
    }

    return 0;
}

static int dbg_send_two_finger_release(int fd, struct dbg_tp_report *report)
{
    uint16_t x0;
    uint16_t y0;
    uint16_t x1;
    uint16_t y1;
    int ret;
    int i;

    dbg_two_finger_points(0, &x0, &y0, &x1, &y1);

    for (i = 0; i < DEMO5_DBG_TWO_FINGER_RELEASE_STEPS; i++) {
        dbg_fill_two_finger_report(report, x0, y0, x1, y1, false, true);
        ret = dbg_write_report(fd, report);
        if (ret)
            return ret;
        usleep(DEMO5_DBG_REPORT_INTERVAL_US);
    }

    dbg_fill_two_finger_report(report, x0, y0, x1, y1, false, false);
    return dbg_write_report(fd, report);
}

static int dbg_open_hidg(void)
{
    int fd;

    while (!g_dbg_stop) {
        fd = open(g_dbg_hidg_path, O_RDWR);
        if (fd >= 0)
            return fd;

        printf("g_cm_demo6_hid_debug: waiting for %s, errno=%d\n",
               g_dbg_hidg_path, errno);
        usleep(500 * 1000);
    }

    return -1;
}

static void *dbg_square_thread(void *arg)
{
    struct dbg_tp_report report;
    const enum dbg_touch_pattern pattern = g_dbg_pattern;
    const unsigned int total_steps =
        (pattern == DBG_TOUCH_PATTERN_TWO_FINGER) ?
        (DEMO5_DBG_TWO_FINGER_LEAD_IN_STEPS +
         DEMO5_DBG_TWO_FINGER_STEPS_PER_LOOP * DEMO5_DBG_TWO_FINGER_LOOPS) :
        (DEMO5_DBG_STEPS_PER_LOOP * DEMO5_DBG_SQUARE_LOOPS);
    unsigned int step = 0;
    int fd;

    (void)arg;

    fd = dbg_open_hidg();
    if (fd < 0)
        goto out;

    printf("g_cm_demo6_hid_debug: sending %u %s reports to %s\n",
           total_steps,
           (pattern == DBG_TOUCH_PATTERN_TWO_FINGER) ? "two-finger" : "single-square",
           g_dbg_hidg_path);

    printf("g_cm_demo6_hid_debug: start after %u ms\n",
           DEMO5_DBG_START_DELAY_US / 1000);
    usleep(DEMO5_DBG_START_DELAY_US);

    while (!g_dbg_stop && step < total_steps) {
        int ret;

        if (pattern == DBG_TOUCH_PATTERN_TWO_FINGER) {
            unsigned int move_step = 0;
            uint16_t x0;
            uint16_t y0;
            uint16_t x1;
            uint16_t y1;
            bool second_down = step >= DEMO5_DBG_TWO_FINGER_LEAD_IN_STEPS;

            if (second_down)
                move_step = step - DEMO5_DBG_TWO_FINGER_LEAD_IN_STEPS;
            dbg_two_finger_points(move_step, &x0, &y0, &x1, &y1);
            dbg_fill_two_finger_report(&report, x0, y0, x1, y1, true, second_down);
        } else {
            uint16_t x;
            uint16_t y;

            dbg_square_point(step, &x, &y);
            dbg_fill_one_finger_report(&report, x, y, true);
        }

        ret = dbg_write_report(fd, &report);
        if (ret) {
            usleep(500 * 1000);
            continue;
        }

        step++;
        usleep(DEMO5_DBG_REPORT_INTERVAL_US);
    }

    if (pattern == DBG_TOUCH_PATTERN_TWO_FINGER) {
        dbg_send_two_finger_release(fd, &report);
    } else {
        dbg_fill_one_finger_report(&report,
                                   DEMO5_DBG_TP_WIDTH / 2,
                                   DEMO5_DBG_TP_HEIGHT / 2,
                                   false);
        dbg_write_report(fd, &report);
    }
    close(fd);

out:
    g_dbg_tid_valid = false;
    g_dbg_stop = false;
    printf("g_cm_demo6_hid_debug: stopped\n");
    return NULL;
}

static void dbg_help(void)
{
    printf("g_cm_demo6_hid_debug: send synthetic HID touch reports for demo5\n");
    printf("  Usage: g_cm_demo6_hid_debug [-d <hidg_path>] [-2] [-s]\n");
    printf("  -d <hidg_path>  HID gadget node (default %s)\n", DEMO5_DBG_HIDG_PATH);
    printf("  -2              Finger 0 touches first, then finger 1 joins and both move twice\n");
    printf("  -s              Stop sending reports\n");
    printf("  Default pattern one finger draws a 200x200 square twice, one report every 100ms\n");
}

static int dbg_setup(int argc, char **argv)
{
    pthread_attr_t attr;
    bool stop_only = false;
    enum dbg_touch_pattern pattern = DBG_TOUCH_PATTERN_SINGLE_SQUARE;
    int ch;
    int ret;

    opterr = 0;
    optind = 0;

    while ((ch = getopt(argc, argv, "hHsS2d:D:")) != -1) {
        switch (ch) {
        case 'h':
        case 'H':
            dbg_help();
            return 0;
        case 'd':
        case 'D':
            strncpy(g_dbg_hidg_path, optarg, sizeof(g_dbg_hidg_path) - 1);
            g_dbg_hidg_path[sizeof(g_dbg_hidg_path) - 1] = '\0';
            break;
        case 's':
        case 'S':
            stop_only = true;
            break;
        case '2':
            pattern = DBG_TOUCH_PATTERN_TWO_FINGER;
            break;
        default:
            dbg_help();
            return -EINVAL;
        }
    }

    if (stop_only) {
        g_dbg_stop = true;
        return 0;
    }

    if (g_dbg_tid_valid) {
        printf("g_cm_demo6_hid_debug: already running, use -s to stop first\n");
        return -EBUSY;
    }

    g_dbg_stop = false;
    g_dbg_pattern = pattern;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 8192);
    g_dbg_tid_valid = true;
    ret = pthread_create(&g_dbg_tid, &attr, dbg_square_thread, NULL);
    pthread_attr_destroy(&attr);
    if (ret) {
        g_dbg_tid_valid = false;
        printf("g_cm_demo6_hid_debug: pthread_create failed: %d\n", ret);
        return ret;
    }

    printf("g_cm_demo6_hid_debug: started\n");
    return 0;
}

CONSOLE_CMD(g_cm_demo6_hid_debug, "usb", dbg_setup, CONSOLE_CMD_MODE_SELF,
            "Composite demo5 HID debug square sender")
