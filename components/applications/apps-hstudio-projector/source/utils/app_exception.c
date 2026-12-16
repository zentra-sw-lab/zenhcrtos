/*app_exception.c*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <ucontext.h>
#include <sys/syscall.h>
#include <dirent.h>
#include <ctype.h>
#include <kernel/lib/console.h>
#include "actions_common.h"
#include "../app/actions_public.h"

#ifdef STACK_DEBUG
#define STACK_DEBUG_PRINT(...) printf(__VA_ARGS__)
#else
#define STACK_DEBUG_PRINT(...) ((void)0)
#endif

/* memory maps section */
typedef struct {
    uint32_t start_addr;
    uint32_t end_addr;
    char path[256];
    char perms[8];
} map_segment_t;

static map_segment_t *g_segments = NULL;
static int g_segment_count = 0;

/* 地址有效性检查相关常量 */
#define MIN_VALID_ADDR       0x00400000UL  /* 最小有效代码地址 */
#define MAX_VALID_ADDR       0x7FFFFFFFUL  /* 最大有效地址（用户空间） */
#define STACK_SEARCH_LIMIT    512          /* 限制栈搜索范围（减少误报） */
#define MAX_BACKTRACE_DEPTH   64           /* 最大回溯深度 */
#define PROLOGUE_SCAN_BYTES   0x2000       /* 向前扫描的最大字节数 */
#define MAX_FRAME_SIZE_GUARD  0x4000       /* 防止非法巨大栈帧 */
#define PROLOGUE_FORWARD_MAX  0x80         /* 向前查找保存RA的范围（字节） */
#define REG_SP                29
#define REG_RA                31
#define REMOTE_BT_SIGNAL      SIGUSR2

static pid_t get_current_tid(void)
{
#ifdef SYS_gettid
    return (pid_t)syscall(SYS_gettid);
#else
    return getpid();
#endif
}

/* 已打印的地址集合（用于去重） */
static uint32_t printed_addrs[MAX_BACKTRACE_DEPTH];
static int printed_count = 0;

/* 用于内存可读性检查的信号处理标志 */
static volatile sig_atomic_t g_sigsegv_caught = 0;

/* SIGSEGV 信号处理函数（用于内存可读性检查） */
static void sigsegv_handler_for_readcheck(int sig)
{
    (void)sig;
    g_sigsegv_caught = 1;
}

typedef struct {
    volatile int active;
    volatile int done;
    pid_t target_tid;
    uint32_t sp;
    uint32_t ra;
    uint32_t pc;
} remote_bt_capture_t;

static remote_bt_capture_t g_remote_bt_capture = {0};
static int g_remote_bt_handler_installed = 0;

static void remote_bt_signal_handler(int sig, siginfo_t *info, void *context)
{
    (void)sig;
    (void)info;
    if (!g_remote_bt_capture.active || !context) {
        return;
    }

    ucontext_t *uc = (ucontext_t *)context;
    uint32_t sp = 0;
    uint32_t pc = 0;
    uint32_t ra = 0;

#if defined(__mips__)

  #if defined(REG_SP)
    sp = (uint32_t)uc->uc_mcontext.gregs[REG_SP];
  #else
    sp = (uint32_t)uc->uc_mcontext.gregs[29];
  #endif

  #if defined(REG_EPC)
    pc = (uint32_t)uc->uc_mcontext.gregs[REG_EPC];
  #else
    pc = (uint32_t)uc->uc_mcontext.pc;
  #endif

  #if defined(REG_RA)
    ra = (uint32_t)uc->uc_mcontext.gregs[REG_RA];
  #else
    ra = (uint32_t)uc->uc_mcontext.gregs[31];
  #endif

#endif /* __mips__ */

    g_remote_bt_capture.sp = sp;
    g_remote_bt_capture.pc = pc;
    g_remote_bt_capture.ra = ra;
    __sync_synchronize();
    g_remote_bt_capture.done = 1;
}

static void ensure_remote_bt_handler(void)
{
    if (g_remote_bt_handler_installed) {
        return;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = remote_bt_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO | SA_RESTART;

    if (sigaction(REMOTE_BT_SIGNAL, &sa, NULL) == 0) {
        g_remote_bt_handler_installed = 1;
    }
}

static int capture_thread_context(pid_t tid, uint32_t *sp_out,
                                  uint32_t *ra_out, uint32_t *pc_out)
{
   ensure_remote_bt_handler();
    if (!g_remote_bt_handler_installed) {
        return 0;
    }

    g_remote_bt_capture.active = 1;
    g_remote_bt_capture.done = 0;
    g_remote_bt_capture.target_tid = tid;

    int ret = syscall(SYS_tgkill, getpid(), tid, REMOTE_BT_SIGNAL);
    if (ret != 0) {
        g_remote_bt_capture.active = 0;
        return 0;
    }

    for (int i = 0; i < 2000; i++) {
        if (g_remote_bt_capture.done) {
            break;
        }
        usleep(1000);
    }

    g_remote_bt_capture.active = 0;

    if (!g_remote_bt_capture.done) {
        return 0;
    }

    if (sp_out) {
        *sp_out = g_remote_bt_capture.sp;
    }
    if (ra_out) {
        *ra_out = g_remote_bt_capture.ra;
    }
    if (pc_out) {
        *pc_out = g_remote_bt_capture.pc;
    }
    return 1;
}

/* 精确回溯运行环境覆盖（用于外部线程） */
static pid_t g_bt_override_pid = -1;
static pid_t g_bt_override_tid = -1;
static uint32_t g_bt_override_ra = 0;
static int g_bt_override_is_pc = 0;
static int g_bt_override_active = 0;

static void set_backtrace_override(pid_t pid, pid_t tid, uint32_t start_addr, int is_pc)
{
    g_bt_override_pid = pid;
    g_bt_override_tid = tid;
    g_bt_override_ra = start_addr;
    g_bt_override_is_pc = is_pc;
    g_bt_override_active = 1;
}

static void clear_backtrace_override(void)
{
    g_bt_override_pid = -1;
    g_bt_override_tid = -1;
    g_bt_override_ra = 0;
    g_bt_override_is_pc = 0;
    g_bt_override_active = 0;
}

static pid_t g_stack_override_pid = -1;
static pid_t g_stack_override_tid = -1;

static void set_stack_print_context(pid_t pid, pid_t tid)
{
    g_stack_override_pid = pid;
    g_stack_override_tid = tid;
}

static void clear_stack_print_context(void)
{
    g_stack_override_pid = -1;
    g_stack_override_tid = -1;
}

typedef struct {
    uint32_t frame_size;
    int32_t ra_offset;
    uint32_t prologue_addr;
} mips_frame_info_t;

static int read_exec_u32(uint32_t addr, uint32_t *value);
static int decode_mips_prologue(uint32_t addr, int addr_is_pc, int prefer_larger_frame, mips_frame_info_t *info);
static int unwind_next_frame(uint32_t current_sp, uint32_t current_addr, int addr_is_pc,
                             uint32_t *next_sp, uint32_t *next_ra,
                             uint32_t *saved_ra_addr);

//Get cpu registers
void get_mips_registers(uint32_t *pc, uint32_t *sp, uint32_t *ra)
{
    // 通过内联汇编获取寄存器值
    __asm__ volatile (
        "move %0, $31\n\t"   // $31是ra寄存器
        "move %1, $29\n\t"   // $29是sp寄存器
        : "=r"(*ra), "=r"(*sp)
    );

    // PC不能直接读取，但可以通过一个小技巧获取：调用一个空函数，其返回地址就是当前PC+8
    *pc = (uint32_t)__builtin_return_address(0) - 8; // 调整延时槽的影响
}

// parse /proc/pid/maps to get memory maps of apps and libso
int parse_maps_file(pid_t pid)
{
    char maps_path[64];
    FILE *maps_file;
    char line[1024];

    if (pid == getpid()) {
        snprintf(maps_path, sizeof(maps_path), "/proc/self/maps");
    } else {
        snprintf(maps_path, sizeof(maps_path), "/proc/%d/maps", pid);
    }

    maps_file = fopen(maps_path, "r");
    if (!maps_file) {
        perror("fopen maps file failed");
        return -1;
    }

    g_segment_count = 0;
    int max_segments = 0;

    while (fgets(line, sizeof(line), maps_file)) {
        uint32_t start, end;
        char perms[8], device[16], inode[32], path[256];
        int fields_parsed;

        // 解析maps文件行格式: start-end perms offset device inode [path]
        fields_parsed = sscanf(line, "%x-%x %7s %*x %15s %31s %255[^\n]",
                              &start, &end, perms, device, inode, path);

        // 只关注有执行权限(x)且有映射文件的段
        if (strchr(perms, 'x') != NULL && fields_parsed >= 6) {
            // 动态扩展数组大小
            if (g_segment_count >= max_segments) {
                max_segments = (max_segments == 0) ? 32 : max_segments * 2;
                g_segments = realloc(g_segments, max_segments * sizeof(map_segment_t));
                if (!g_segments) {
                    perror("realloc failed");
                    fclose(maps_file);
                    return -1;
                }
            }

            // 保存段信息
            g_segments[g_segment_count].start_addr = start;
            g_segments[g_segment_count].end_addr = end;
            strncpy(g_segments[g_segment_count].perms, perms,
                   sizeof(g_segments[g_segment_count].perms) - 1);
            strncpy(g_segments[g_segment_count].path, path,
                   sizeof(g_segments[g_segment_count].path) - 1);

            g_segment_count++;
        }
    }

    fclose(maps_file);
    printf("Parsed %d executable segments\n", g_segment_count);
    return g_segment_count;
}

/* 检查地址是否已经打印过（去重） */
static int is_addr_printed(uint32_t addr)
{
    for (int i = 0; i < printed_count; i++) {
        if (printed_addrs[i] == addr) {
            return 1;
        }
    }
    return 0;
}

/* 添加地址到已打印列表 */
static void add_printed_addr(uint32_t addr)
{
    if (printed_count < MAX_BACKTRACE_DEPTH) {
        printed_addrs[printed_count++] = addr;
    }
}

/* 清空已打印地址列表 */
static void clear_printed_addrs(void)
{
    printed_count = 0;
}

/* 检查内存地址是否可读（避免段错误） */
static int is_memory_readable(const void *addr, size_t size)
{
    uint32_t addr_val = (uint32_t)(uintptr_t)addr;
    
    /* 基本范围检查 */
    if (addr_val < MIN_VALID_ADDR || addr_val > MAX_VALID_ADDR) {
        return 0;
    }
    
    /* 检查地址对齐 */
    if (addr_val & 0x3) {
        return 0;
    }
    
    /* 使用信号处理来安全地检查内存可读性 */
    struct sigaction old_sa, new_sa;
    sigemptyset(&new_sa.sa_mask);
    new_sa.sa_handler = sigsegv_handler_for_readcheck;
    new_sa.sa_flags = 0;
    
    if (sigaction(SIGSEGV, &new_sa, &old_sa) != 0) {
        return 0;
    }
    
    g_sigsegv_caught = 0;
    
    /* 尝试读取内存（使用 volatile 避免优化） */
    volatile uint32_t *test_ptr = (volatile uint32_t *)addr;
    volatile uint32_t test_value = *test_ptr;
    (void)test_value; /* 避免未使用变量警告 */
    
    /* 恢复信号处理 */
    sigaction(SIGSEGV, &old_sa, NULL);
    
    return !g_sigsegv_caught;
}

/* 子函数2: 查找地址对应的映射段并计算偏移 */
static const map_segment_t* find_mapping_with_offset(uint32_t addr, uint32_t *offset)
{
    for (int i = 0; i < g_segment_count; i++) {
        if (addr >= g_segments[i].start_addr && addr < g_segments[i].end_addr) {
            *offset = addr - g_segments[i].start_addr;
            return &g_segments[i];
        }
    }
    return NULL;
}

/* 判断地址是否位于可执行段 */
static int is_basic_code_address(uint32_t addr)
{
    if (addr == 0 || addr == 0xFFFFFFFF) {
        return 0;
    }
    
    if (addr < MIN_VALID_ADDR || addr > MAX_VALID_ADDR) {
        return 0;
    }
    
    if (addr & 0x3) {
        return 0;
    }
    
    uint32_t offset;
    const map_segment_t *segment = find_mapping_with_offset(addr, &offset);
    if (segment == NULL) {
        return 0;
    }
    
    if (strstr(segment->path, "stack") || strstr(segment->path, "heap")) {
        return 0;
    }
    
    return 1;
}

/* 改进的地址有效性检查（带去重） */
static int is_valid_code_address(uint32_t addr)
{
    if (!is_basic_code_address(addr)) {
        return 0;
    }
    
    if (is_addr_printed(addr)) {
        return 0;
    }
    
    return 1;
}

/* 读取可执行内存中的指令 */
static int read_exec_u32(uint32_t addr, uint32_t *value)
{
    if (!value) {
        return 0;
    }
    
    uint32_t offset;
    const map_segment_t *segment = find_mapping_with_offset(addr, &offset);
    if (!segment) {
        return 0;
    }
    
    if (strchr(segment->perms, 'x') == NULL || strchr(segment->perms, 'r') == NULL) {
        return 0;
    }
    
    if (!is_memory_readable((const void*)(uintptr_t)addr, sizeof(uint32_t))) {
        return 0;
    }
    
    memcpy(value, (const void*)(uintptr_t)addr, sizeof(uint32_t));
    return 1;
}


/* 解析MIPS函数序言，提取栈帧大小与RA保存偏移
 * prefer_larger_frame: 如果为1，优先选择较大的栈帧；如果为0，优先选择最近的序言
 */
static int decode_mips_prologue(uint32_t addr, int addr_is_pc, int prefer_larger_frame, mips_frame_info_t *info)
{
    if (!addr || !info) {
        return 0;
    }
    
    uint32_t search_pc = addr;
    if (!addr_is_pc && search_pc >= 8) {
        search_pc -= 8; /* jal/jalr 延迟槽补偿，回到调用点附近 */
    }

    uint32_t aligned_pc = search_pc & ~0x3u;
    uint32_t scan_words = PROLOGUE_SCAN_BYTES / 4;
    uint32_t frame_size = 0;
    uint32_t prologue_addr = 0;
    
    uint32_t best_prologue_addr = 0;
    uint32_t best_frame_size = 0;
    uint32_t best_distance = 0xFFFFFFFF;
    
    if (prefer_larger_frame) {
        /* 策略：优先选择较大的栈帧（适用于函数内部有嵌套调用的情况） */
        uint32_t max_frame_size = 0;
        
        /* 第一遍：找到最大的栈帧 */
        for (uint32_t i = 0; i < scan_words; i++) {
            if (aligned_pc < i * 4) {
                break;
            }
            uint32_t check_addr = aligned_pc - i * 4;
            if (check_addr < MIN_VALID_ADDR) {
                break;
            }
            
            uint32_t instr;
            if (!read_exec_u32(check_addr, &instr)) {
                continue;
            }
            
            uint32_t opcode = (instr >> 26) & 0x3F;
            uint32_t rs = (instr >> 21) & 0x1F;
            uint32_t rt = (instr >> 16) & 0x1F;
            int16_t imm = (int16_t)(instr & 0xFFFF);
            
            if (opcode == 0x09 && rs == REG_SP && rt == REG_SP && imm < 0) {
                uint32_t candidate_frame_size = (uint32_t)(-imm);
                if (candidate_frame_size > 0 && candidate_frame_size <= MAX_FRAME_SIZE_GUARD) {
                    if (candidate_frame_size > max_frame_size) {
                        max_frame_size = candidate_frame_size;
                    }
                }
            }
        }
        
        /* 第二遍：在最大栈帧的候选中，选择距离最近的 */
        if (max_frame_size > 0) {
            for (uint32_t i = 0; i < scan_words; i++) {
                if (aligned_pc < i * 4) {
                    break;
                }
                uint32_t check_addr = aligned_pc - i * 4;
                if (check_addr < MIN_VALID_ADDR) {
                    break;
                }
                
                uint32_t instr;
                if (!read_exec_u32(check_addr, &instr)) {
                    continue;
                }
                
                uint32_t opcode = (instr >> 26) & 0x3F;
                uint32_t rs = (instr >> 21) & 0x1F;
                uint32_t rt = (instr >> 16) & 0x1F;
                int16_t imm = (int16_t)(instr & 0xFFFF);
                
                if (opcode == 0x09 && rs == REG_SP && rt == REG_SP && imm < 0) {
                    uint32_t candidate_frame_size = (uint32_t)(-imm);
                    if (candidate_frame_size == max_frame_size) {
                        uint32_t distance = aligned_pc - check_addr;
                        if (distance < best_distance) {
                            best_prologue_addr = check_addr;
                            best_frame_size = candidate_frame_size;
                            best_distance = distance;
                        }
                    }
                }
            }
        }
    } else {
        /* 策略：优先选择距离当前地址最近的序言（默认策略） */
        for (uint32_t i = 0; i < scan_words; i++) {
            if (aligned_pc < i * 4) {
                break;
            }
            uint32_t check_addr = aligned_pc - i * 4;
            if (check_addr < MIN_VALID_ADDR) {
                break;
            }
            
            uint32_t instr;
            if (!read_exec_u32(check_addr, &instr)) {
                continue;
            }
            
            uint32_t opcode = (instr >> 26) & 0x3F;
            uint32_t rs = (instr >> 21) & 0x1F;
            uint32_t rt = (instr >> 16) & 0x1F;
            int16_t imm = (int16_t)(instr & 0xFFFF);
            
            if (opcode == 0x09 && rs == REG_SP && rt == REG_SP && imm < 0) { /* addiu sp, sp, -imm */
                uint32_t candidate_frame_size = (uint32_t)(-imm);
                if (candidate_frame_size > 0 && candidate_frame_size <= MAX_FRAME_SIZE_GUARD) {
                    uint32_t distance = aligned_pc - check_addr;
                    /* 选择距离最近的序言 */
                    if (distance < best_distance) {
                        best_prologue_addr = check_addr;
                        best_frame_size = candidate_frame_size;
                        best_distance = distance;
                    }
                }
            }
        }
    }
    
    if (best_prologue_addr == 0 || best_frame_size == 0) {
        return 0;
    }
    
    prologue_addr = best_prologue_addr;
    frame_size = best_frame_size;
    
    int32_t ra_offset = -1;
    uint32_t forward_words = PROLOGUE_FORWARD_MAX / 4;
    /* 扩大查找范围，因为有些函数的RA保存可能在序言较后的位置 */
    if (forward_words < 0x100) {
        forward_words = 0x100;  /* 至少扫描0x400字节 */
    }
    
    for (uint32_t i = 0; i < forward_words; i++) {
        uint32_t check_addr = prologue_addr + i * 4;
        if (check_addr > MAX_VALID_ADDR) {
            break;
        }
        
        uint32_t instr;
        if (!read_exec_u32(check_addr, &instr)) {
            continue;
        }
        
        uint32_t opcode = (instr >> 26) & 0x3F;
        uint32_t base = (instr >> 21) & 0x1F;
        uint32_t rt = (instr >> 16) & 0x1F;
        int16_t imm = (int16_t)(instr & 0xFFFF);
        
        if (opcode == 0x2B && base == REG_SP && rt == REG_RA) { /* sw ra, offset(sp) */
            ra_offset = imm;
            break;
        }
    }
    
    if (ra_offset < 0 || (uint32_t)ra_offset >= frame_size) {
        /* 如果没找到明确的sw ra指令，使用默认位置（栈帧末尾） */
        ra_offset = (int32_t)(frame_size - sizeof(uint32_t));
    }
    
    info->frame_size = frame_size;
    info->ra_offset = ra_offset;
    info->prologue_addr = prologue_addr;
    return 1;
}

/* 根据当前栈帧计算上一层栈帧 */
static int unwind_next_frame(uint32_t current_sp, uint32_t current_addr, int addr_is_pc,
                             uint32_t *next_sp, uint32_t *next_ra,
                             uint32_t *saved_ra_addr)
{
    if (!next_sp || !next_ra) {
        return 0;
    }
    
    mips_frame_info_t info;
    int try_larger = 0;
    
    /* 首先尝试默认策略（优先最近的序言） */
    if (!decode_mips_prologue(current_addr, addr_is_pc, 0, &info)) {
        STACK_DEBUG_PRINT("DEBUG: Failed to decode prologue for address 0x%08x (is_pc=%d)\n", 
               current_addr, addr_is_pc);
        return 0;
    }
    
    if (info.frame_size == 0 || info.frame_size > MAX_FRAME_SIZE_GUARD) {
        STACK_DEBUG_PRINT("DEBUG: Invalid frame size %u for address 0x%08x\n", 
               info.frame_size, current_addr);
        return 0;
    }
    
    STACK_DEBUG_PRINT("DEBUG: Decoded prologue: frame_size=%u, ra_offset=%d, prologue_addr=0x%08x\n",
           info.frame_size, info.ra_offset, info.prologue_addr);
    
    uint32_t saved_addr = current_sp + (uint32_t)info.ra_offset;
    if (saved_addr < MIN_VALID_ADDR || saved_addr > MAX_VALID_ADDR) {
        try_larger = 1;
    } else if (is_memory_readable((const void*)(uintptr_t)saved_addr, sizeof(uint32_t))) {
        uint32_t saved_ra;
        memcpy(&saved_ra, (const void*)(uintptr_t)saved_addr, sizeof(uint32_t));
        
        /* 调试信息：显示从栈上读取的 RA 值 */
        STACK_DEBUG_PRINT("DEBUG: Frame at 0x%08x, reading RA from stack[sp+%d]=0x%08x, value=0x%08x\n", 
               current_addr, info.ra_offset, saved_addr, saved_ra);
        
        if (is_basic_code_address(saved_ra)) {
            /* 读取成功且有效，继续处理 */
        } else {
            STACK_DEBUG_PRINT("DEBUG: Saved RA 0x%08x is not a valid code address, trying larger frame\n", saved_ra);
            try_larger = 1;
        }
    } else {
        try_larger = 1;
    }
    
    /* 如果默认策略失败，尝试优先选择较大的栈帧 */
    if (try_larger) {
        if (!decode_mips_prologue(current_addr, addr_is_pc, 1, &info)) {
            return 0;
        }
        
        if (info.frame_size == 0 || info.frame_size > MAX_FRAME_SIZE_GUARD) {
            return 0;
        }
        
        STACK_DEBUG_PRINT("DEBUG: Retry with larger frame: frame_size=%u, ra_offset=%d, prologue_addr=0x%08x\n",
               info.frame_size, info.ra_offset, info.prologue_addr);
        
        saved_addr = current_sp + (uint32_t)info.ra_offset;
        STACK_DEBUG_PRINT("DEBUG: Retry reading RA from stack[sp+%d]=0x%08x (current_sp=0x%08x)\n",
               info.ra_offset, saved_addr, current_sp);
        
        if (saved_addr < MIN_VALID_ADDR || saved_addr > MAX_VALID_ADDR) {
            STACK_DEBUG_PRINT("DEBUG: Saved RA address 0x%08x out of range\n", saved_addr);
            return 0;
        }
        
        if (!is_memory_readable((const void*)(uintptr_t)saved_addr, sizeof(uint32_t))) {
            STACK_DEBUG_PRINT("DEBUG: Saved RA address 0x%08x is not readable\n", saved_addr);
            return 0;
        }
        
        uint32_t saved_ra_retry;
        memcpy(&saved_ra_retry, (const void*)(uintptr_t)saved_addr, sizeof(uint32_t));
        STACK_DEBUG_PRINT("DEBUG: Retry read RA value=0x%08x\n", saved_ra_retry);
        
        if (!is_basic_code_address(saved_ra_retry)) {
            STACK_DEBUG_PRINT("DEBUG: Retry saved RA 0x%08x is not a valid code address\n", saved_ra_retry);
            return 0;
        }
        
        /* 使用回退策略读取到的值 */
        uint32_t saved_ra;
        saved_ra = saved_ra_retry;
        
        uint32_t new_sp = current_sp + info.frame_size;
        if (new_sp <= current_sp || new_sp - current_sp > MAX_FRAME_SIZE_GUARD) {
            return 0;
        }
        
        *next_sp = new_sp;
        *next_ra = saved_ra;
        if (saved_ra_addr) {
            *saved_ra_addr = saved_addr;
        }
        
        return 1;
    }
    
    /* 默认策略成功，继续处理 */
    uint32_t saved_ra;
    memcpy(&saved_ra, (const void*)(uintptr_t)saved_addr, sizeof(uint32_t));
    
    if (!is_basic_code_address(saved_ra)) {
        STACK_DEBUG_PRINT("DEBUG: Saved RA 0x%08x is not a valid code address\n", saved_ra);
        return 0;
    }
    
    uint32_t new_sp = current_sp + info.frame_size;
    if (new_sp <= current_sp || new_sp - current_sp > MAX_FRAME_SIZE_GUARD) {
        return 0;
    }
    
    *next_sp = new_sp;
    *next_ra = saved_ra;
    if (saved_ra_addr) {
        *saved_ra_addr = saved_addr;
    }
    
    return 1;
}

static void cleanup_stack_resources(void)
{
    if (g_segments) {
        free(g_segments);
        g_segments = NULL;
    }
    g_segment_count = 0;
}

/* 打印单个地址信息 */
static void print_address_info(uint32_t addr, int index, int stack_no)
{
    uint32_t offset;
    const map_segment_t *segment = find_mapping_with_offset(addr, &offset);
    
    if (segment != NULL) {
        printf("[%02d](%d)  0x%08x(0x%08x)    %s\n", 
               index, stack_no, addr, offset, segment->path);
        add_printed_addr(addr);
    }
}

//Print out stack
void show_app_stack(uint32_t sp_addr)
{
    uint32_t *buffer = NULL;
    uint32_t current_pc = 0, current_sp = 0, current_ra = 0;
    int buffer_size = STACK_SEARCH_LIMIT;
    pid_t current_pid = (g_stack_override_pid != -1) ? g_stack_override_pid : getpid();
    pid_t current_tid = (g_stack_override_tid != -1) ? g_stack_override_tid : get_current_tid();
    
    /* 清空已打印地址列表 */
    clear_printed_addrs();

    /* 步骤1: 获取寄存器值 */
    if (!sp_addr) {
        get_mips_registers(&current_pc, &current_sp, &current_ra);
        buffer = (uint32_t*)current_sp;
        sp_addr = current_sp;
    } else {
        buffer = (uint32_t*)sp_addr;
        /* 如果提供了sp_addr，也尝试获取当前寄存器（可能不准确） */
        get_mips_registers(&current_pc, &current_sp, &current_ra);
    }

    /* 步骤2: 检查栈指针有效性 */
    if (sp_addr == 0 || sp_addr < MIN_VALID_ADDR || sp_addr > MAX_VALID_ADDR) {
        printf("Error: Invalid stack pointer 0x%08x\n", sp_addr);
        return;
    }
    
    /* 检查栈内存是否可读 */
    if (!is_memory_readable(buffer, sizeof(uint32_t) * buffer_size)) {
        printf("Warning: Stack memory may not be readable at 0x%08x\n", sp_addr);
        printf("Attempting limited search...\n");
        buffer_size = 64; /* 减少搜索范围 */
    }

    /* 步骤3: 解析maps文件 */
    if (parse_maps_file(current_pid) <= 0) {
        printf("Error: No executable segments found or failed to parse maps file\n");
        cleanup_stack_resources();
        return;
    }

    printf("\n=== Stack Backtrace (PID: %d, TID: %d, SP: 0x%08x) ===\n", current_pid, current_tid, sp_addr);
    printf("=== Searching %d words from stack pointer ===\n", buffer_size);
    
    /* 如果是远程线程（子任务），RA可能不准确，不打印RA */
    int is_remote_thread = (g_stack_override_tid != -1 && g_stack_override_tid != get_current_tid());
    if (!is_remote_thread && current_ra != 0 && is_valid_code_address(current_ra)) {
        uint32_t offset;
        const map_segment_t *segment = find_mapping_with_offset(current_ra, &offset);
        if (segment) {
            printf("RA: 0x%08x(0x%08x)    %s\n", current_ra, offset, segment->path);
        }
        add_printed_addr(current_ra);
    }
    printf("\n");

    int valid_idx = 0;

    /* 步骤5: 遍历栈内容，查找可能的返回地址 */
    for (int i = 0; i < buffer_size; i++) {
        uint32_t addr;
        
        /* 安全读取栈内容 */
        if (!is_memory_readable(&buffer[i], sizeof(uint32_t))) {
            /* 如果无法读取，停止搜索 */
            printf("\nWarning: Cannot read stack at offset %d, stopping search\n", i);
            break;
        }
        
        addr = buffer[i];
        
        /* 使用改进的地址有效性检查 */
        if (is_valid_code_address(addr)) {
            print_address_info(addr, valid_idx++, i);
            
            /* 限制输出数量，避免过多误报 */
            if (valid_idx >= MAX_BACKTRACE_DEPTH) {
                printf("\nWarning: Reached maximum backtrace depth (%d)\n", MAX_BACKTRACE_DEPTH);
                break;
            }
        }
    }

    cleanup_stack_resources();
    clear_printed_addrs();

    printf("\n=== End of stack backtrace (found %d valid addresses) ===\n", valid_idx);
}

//Print precise backtrace based on function prologue decoding
void show_app_backtrace(uint32_t sp_addr)
{
    uint32_t current_pc = 0, current_sp = 0, current_ra = 0;
    pid_t target_pid = getpid();
    pid_t target_tid = get_current_tid();
    uint32_t initial_sp = sp_addr;
    uint32_t start_ra_override = 0;
    int start_ra_is_pc = 0;
    
    clear_printed_addrs();
    
    if (g_bt_override_active) {
        target_pid = g_bt_override_pid;
        if (g_bt_override_tid != -1) {
            target_tid = g_bt_override_tid;
        }
        start_ra_override = g_bt_override_ra;
        start_ra_is_pc = g_bt_override_is_pc;
    }

    if (!sp_addr || !g_bt_override_active) {
        get_mips_registers(&current_pc, &current_sp, &current_ra);
        if (!sp_addr) {
            sp_addr = current_sp;
        }
    }
    
    if (sp_addr == 0 || sp_addr < MIN_VALID_ADDR || sp_addr > MAX_VALID_ADDR) {
        printf("Error: Invalid stack pointer 0x%08x\n", sp_addr);
        clear_backtrace_override();
        return;
    }
    
    if (!is_memory_readable((const void*)(uintptr_t)sp_addr, sizeof(uint32_t))) {
        printf("Error: stack pointer 0x%08x is not readable\n", sp_addr);
        clear_backtrace_override();
        return;
    }
    
    if (parse_maps_file(target_pid) <= 0) {
        printf("Error: failed to parse executable segments, cannot build backtrace\n");
        cleanup_stack_resources();
        clear_backtrace_override();
        return;
    }
    
    uint32_t start_ra = start_ra_override ? start_ra_override : current_ra;
    uint32_t start_pc = 0;
    
    /* 确定PC和RA的值 */
    if (start_ra_is_pc) {
        /* start_ra实际上是PC（EPC寄存器，异常发生时的指令地址） */
        start_pc = start_ra;
        /* 需要从栈帧读取RA，这里先设为0，让unwind_next_frame来处理 */
        start_ra = 0;
    } else {
        /* start_ra是RA，尝试获取PC */
        if (!g_bt_override_active) {
            /* 没有override，使用当前获取的PC */
            start_pc = current_pc;
        }
    }
    
    /* 验证起始地址 */
    if (start_pc == 0 && (start_ra == 0 || !is_basic_code_address(start_ra))) {
        printf("Error: start address invalid (PC=0x%08x, RA=0x%08x), stop backtrace\n", start_pc, start_ra);
        cleanup_stack_resources();
        clear_printed_addrs();
        clear_backtrace_override();
        return;
    }
    
    initial_sp = sp_addr;
    
    printf("\n=== Precise Backtrace (PID: %d, TID: %d, SP: 0x%08x) ===\n",
           target_pid, target_tid, sp_addr);
    if (start_ra_is_pc) {
        STACK_DEBUG_PRINT("DEBUG: Starting from EPC=0x%08x (exception PC), will read RA from stack\n", start_pc);
    } else {
        STACK_DEBUG_PRINT("DEBUG: Starting from PC=0x%08x, RA=0x%08x\n", start_pc, start_ra);
    }
    
    int frame_idx = 0;
    
    /* 如果PC有效，先显示PC（异常发生的实际位置，EPC寄存器） */
    if (start_pc != 0 && is_basic_code_address(start_pc)) {
        print_address_info(start_pc, frame_idx++, 0);
    }
    
    /* 如果RA有效且与PC不同，显示RA（返回地址） */
    if (start_ra != 0 && is_basic_code_address(start_ra) && start_ra != start_pc) {
        print_address_info(start_ra, frame_idx++, 0);
    }
    
    /* 确定回溯的起始地址 - 恢复原来的简单逻辑，不要提前读取RA */
    uint32_t walker_sp = sp_addr;
    uint32_t walker_addr;
    int walker_is_pc;
    
    if (start_ra != 0 && is_basic_code_address(start_ra)) {
        /* 如果有有效的RA，从RA开始回溯 */
        walker_addr = start_ra;
        walker_is_pc = 0;
    } else if (start_pc != 0 && is_basic_code_address(start_pc)) {
        /* 如果没有RA，从PC开始回溯（需要从栈帧读取RA） */
        walker_addr = start_pc;
        walker_is_pc = 1;
    } else {
        printf("Error: no valid address to start backtrace\n");
        cleanup_stack_resources();
        clear_printed_addrs();
        clear_backtrace_override();
        return;
    }
    
    while (frame_idx < MAX_BACKTRACE_DEPTH) {
        uint32_t next_sp = 0, next_ra = 0, saved_addr = 0;
        if (!unwind_next_frame(walker_sp, walker_addr, walker_is_pc,
                               &next_sp, &next_ra, &saved_addr)) {
            printf("Stop unwind at frame %d (sp=0x%08x, ra=0x%08x)\n",
                   frame_idx, walker_sp, walker_addr);
            break;
        }
        
        /* 检测重复地址，避免无限循环 */
        if (next_ra == walker_addr) {
            printf("Stop unwind at frame %d: duplicate RA address 0x%08x (possible loop or corrupted stack)\n",
                   frame_idx, next_ra);
            break;
        }
        
        /* 检测栈指针是否合理变化 */
        if (next_sp == walker_sp || next_sp < walker_sp) {
            printf("Stop unwind at frame %d: invalid SP change (0x%08x -> 0x%08x)\n",
                   frame_idx, walker_sp, next_sp);
            break;
        }
        
        int stack_no = 0;
        if (saved_addr >= initial_sp) {
            stack_no = (saved_addr - initial_sp) / sizeof(uint32_t);
        }
        
        print_address_info(next_ra, frame_idx++, stack_no);
        
        walker_sp = next_sp;
        walker_addr = next_ra;
        walker_is_pc = 0;
    }
    
    cleanup_stack_resources();
    clear_printed_addrs();
    clear_backtrace_override();
    
    printf("=== End of precise backtrace (frames: %d) ===\n", frame_idx);
}

void show_app_backtrace_from_registers(uint32_t sp_addr, uint32_t start_addr, int start_is_pc)
{
    if (start_addr == 0) {
        show_app_backtrace(sp_addr);
        return;
    }

    set_backtrace_override(getpid(), get_current_tid(), start_addr, start_is_pc ? 1 : 0);
    show_app_backtrace(sp_addr);
}
static const char help_app_stack[] =
            "show app stack\n\t\t"
            "appstack -t <tid>: show stack message of one thread\n\t\t"
            "appstack -b -t <tid>: show precise backtrace of one thread\n\t\t"
            "appstack -a -t <pid>: dump all threads' stacks of process\n\t\t"
            "appstack -a -b -t <pid>: dump all threads' precise backtraces\n\t\t";

static int get_sp_ip_by_pid(int pid, uint32_t *sp_out, uint32_t *ip_out)
{
    char path[256];
    FILE *fp;
    unsigned long args[6], sp, ip;
    unsigned int syscall_number;
    char line[256];

    snprintf(path, sizeof(path), "/proc/%d/syscall", pid);

    fp = fopen(path, "r");
    if (fp == NULL) {
        printf("open syscall:%s fail!\n", path);
        return 0;
    }

    if (fgets(line, sizeof(line), fp) == NULL) {
        fclose(fp);
        return 0;
    }
    fclose(fp);

    // 格式: 系统调用号 参数1 参数2 ... 参数6 SP指针 IP指令指针
    int count = sscanf(line, "%u %lx %lx %lx %lx %lx %lx %lx %lx",
                      &syscall_number, &args[0], &args[1], &args[2],
                      &args[3], &args[4], &args[5], &sp, &ip);

    if (count >= 9) {
        if (sp_out) {
            *sp_out = (uint32_t)sp;
        }
        if (ip_out) {
            *ip_out = (uint32_t)ip;
        }
        return 1;
    }

    if (count >= 8 && sp_out) {
        *sp_out = (uint32_t)sp;
    }
    return 0;
}

static uint32_t get_sp_by_pid(int pid)
{
    uint32_t sp = 0;
    if (get_sp_ip_by_pid(pid, &sp, NULL)) {
        return sp;
    }
    return 0;
}

static void run_stack_dump_for_thread(pid_t process_pid, pid_t tid)
{
    uint32_t sp_addr = get_sp_by_pid(tid);
    if (!sp_addr) {
        printf("Thread %d: SP address is 0!\n", tid);
        return;
    }

    set_stack_print_context(process_pid, tid);
    show_app_stack(sp_addr);
    clear_stack_print_context();
}

static void run_precise_backtrace_for_thread(pid_t process_pid, pid_t tid)
{
    uint32_t sp_addr = 0, ra_addr = 0, pc_addr = 0;
    int ctx_via_signal = capture_thread_context(tid, &sp_addr, &ra_addr, &pc_addr);

    if ((!ctx_via_signal || !sp_addr)) {
        uint32_t fallback_pc = 0;
        if (!get_sp_ip_by_pid(tid, &sp_addr, &fallback_pc)) {
            printf("Thread %d: failed to read /proc/%d/syscall\n", tid, tid);
            return;
        }
        if (!ctx_via_signal) {
            pc_addr = fallback_pc;
        } else if (!pc_addr) {
            pc_addr = fallback_pc;
        }
    }

    if (!sp_addr) {
        printf("Thread %d: SP address is 0!\n", tid);
        return;
    }

    uint32_t start_addr = 0;
    int start_is_pc = 0;
    
    /* 优先使用 PC 作为起始地址，因为：
     * 1. PC 是当前执行位置，更准确
     * 2. RA 寄存器可能已被当前函数内部调用覆盖
     * 3. 真正的调用者地址应该从栈帧中读取
     */
    if (pc_addr) {
        start_addr = pc_addr;
        start_is_pc = 1;
    } else if (ra_addr) {
        /* 如果没有 PC，才使用 RA（可能是信号处理时的 RA） */
        start_addr = ra_addr;
        start_is_pc = 0;
    }

    if (!start_addr) {
        printf("Thread %d: missing RA/PC, fallback to stack scan\n", tid);
        run_stack_dump_for_thread(process_pid, tid);
        return;
    }

    set_backtrace_override(process_pid, tid, start_addr, start_is_pc);
    show_app_backtrace(sp_addr);
}

static int cmp_int_asc(const void *a, const void *b)
{
    int ia = *(const int*)a;
    int ib = *(const int*)b;
    if (ia < ib) return -1;
    if (ia > ib) return 1;
    return 0;
}

static void dump_all_threads(pid_t process_pid, int precise)
{
    char task_path[64];
    snprintf(task_path, sizeof(task_path), "/proc/%d/task", process_pid);

    DIR *dir = opendir(task_path);
    if (!dir) {
        printf("Failed to open %s, fallback to pid %d itself\n", task_path, process_pid);
        if (precise) {
            run_precise_backtrace_for_thread(process_pid, process_pid);
        } else {
            run_stack_dump_for_thread(process_pid, process_pid);
        }
        return;
    }

    int *tids = NULL;
    size_t count = 0;
    size_t capacity = 0;
    struct dirent *ent;

    while ((ent = readdir(dir)) != NULL) {
        if (!isdigit((unsigned char)ent->d_name[0]))
            continue;
        int tid = atoi(ent->d_name);
        if (tid <= 0)
            continue;
        if (count == capacity) {
            size_t new_cap = capacity ? capacity * 2 : 16;
            int *tmp = realloc(tids, new_cap * sizeof(int));
            if (!tmp) {
                free(tids);
                closedir(dir);
                printf("Out of memory while listing threads\n");
                return;
            }
            tids = tmp;
            capacity = new_cap;
        }
        tids[count++] = tid;
    }
    closedir(dir);

    if (count == 0) {
        free(tids);
        printf("No threads found under %s, fallback to pid %d itself\n", task_path, process_pid);
        if (precise) {
            run_precise_backtrace_for_thread(process_pid, process_pid);
        } else {
            run_stack_dump_for_thread(process_pid, process_pid);
        }
        return;
    }

    qsort(tids, count, sizeof(int), cmp_int_asc);

    for (size_t i = 0; i < count; i++) {
        if (precise) {
            run_precise_backtrace_for_thread(process_pid, tids[i]);
        } else {
            run_stack_dump_for_thread(process_pid, tids[i]);
        }
    }

    free(tids);
}

static int cmd_show_stack(int argc, char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
    int id = 0;
    int precise = 0;
    int dump_all = 0;

    if (argc < 2) {
        printf(help_app_stack);
        return -1;
    }

    while ((opt = getopt(argc , argv , "abt:")) != EOF) {
        switch (opt) {
            case 'a':
                dump_all = 1;
                break;
            case 'b':
                precise = 1;
                break;
            case 't': {
                id = atoi(optarg);
                break;
            }
            default:
                break;
        }
    }

    if (dump_all) {
        if (id == 0) {
            id = getpid();
        }
        dump_all_threads(id, precise);
        return 0;
    }

    if (id == 0) {
        printf("Error: please specify -t <tid>\n");
        printf(help_app_stack);
        return -1;
    }

    if (precise) {
        run_precise_backtrace_for_thread(getpid(), id);
    } else {
        run_stack_dump_for_thread(getpid(), id);
    }

    return 0;
}

CONSOLE_CMD(appstack, NULL, cmd_show_stack, CONSOLE_CMD_MODE_SELF, help_app_stack)


static void print_backtrace(void *context)
{
	uint32_t ctx_sp = 0;
	uint32_t ctx_pc = 0;

	if (context) {
		ucontext_t *uc = (ucontext_t *)context;
#if defined(__mips__)
  #if defined(REG_SP)
		ctx_sp = (uint32_t)uc->uc_mcontext.gregs[REG_SP];
  #else
		ctx_sp = (uint32_t)uc->uc_mcontext.gregs[29];
  #endif
  #if defined(REG_EPC)
		ctx_pc = (uint32_t)uc->uc_mcontext.gregs[REG_EPC];
  #else
		ctx_pc = (uint32_t)uc->uc_mcontext.pc;
  #endif
#endif /* __mips__ */
	}

	uint32_t ctx_ra = 0;
#if defined(__mips__)
  #if defined(REG_RA)
	if (context) {
		ctx_ra = (uint32_t)((ucontext_t *)context)->uc_mcontext.gregs[REG_RA];
	}
  #else
	if (context) {
		ctx_ra = (uint32_t)((ucontext_t *)context)->uc_mcontext.gregs[31];
	}
  #endif
#endif

	if (ctx_sp && ctx_ra) {
		show_app_backtrace_from_registers(ctx_sp, ctx_ra, 0);
	} else if (ctx_sp && ctx_pc) {
		show_app_backtrace_from_registers(ctx_sp, ctx_pc, 1);
	} else {
		show_app_backtrace(0);
	}
}

//#define CORE_DUMP
static void signal_exit(int sig, siginfo_t *info, void *context)
{
	printf("%s(), sig: %d, error: %s\n", __FUNCTION__, sig, strerror(errno));

	actions_watchdog_stop();

	if (SIGSEGV == sig || SIGBUS == sig || SIGFPE == sig) {
    #if 0
		print_backtrace(context);
		show_app_stack(0);
    #endif
	}

	//exit(): exit app after the resource is released!!
	//_exit(): exit at once
#ifdef CORE_DUMP
    abort();
#else
    exit(sig);
#endif
}

static void signal_normal(int sig)
{
	printf("%s(), sig: %d, error: %s\n", __FUNCTION__, sig, strerror(errno));

	//reset the SIGPIPE, so that it can be catched again
	signal(sig, signal_normal); 
}

__attribute__((constructor))
static void signal_init(void)
{
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = signal_exit;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_SIGINFO;

	sigaction(SIGTERM, &sa, NULL); //kill signal
	sigaction(SIGINT, &sa, NULL);  //Ctrl+C signal
	sigaction(SIGSEGV, &sa, NULL); //segmentation fault, invalid memory
	sigaction(SIGBUS, &sa, NULL);  //bus error, memory addr is not aligned.
	sigaction(SIGFPE, &sa, NULL);  //Float Point Exception error
    signal(SIGPIPE, signal_normal);  //SIGPIPE is a disconnect message(TCP), do not need exit app.
}
