#include <stdio.h>
#include <string.h>
#include <getopt.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <malloc.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <cpu_func.h>
#include <pthread.h>

#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

typedef struct{
    pthread_t thread_id;
    uint32_t sleep_us;
    volatile int task_running;
    int freq_gov_mode;
    unsigned int cpu_freq;
}CPU_TEST_INFO_t;

static CPU_TEST_INFO_t m_cpu_test = {
    .thread_id = 0,
    .sleep_us = 1000000,
    .task_running = 0,
    .freq_gov_mode = 0,
};

static const char help_cpu_test_task[] = 
        "Start a task to occupy CPU time to test CPU governing. \n\t\t\t"
        "-c: create and start a task\n\t\t\t"
        "-s: adjust the sleep time in us. IDEL time is \n\t\t\t"
        "-q: stop and quit the task\n\t\t\t"
        "-t: show the task status: runing, sleep time?\n\t\t\t"
        "-h: show this help\n"
        ;

static const char help_cpu_test_mode[] = 
        "Set cpu dynamic frequency mode and CPU freqency. \n\t\t\t"
        "-m: 0, performance, old mode\n\t\t\t"
        "    1, userspace, user can set the cpu clock\n\t\t\t"
        "    2, ondemand, cpufreq policy governor\n\t\t\t"
        "    3, conservative, cpufreq governor\n\t\t\t"
        "-f: set CPU clock(Mhz), only valid in userspace(1) mode!!!!\n\t\t\t"
        "    mode set 800, to set CPU clock 800Mhz\n\t\t\t"
        "-h: show this help\n"
        ;

__attribute__ ((weak)) unsigned int get_cpu_freq_gov_mode(void)
{
    return m_cpu_test.freq_gov_mode;
}

static int cpu_test_init(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return 0;
}

static void *cpu_test_task_run(void *param)
{
    while (m_cpu_test.task_running){
        usleep(m_cpu_test.sleep_us);
    }

    printf("%s(), exit!\n", __func__);
    return NULL;
}

static int cpu_test_task_create(void)
{
    if (m_cpu_test.task_running){
        printf("CPU task is running!\n");
        return -1;
    }

    m_cpu_test.task_running = 1;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x1000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_JOINABLE); //release task resource by pthread_cancel
    pthread_create(&m_cpu_test.thread_id, &attr, cpu_test_task_run, NULL);
    pthread_attr_destroy(&attr);

    printf("Create CPU task!\n");

    return 0;
}

static void cpu_test_satus(void)
{
    m_cpu_test.freq_gov_mode = get_cpu_freq_gov_mode();
    m_cpu_test.cpu_freq = __cpu_clock_mhz;

    printf("\nCPU status:\n\t");
    printf("CPU clock: %dMhz, default CPU clock: %dMhz\n\t", 
        (int)__cpu_clock_mhz, (int)__default_cpu_clock_mhz);
    printf("CPU test task %s!\n\t", m_cpu_test.task_running ? "running" : "stop");
    printf("CPU test task sleep: %dus\n\t", (int)m_cpu_test.sleep_us);
    printf("CPU test freq gov mode: %d\n", (int)m_cpu_test.freq_gov_mode);
}

static int cpu_task_test(int argc, char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
    int create_flag = 0;
    int sleep_flag = 0;
    int quit_flag = 0;

    while ((opt = getopt(argc, &argv[0], "cs:qth")) != EOF) {
        switch (opt) {
        case 'c':
            create_flag = 1;
            break;
        case 's':
            m_cpu_test.sleep_us = strtoll(optarg, NULL, 0);
            sleep_flag = 1;
            break;
        case 'q':
            quit_flag = 1;
            break;
        case 't':
            cpu_test_satus();
            return 0;
            break;
        case 'h':
        default:
            printf("%s", help_cpu_test_task);
            break;
        }
    }

    if (quit_flag){
        if (m_cpu_test.task_running){
            m_cpu_test.task_running = 0;
            pthread_join(m_cpu_test.thread_id, NULL);
            printf("CPU task quit!\n");
        } else {
            printf("No CPU task!\n");
        }
    } else {
        if (create_flag) 
            cpu_test_task_create();
    }

    cpu_test_satus();

    return 0;
}

static int cpu_mode_test(int argc, char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
    int cpu_freq_gov_mode = -1;
    int cpu_freq = -1;

    while ((opt = getopt(argc, &argv[0], "m:f:h")) != EOF) {
        switch (opt) {
        case 'm':
            cpu_freq_gov_mode = atoi(optarg);
            break;
        case 'f':
            cpu_freq = atoi(optarg);
            break;
        case 'h':
        default:
            printf("%s", help_cpu_test_mode);
            break;
        }
    }

    if (cpu_freq_gov_mode != -1){
        if (!set_cpu_freq_gov_mode((unsigned int)cpu_freq_gov_mode)){
            m_cpu_test.freq_gov_mode = cpu_freq_gov_mode;
            printf("Set CPU mode %d OK!\n", cpu_freq_gov_mode);
        } else {
            printf("Set CPU mode %d fail! Can not change mode!\n", cpu_freq_gov_mode);
        }
    }

    if (cpu_freq != -1){
        if (cpu_freq <5 || cpu_freq > 1500){
            printf("Fail: CPU freqency must be in clock 5 ~ 1500Mhz(%dMhz)\n", (int)cpu_freq);    
        } else {
            printf("Change CPU clock to %dMhz\n", (int)cpu_freq);
            if (1 != get_cpu_freq_gov_mode()){
                printf("Fail: Change CPU clock must be in userspace mode(1)\n");
            } else {
                //param: digtal pll, xMhz
                set_cpu_clock(7, cpu_freq);
                m_cpu_test.cpu_freq = cpu_freq;
            }
        }
    }

    cpu_test_satus();
    return 0;
}


CONSOLE_CMD(cpu_test, NULL, cpu_test_init, CONSOLE_CMD_MODE_SELF,
    "enterint CPU statistics test\n\t")

CONSOLE_CMD(task,  "cpu_test", cpu_task_test, CONSOLE_CMD_MODE_SELF, help_cpu_test_task)

CONSOLE_CMD(mode,  "cpu_test", cpu_mode_test, CONSOLE_CMD_MODE_SELF, help_cpu_test_mode)
