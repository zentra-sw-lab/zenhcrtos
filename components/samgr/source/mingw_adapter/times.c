#include <sys/time.h>
#include "times.h"
#include <unistd.h>

clock_t times(struct tms *buffer) {
    struct timeval tv;

    // 获取当前时间(用于模拟墙上时钟时间)
    if (gettimeofday(&tv, NULL) == -1) {
        return (clock_t)-1;
    }

    // 填充tms结构(模拟值)
    // 注意: gettimeofday无法获取真正的进程CPU时间，这里只是示例
    buffer->tms_utime = 0;    // 用户CPU时间(无法准确获取)
    buffer->tms_stime = 0;    // 系统CPU时间(无法准确获取)
    buffer->tms_cutime = 0;   // 子进程用户CPU时间
    buffer->tms_cstime = 0;   // 子进程系统CPU时间

    // 返回从Epoch开始的毫秒数(模拟times的返回值)
    return (clock_t)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
}