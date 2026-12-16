/*
 * DE pattern test driven by usb_load.ini / fpga_ptnlist.ini (same semantics as
 * PC-side de_fpga_test). Pattern binaries live on removable storage under a
 * path such as /media/<disk>/pattern/... — use full paths on device.
 *
 * Register / DDR access uses local MMIO / cached CPU view (no USB bridge).
 */

#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <stddef.h>

#include <kernel/io.h>
#include <kernel/lib/console.h>
#include <cpu_func.h>

#define DE_MAX_REG_NUM          300
#define DE_MAX_BUFFERS          20
#define DE_INI_LINE_MAX         512
#define DE_LIST_MAX_LINES       128

static int de_strcasecmp(const char *a, const char *b)
{
    int ca, cb;

    if (!a && !b)
        return 0;
    if (!a)
        return -1;
    if (!b)
        return 1;
    for (; *a && *b; a++, b++) {
        ca = tolower((unsigned char)*a);
        cb = tolower((unsigned char)*b);
        if (ca != cb)
            return ca - cb;
    }
    ca = tolower((unsigned char)*a);
    cb = tolower((unsigned char)*b);
    return ca - cb;
}

static int de_strncasecmp(const char *a, const char *b, size_t n)
{
    int ca, cb;

    if (!n)
        return 0;
    for (; n > 0 && *a && *b; a++, b++, n--) {
        ca = tolower((unsigned char)*a);
        cb = tolower((unsigned char)*b);
        if (ca != cb)
            return ca - cb;
    }
    if (n == 0)
        return 0;
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/* Mirrors de_fpga_test_/src/fpga_test_process.cpp */
#define REG_LINE_MEET           0xB880820cU
#define REG_INT_EN              0xB8808210U
#define REG_INT_STATUS          0xB8808214U
#define REG_CRC_STATUS          0xB88082acU
#define REG_CRC_DATA0           0xB880829cU
#define REG_CRC_DATA1           0xB88082a0U
#define REG_DVPO_PLAY           0xB8808200U
#define REG_SYS_RESET           0xB8800080U
#define REG_SYS_CLK             0xB8800094U
#define REG_DE_CNT              0xB8808218U
#define REG_LUT_UPDATE          0xB8808024U
#define REG_LUT_A               0xB8808028U
#define REG_LUT_B               0xB880802CU
#define REG_INT_FRAME_END       0x00000100U

/* single: optional globals for de_usb_test single <ini> [<8024> <8028> <802c> hex] */
uint32_t g_de_lut_reg8024 = 0;
uint32_t g_de_lut_reg8028 = 0;
uint32_t g_de_lut_reg802c = 0;
#define REG_INT_DONE            0x00000001U

enum de_fpga_err {
    DE_FPGA_SUCCESS = 0,
    DE_WRITE_BUFFER_ERR = (1 << 1),
    DE_NO_INTERRUPT = (1 << 2),
    DE_CMP_BUFFER_ERR = (1 << 3),
    DE_REG_CHECK_ERR = (1 << 4),
    DE_WRITE_REG_ERR = (1 << 5),
    DE_INI_MISSING = (1 << 6),
    DE_LIST_MISSING = (1 << 7),
    DE_REG_BUSY = (1 << 8),
    DE_BUFFER_OVERFLOW = (1 << 9),
    DE_CRC_ERR = (1 << 10),
};

struct de_fpga_buffer {
    char path[DE_INI_LINE_MAX];
    int size;
    int is_inputfile;
    int valid;
    uint32_t buffer_addr;
};

struct de_reg_cfg {
    int reg_num;
    uint32_t reg_value[DE_MAX_REG_NUM];
    uint32_t addr[DE_MAX_REG_NUM];
};

struct de_crc_cfg {
    uint32_t reg_value0;
    uint32_t addr0;
    uint32_t reg_value1;
    uint32_t addr1;
};

static void de_trim(char *s)
{
    char *p = s;

    while (*p && isspace((unsigned char)*p))
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);

    p = s + strlen(s);
    while (p > s && isspace((unsigned char)p[-1]))
        *--p = '\0';
}

static int de_section_name(const char *line, char *out, size_t outsz)
{
    const char *start = strchr(line, '[');
    const char *end;

    if (!start)
        return -1;
    end = strchr(start + 1, ']');
    if (!end || (size_t)(end - start - 1) >= outsz)
        return -1;
    memcpy(out, start + 1, (size_t)(end - start - 1));
    out[end - start - 1] = '\0';
    return 0;
}

static const char *de_path_basename(const char *path)
{
    const char *s = strrchr(path, '/');
    const char *b = strrchr(path, '\\');
    const char *r = path;

    if (s && (!b || s > b))
        r = s + 1;
    else if (b)
        r = b + 1;
    return r;
}

static void de_dirname(const char *filepath, char *dir, size_t dirsz)
{
    const char *sep = strrchr(filepath, '/');

#ifdef _WIN32
    const char *sep2 = strrchr(filepath, '\\');
    if (sep2 && (!sep || sep2 > sep))
        sep = sep2;
#endif
    if (!sep || sep == filepath) {
        snprintf(dir, dirsz, ".");
        return;
    }
    if ((size_t)(sep - filepath) >= dirsz)
        snprintf(dir, dirsz, ".");
    else {
        memcpy(dir, filepath, (size_t)(sep - filepath));
        dir[sep - filepath] = '\0';
    }
}

static uint32_t de_read_reg(uint32_t phys_addr)
{
    void *p = MIPS_UNCACHED_ADDR((void *)(uintptr_t)phys_addr);

    return REG32_READ(p);
}

/* Same order as de_fpga_test usbrw.h: WriteReg(reg_value, addr) */
static void de_write_reg(uint32_t reg_value, uint32_t addr)
{
    void *p = MIPS_UNCACHED_ADDR((void *)(uintptr_t)addr);

    REG32_WRITE(p, reg_value);
}

static uint32_t de_read_dram_u32(uint32_t dram_phys)
{
    void *p = MIPS_UNCACHED_ADDR((void *)(uintptr_t)dram_phys);

    return REG32_READ(p);
}

/*
 * For cross-check with pattern/yuv444_yuv422/usb_load.ini: snapshot after ini regs
 * written and DVPO off. (8004 boards often keep bit30 on 8004; 902x/942x are DRAM
 * phys fills in ini — may differ from golden but should be non-zero.)
 */
static void de_debug_dump_key_regs(const char *phase)
{
    static const uint32_t addrs[] = {
        0xB8808000U, 0xB8808004U, 0xB8808008U,
        0xB8808040U, 0xB8808044U, 0xB8808048U, 0xB880804CU,
        0xB8808204U, 0xB8808208U, REG_LINE_MEET, REG_INT_EN,
        REG_DE_CNT, 0xB8808230U, 0xB8808234U,
        REG_CRC_DATA0, REG_CRC_DATA1,
        0xB8809020U, 0xB8809024U, 0xB8809028U, 0xB880902CU,
        0xB8809420U, 0xB8809424U, 0xB8809428U, 0xB880942CU,
        REG_DVPO_PLAY,
    };
    size_t k;

    printf("de_usb_test: reg snapshot [%s]\n", phase);
    for (k = 0; k < sizeof(addrs) / sizeof(addrs[0]); k++) {
        uint32_t a = addrs[k];
        uint32_t v = de_read_reg(a);

        printf("  0x%08" PRIx32 " = 0x%08" PRIx32 "\n", a, v);
    }
}

static bool de_resolve_existing_bin_path(const char *usb_ini_path,
                                         const char *path_in_ini,
                                         char *used_path,
                                         size_t used_path_sz)
{
    char alt[DE_INI_LINE_MAX] = { 0 };
    FILE *fp;
    char dir[DE_INI_LINE_MAX];

    fp = fopen(path_in_ini, "rb");
    if (fp) {
        fclose(fp);
        snprintf(used_path, used_path_sz, "%s", path_in_ini);
        return true;
    }

    de_dirname(usb_ini_path, dir, sizeof(dir));
    snprintf(alt, sizeof(alt), "%s/%s", dir, de_path_basename(path_in_ini));
    fp = fopen(alt, "rb");
    if (fp) {
        fclose(fp);
        snprintf(used_path, used_path_sz, "%s", alt);
        return true;
    }
    return false;
}

static uint32_t de_fnv1a32_buf(const uint8_t *buf, size_t len)
{
    size_t i;
    uint32_t h = 2166136261U;

    for (i = 0; i < len; i++) {
        h ^= (uint32_t)buf[i];
        h *= 16777619U;
    }
    return h;
}

static bool de_hash_file_fnv1a32(const char *path, int expect_size, uint32_t *out)
{
    FILE *fp;
    uint8_t tmp[1024];
    size_t rd;
    int total = 0;
    uint32_t h = 2166136261U;
    size_t i;

    fp = fopen(path, "rb");
    if (!fp)
        return false;
    while ((rd = fread(tmp, 1, sizeof(tmp), fp)) > 0U) {
        total += (int)rd;
        for (i = 0; i < rd; i++) {
            h ^= (uint32_t)tmp[i];
            h *= 16777619U;
        }
    }
    fclose(fp);
    if (total != expect_size)
        return false;
    *out = h;
    return true;
}

static bool de_is_runtime_reg(uint32_t addr)
{
    return addr == REG_INT_STATUS || addr == REG_DE_CNT ||
        addr == REG_CRC_STATUS || addr == REG_CRC_DATA0 ||
        addr == REG_CRC_DATA1;
}

static bool de_is_skip_check_reg(uint32_t addr)
{
    /* same spirit as fpga_test_process.cpp skipAddrs */
    return addr == 0xB8808024U || addr == 0xB880802CU ||
        addr == 0xB8808090U || addr == 0xB8808094U ||
        addr == 0xB8808098U || addr == 0xB880809CU ||
        addr == 0xB8808000U;
}

static void de_diag_reg_mismatch(const struct de_reg_cfg *reg_cfg)
{
    int i;
    int mismatch = 0;

    printf("de_usb_test diag: reg check against parsed ini values\n");
    for (i = 0; i < reg_cfg->reg_num; i++) {
        uint32_t addr = reg_cfg->addr[i];
        uint32_t exp = reg_cfg->reg_value[i];
        uint32_t act;

        if (addr == 0U || de_is_runtime_reg(addr) || de_is_skip_check_reg(addr))
            continue;
        act = de_read_reg(addr);
        if (act != exp) {
            mismatch++;
            printf("  REG mismatch addr=0x%08" PRIx32
                   " exp=0x%08" PRIx32 " act=0x%08" PRIx32 "\n",
                   addr, exp, act);
            if (mismatch >= 32) {
                printf("  ... too many mismatches, stop at 32\n");
                break;
            }
        }
    }
    if (mismatch == 0)
        printf("  no static-reg mismatch found\n");
}

static bool de_verify_reg_writeback(const struct de_reg_cfg *reg_cfg,
                                    const char *tag)
{
    int i;
    int mismatch = 0;

    printf("de_usb_test verify: %s\n", tag);
    for (i = 0; i < reg_cfg->reg_num; i++) {
        uint32_t addr = reg_cfg->addr[i];
        uint32_t exp = reg_cfg->reg_value[i];
        uint32_t act;

        if (addr == 0U)
            continue;
        act = de_read_reg(addr);
        if (act != exp) {
            mismatch++;
            printf("  writeback mismatch addr=0x%08" PRIx32
                   " exp=0x%08" PRIx32 " act=0x%08" PRIx32 "\n",
                   addr, exp, act);
            if (mismatch >= 64) {
                printf("  ... too many mismatches, stop at 64\n");
                break;
            }
        }
    }
    if (mismatch == 0) {
        printf("  all compared regs match parsed ini values\n");
        return true;
    }
    return false;
}

static void de_diag_input_bin_hash(const char *usb_load_path,
                                   const struct de_fpga_buffer *bufs,
                                   void *const *bin_heap, int buffer_num)
{
    int i;

    printf("de_usb_test diag: input bin hash check (file vs loaded heap)\n");
    for (i = 0; i < buffer_num; i++) {
        char used_path[DE_INI_LINE_MAX] = { 0 };
        uint32_t heap_h;
        uint32_t file_h;

        if (!bufs[i].valid || !bufs[i].is_inputfile || !bin_heap[i])
            continue;

        heap_h = de_fnv1a32_buf((const uint8_t *)bin_heap[i], (size_t)bufs[i].size);

        if (!de_resolve_existing_bin_path(usb_load_path, bufs[i].path,
                                          used_path, sizeof(used_path))) {
            printf("  File%d cannot resolve path=%s\n", i, bufs[i].path);
            continue;
        }
        if (!de_hash_file_fnv1a32(used_path, bufs[i].size, &file_h)) {
            printf("  File%d hash file fail path=%s size=%d\n",
                   i, used_path, bufs[i].size);
            continue;
        }
        printf("  File%d heap_h=0x%08" PRIx32 " file_h=0x%08" PRIx32 " %s (%s)\n",
               i, heap_h, file_h, (heap_h == file_h) ? "OK" : "MISMATCH",
               used_path);
    }
}

static void de_diag_crc_fail(const char *usb_load_path,
                             const struct de_reg_cfg *reg_cfg,
                             const struct de_crc_cfg *crc_cfg,
                             const struct de_fpga_buffer *bufs,
                             void *const *bin_heap, int buffer_num)
{
    uint32_t act0 = de_read_reg(crc_cfg->addr0);
    uint32_t act1 = de_read_reg(crc_cfg->addr1);

    printf("de_usb_test diag: CRC expected/actual\n");
    printf("  CRC0 addr=0x%08" PRIx32 " exp=0x%08" PRIx32 " act=0x%08" PRIx32
           " xor=0x%08" PRIx32 "\n",
           crc_cfg->addr0, crc_cfg->reg_value0, act0, act0 ^ crc_cfg->reg_value0);
    printf("  CRC1 addr=0x%08" PRIx32 " exp=0x%08" PRIx32 " act=0x%08" PRIx32
           " xor=0x%08" PRIx32 "\n",
           crc_cfg->addr1, crc_cfg->reg_value1, act1, act1 ^ crc_cfg->reg_value1);

    de_diag_reg_mismatch(reg_cfg);
    de_diag_input_bin_hash(usb_load_path, bufs, bin_heap, buffer_num);
}

static void de_read_mem(uint8_t *dst, uint32_t phys_addr, uint32_t size)
{
    uint32_t off;

    for (off = 0; off < size; off++) {
        uint8_t *p = MIPS_CACHED_ADDR((void *)(uintptr_t)(phys_addr + off));

        dst[off] = *p;
    }
}

static void de_write_mem(const uint8_t *src, uint32_t phys_addr, uint32_t size)
{
    uint32_t off;

    for (off = 0; off < size; off++) {
        uint8_t *p = MIPS_CACHED_ADDR((void *)(uintptr_t)(phys_addr + off));

        *p = src[off];
    }
}

static void de_reset(void)
{
    uint32_t reg_value;

    //de_write_reg(0x00U, REG_DVPO_PLAY);
    reg_value = de_read_reg(REG_SYS_RESET);//0xB8800080U
    reg_value |= (1U << 2);
    de_write_reg(reg_value, REG_SYS_RESET);
    usleep(5000U);
    reg_value = de_read_reg(REG_SYS_RESET);
    reg_value &= ~(1U << 2);
    de_write_reg(reg_value, REG_SYS_RESET);
}

static void de_set_clk(void)
{
    uint32_t reg_value;
    uint8_t de_clk = 0;
    uint8_t dvpo_clk = 11;

    reg_value = de_read_reg(REG_SYS_CLK);
    (void)reg_value;
    reg_value = ((uint32_t)de_clk << 24) | ((uint32_t)dvpo_clk << 20);
    de_write_reg(reg_value, REG_SYS_CLK);
}

static bool de_check_reg(uint32_t expect, uint32_t addr)
{
    return de_read_reg(addr) == expect;
}

static void de_fpga_report_error(int err)
{
    printf("\n ------------------------------------------ \n");
    if (err == DE_FPGA_SUCCESS) {
        printf("Pass\n");
        return;
    }
    if (err & DE_WRITE_BUFFER_ERR)
        printf("Write buffer error\n");
    if (err & DE_CMP_BUFFER_ERR)
        printf("Compare buffer error\n");
    if (err & DE_REG_CHECK_ERR)
        printf("Registers check error\n");
    if (err & DE_REG_BUSY)
        printf("Status reg still busy\n");
    if (err & DE_WRITE_REG_ERR)
        printf("Write register error\n");
    if (err & DE_INI_MISSING)
        printf("INI file not found\n");
    if (err & DE_LIST_MISSING)
        printf("List file not found\n");
    if (err & DE_BUFFER_OVERFLOW)
        printf("Buffer overflow\n");
    if (err & DE_CRC_ERR)
        printf("CRC error\n");
    if (err & DE_NO_INTERRUPT)
        printf("No interrupt trigger\n");
}

static bool de_flush_dram(int size, uint32_t dram_addr)
{
    uint8_t *buf = calloc(1, (size_t)size);

    if (!buf)
        return false;
    de_write_mem(buf, dram_addr, (uint32_t)size);
    free(buf);
    return true;
}

static void de_resolve_bin_path(const char *usb_ini_path,
                                const char *path_in_ini,
                                char *resolved, size_t resolved_sz)
{
    char dir[DE_INI_LINE_MAX];

    de_dirname(usb_ini_path, dir, sizeof(dir));
    snprintf(resolved, resolved_sz, "%s/%s", dir,
             de_path_basename(path_in_ini));
}

/*
 * DE reg encoded address vs ini DDR phys: drop top nibble (A->0), i.e. low 28 bits
 * (same as RegValue vs File Addr in yuv444_yuv422/usb_load.ini).
 */
static uint32_t de_dram_phy_to_de_reg(uint32_t dram_phy_word)
{
    return dram_phy_word & 0x0FFFFFFFU;
}

static uint32_t de_ptr_to_dram_phy(void *p)
{
    return (uint32_t)(uintptr_t)PHY_ADDR(p);
}

/* Buffer pointer regs (same as RegAddr29..32 / 39..42 in pattern inis) */
#define DE_REG_VCP0_Y0        0xB8809020U
#define DE_REG_VCP0_C0        0xB8809024U
#define DE_REG_VCP0_Y1        0xB8809028U
#define DE_REG_VCP0_C1        0xB880902CU
#define DE_REG_VCP1_Y0        0xB8809420U
#define DE_REG_VCP1_C0        0xB8809424U
#define DE_REG_VCP1_Y1        0xB8809428U
#define DE_REG_VCP1_C1        0xB880942CU

static int de_reg_idx_for_hw_addr(const struct de_reg_cfg *reg, uint32_t hw_addr)
{
    int j;

    for (j = 0; j < reg->reg_num; j++) {
        if (reg->addr[j] == hw_addr)
            return j;
    }
    return -1;
}

static void de_reg_write_enc_at_hw(struct de_reg_cfg *reg, uint32_t hw_addr,
                                   uint32_t enc)
{
    int ix = de_reg_idx_for_hw_addr(reg, hw_addr);

    if (ix >= 0)
        reg->reg_value[ix] = enc;
}

/*
 * Patch malloc DRAM phys into RegValue by filename:
 * - de_memcfg.bin -> reg_value[6] (as in inis)
 * - *_y.bin: VCP0 -> 9020/9028; VCP1 -> 9420/9428
 * - *_c.bin: VCP0 -> 9024/902C; VCP1 -> 9424/942C
 * - de_vcp0_src0.bin / de_vcp1_src0.bin (no _y/_c): Y planes as above
 */
static void de_patch_regs_from_heap_phy(struct de_reg_cfg *reg,
                                        const struct de_fpga_buffer *bufs,
                                        int buffer_num)
{
    int i;
    uint32_t enc;

    if (!reg || buffer_num <= 0)
        return;

    for (i = 0; i < buffer_num; i++) {
        const char *bn;
        int is_vcp1_path;

        if (!bufs[i].valid || !bufs[i].is_inputfile)
            continue;

        enc = de_dram_phy_to_de_reg(bufs[i].buffer_addr);
        bn = de_path_basename(bufs[i].path);

        if (de_strcasecmp(bn, "de_memcfg.bin") == 0 ||
            strstr(bn, "de_memcfg.bin") != NULL) {
            if (reg->reg_num > 6)
                reg->reg_value[6] = enc;
            continue;
        }

        is_vcp1_path =
            (strstr(bn, "vcp1") != NULL || strstr(bn, "VCP1") != NULL);

        if (strstr(bn, "_y.bin") != NULL) {
            if (is_vcp1_path) {
                de_reg_write_enc_at_hw(reg, DE_REG_VCP1_Y0, enc);
                de_reg_write_enc_at_hw(reg, DE_REG_VCP1_Y1, enc);
            } else {
                de_reg_write_enc_at_hw(reg, DE_REG_VCP0_Y0, enc);
                de_reg_write_enc_at_hw(reg, DE_REG_VCP0_Y1, enc);
            }
            continue;
        }

        if (strstr(bn, "_c.bin") != NULL) {
            if (is_vcp1_path) {
                de_reg_write_enc_at_hw(reg, DE_REG_VCP1_C0, enc);
                de_reg_write_enc_at_hw(reg, DE_REG_VCP1_C1, enc);
            } else {
                de_reg_write_enc_at_hw(reg, DE_REG_VCP0_C0, enc);
                de_reg_write_enc_at_hw(reg, DE_REG_VCP0_C1, enc);
            }
            continue;
        }

        if (de_strcasecmp(bn, "de_vcp0_src0.bin") == 0) {
            de_reg_write_enc_at_hw(reg, DE_REG_VCP0_Y0, enc);
            de_reg_write_enc_at_hw(reg, DE_REG_VCP0_Y1, enc);
            continue;
        }

        if (de_strcasecmp(bn, "de_vcp1_src0.bin") == 0) {
            de_reg_write_enc_at_hw(reg, DE_REG_VCP1_Y0, enc);
            de_reg_write_enc_at_hw(reg, DE_REG_VCP1_Y1, enc);
            continue;
        }
    }
}

static bool de_read_bin_into_heap(const char *usb_ini_path,
                                  const char *path_in_ini, void *dst,
                                  int file_size)
{
    char alt[DE_INI_LINE_MAX] = { 0 };
    FILE *fp;
    size_t rd;

    fp = fopen(path_in_ini, "rb");
    if (!fp) {
        de_resolve_bin_path(usb_ini_path, path_in_ini, alt, sizeof(alt));
        fp = fopen(alt, "rb");
    }
    if (!fp) {
        printf("de_usb_test: cannot open bin (tried '%s' and '%s')\n",
               path_in_ini, alt);
        return false;
    }

    rd = fread(dst, 1, (size_t)file_size, fp);
    fclose(fp);
    if (rd != (size_t)file_size) {
        printf("de_usb_test: fread short got %lu expect %d\n",
               (unsigned long)rd, file_size);
        return false;
    }
    /* fread uses cached VA; flush before DMA/uncached DDR read or bin_heap diverges */
    cache_flush(dst, (uint32_t)file_size);
    return true;
}

/*
 * Before 0xB8808000=1: from 0xB8808020 is mostly regs/pointers, not a linear memcfg bin.
 * Do not MMIO-read one word per bin dword (walks DE regs; hang / bus fault risk).
 * Snapshot a few MMIO words; full compare uses uncached DRAM at buffer phys vs bin.
 */
#define DE_MEMCFG_MMIO_BASE       0xB8808020U
#define DE_MEMCFG_MMIO_SNAP_WORDS 16U
#define DE_MEMCFG_CMP_PRINT_MAX   32

static void de_dbg_memcfg_mmio_vs_bin(const struct de_fpga_buffer *bufs,
                                      int buffer_num,
                                      void *const bin_heap[DE_MAX_BUFFERS])
{
    int bi = -1;
    int i;
    size_t off_w;
    size_t nwords;
    size_t snap;
    const uint32_t *wp;
    int mismatches = 0;
    int printed = 0;
    uint32_t mmio0;
    uint32_t enc28;

    for (i = 0; i < buffer_num; i++) {
        const char *bn;

        if (!bufs[i].valid || !bufs[i].is_inputfile)
            continue;
        bn = de_path_basename(bufs[i].path);
        if (de_strcasecmp(bn, "de_memcfg.bin") == 0 ||
            strstr(bn, "de_memcfg.bin") != NULL) {
            bi = i;
            break;
        }
    }
    if (bi < 0 || !bin_heap[bi]) {
        printf("de_usb_test: memcfg pre-8000=1 compare skip (no de_memcfg.bin)\n");
        return;
    }
    nwords = (size_t)bufs[bi].size / sizeof(uint32_t);
    wp = (const uint32_t *)bin_heap[bi];
    mmio0 = de_read_reg(DE_MEMCFG_MMIO_BASE);
    enc28 = de_dram_phy_to_de_reg(bufs[bi].buffer_addr);
    printf("de_usb_test: memcfg pre-8000=1: dram phy 0x%08x enc28 0x%08x MMIO[8020]=0x%08x\n",
           (unsigned int)bufs[bi].buffer_addr, (unsigned int)enc28,
           (unsigned int)mmio0);
    if (mmio0 != enc28)
        printf("de_usb_test: memcfg hint: MMIO[8020] vs enc28 mismatch (pointer vs ini?)\n");

    snap = nwords < DE_MEMCFG_MMIO_SNAP_WORDS ? nwords : (size_t)DE_MEMCFG_MMIO_SNAP_WORDS;
    printf("de_usb_test: memcfg MMIO snapshot 0x8020.. (%zu words, not linear bin):\n",
           snap);
    for (off_w = 0; off_w < snap; off_w++) {
        uint32_t a = (uint32_t)(DE_MEMCFG_MMIO_BASE + off_w * 4U);
        uint32_t v = de_read_reg(a);

        printf("  [%-2zu] 0x%08x = 0x%08x\n", off_w, (unsigned int)a, (unsigned int)v);
    }

    printf("de_usb_test: memcfg DRAM uncached vs bin %s (%zu words)\n",
           bufs[bi].path, nwords);
    for (off_w = 0; off_w < nwords; off_w++) {
        uint32_t dram_v = de_read_dram_u32(bufs[bi].buffer_addr +
                                          (uint32_t)(off_w * sizeof(uint32_t)));
        uint32_t file_v = wp[off_w];

        if (dram_v != file_v) {
            mismatches++;
            if (printed < DE_MEMCFG_CMP_PRINT_MAX) {
                printf("  dram mismatch word[%zu] off 0x%zx: uncached 0x%08x bin 0x%08x\n",
                       off_w, off_w * sizeof(uint32_t),
                       (unsigned int)dram_v, (unsigned int)file_v);
                printed++;
            }
        }
    }
    if ((size_t)bufs[bi].size % sizeof(uint32_t) != 0U)
        printf("de_usb_test: memcfg bin size %d not multiple of 4, tail not compared\n",
               bufs[bi].size);
    if (mismatches > printed)
        printf("  ... %d more dram mismatch word(s) omitted\n", mismatches - printed);
    printf("de_usb_test: memcfg dram vs bin: %d mismatch word(s) of %zu\n",
           mismatches, nwords);
}

static bool de_send_yuv_resolved(const char *usb_ini_path,
                                 const char *path_in_ini, int file_size,
                                 uint32_t dram_addr)
{
    char alt[DE_INI_LINE_MAX] = { 0 };
    FILE *fp;
    uint8_t *buf = NULL;
    size_t rd;
    uint32_t chunk = 4096U;
    uint32_t remaining;
    uint32_t offset = 0U;

    fp = fopen(path_in_ini, "rb");
    if (!fp) {
        de_resolve_bin_path(usb_ini_path, path_in_ini, alt, sizeof(alt));
        fp = fopen(alt, "rb");
    }
    if (!fp) {
        printf("de_usb_test: cannot open bin (tried '%s' and '%s')\n",
               path_in_ini, alt);
        return false;
    }

    buf = malloc(file_size > (int)chunk ? (size_t)chunk : (size_t)file_size);
    if (!buf) {
        fclose(fp);
        return false;
    }

    remaining = (uint32_t)file_size;
    while (remaining > 0U) {
        uint32_t n = remaining > chunk ? chunk : remaining;

        rd = fread(buf, 1, (size_t)n, fp);
        if (rd != (size_t)n) {
            printf("de_usb_test: short fread expect %" PRIu32
                   " got %zu @offset %" PRIu32 "\n",
                   n, rd, offset);
            free(buf);
            fclose(fp);
            return false;
        }
        de_write_mem(buf, dram_addr + offset, n);
        offset += n;
        remaining -= n;
    }
    free(buf);
    fclose(fp);
    return true;
}

static int de_parse_usb_load_ini(const char *path, struct de_reg_cfg *reg,
                                 struct de_crc_cfg *crc,
                                 struct de_fpga_buffer *bufs, int *buf_count)
{
    FILE *fp;
    char line[DE_INI_LINE_MAX];
    char cur_sec[128] = "";
    int file_num = 0;
    int i;

    fp = fopen(path, "r");
    if (!fp)
        return -1;

    memset(reg, 0, sizeof(*reg));
    memset(bufs, 0, sizeof(struct de_fpga_buffer) * (size_t)DE_MAX_BUFFERS);
    memset(crc, 0, sizeof(*crc));

    cur_sec[0] = '\0';
    while (fgets(line, sizeof(line), fp)) {
        de_trim(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';')
            continue;
        if (line[0] == '[') {
            de_section_name(line, cur_sec, sizeof(cur_sec));
            continue;
        }

        if (de_strcasecmp(cur_sec, "Info") == 0) {
            char *eq = strchr(line, '=');

            if (!eq)
                continue;
            *eq++ = '\0';
            de_trim(line);
            de_trim(eq);
            if (de_strcasecmp(line, "FileNum") == 0)
                file_num = (int)strtol(eq, NULL, 0);
            else if (de_strcasecmp(line, "RegNum") == 0)
                reg->reg_num = (int)strtol(eq, NULL, 0);
            continue;
        }

        for (i = 0; i < file_num && i < DE_MAX_BUFFERS; i++) {
            char secw[32];

            snprintf(secw, sizeof(secw), "File%d", i);
            if (de_strcasecmp(cur_sec, secw) == 0) {
                char *eq = strchr(line, '=');

                if (!eq)
                    continue;
                *eq++ = '\0';
                de_trim(line);
                de_trim(eq);
                if (de_strcasecmp(line, "Path") == 0)
                    snprintf(bufs[i].path, sizeof(bufs[i].path), "%s", eq);
                else if (de_strcasecmp(line, "Size") == 0)
                    bufs[i].size = (int)strtol(eq, NULL, 0);
                else if (de_strcasecmp(line, "IsInputFile") == 0)
                    bufs[i].is_inputfile = (int)strtol(eq, NULL, 0);
                else if (de_strcasecmp(line, "Valid") == 0)
                    bufs[i].valid = (int)strtol(eq, NULL, 0);
                else if (de_strcasecmp(line, "Addr") == 0)
                    bufs[i].buffer_addr = (uint32_t)strtoul(eq, NULL, 0);
            }
        }

        if (de_strcasecmp(cur_sec, "RegAddr") == 0) {
            char *eq = strchr(line, '=');

            if (!eq)
                continue;
            *eq++ = '\0';
            de_trim(line);
            de_trim(eq);
            if (de_strncasecmp(line, "RegAddr", 7) == 0) {
                int idx = atoi(line + 7);

                if (idx >= 0 && idx < DE_MAX_REG_NUM)
                    reg->addr[idx] = (uint32_t)strtoul(eq, NULL, 0);
            }
        }

        if (de_strcasecmp(cur_sec, "RegValue") == 0) {
            char *eq = strchr(line, '=');

            if (!eq)
                continue;
            *eq++ = '\0';
            de_trim(line);
            de_trim(eq);
            if (de_strncasecmp(line, "RegValue", 8) == 0) {
                int idx = atoi(line + 8);

                if (idx >= 0 && idx < DE_MAX_REG_NUM)
                    reg->reg_value[idx] = (uint32_t)strtoul(eq, NULL, 0);
            }
        }

        if (de_strcasecmp(cur_sec, "CSC0") == 0) {
            char *eq = strchr(line, '=');

            if (!eq)
                continue;
            *eq++ = '\0';
            de_trim(line);
            de_trim(eq);
            if (de_strcasecmp(line, "ADDR") == 0)
                crc->addr0 = (uint32_t)strtoul(eq, NULL, 0);
            else if (de_strcasecmp(line, "Value") == 0)
                crc->reg_value0 = (uint32_t)strtoul(eq, NULL, 0);
        }
        if (de_strcasecmp(cur_sec, "CSC1") == 0) {
            char *eq = strchr(line, '=');

            if (!eq)
                continue;
            *eq++ = '\0';
            de_trim(line);
            de_trim(eq);
            if (de_strcasecmp(line, "ADDR") == 0)
                crc->addr1 = (uint32_t)strtoul(eq, NULL, 0);
            else if (de_strcasecmp(line, "Value") == 0)
                crc->reg_value1 = (uint32_t)strtoul(eq, NULL, 0);
        }
    }

    fclose(fp);

    if (reg->reg_num <= 0 || reg->reg_num > DE_MAX_REG_NUM)
        return -2;

    *buf_count = file_num;
    return 0;
}

static void de_check_de_status(void)
{
    uint32_t v;

    v = de_read_reg(REG_INT_EN);
    printf("DE INT enable reg: 0x%08" PRIx32 "\n", v);
    v = de_read_reg(REG_INT_STATUS);
    printf("DE INT status reg: 0x%08" PRIx32 "\n", v);
    v = de_read_reg(REG_DE_CNT);
    printf("DE line cnt reg: 0x%08" PRIx32 "\n", v);
    v = de_read_reg(REG_DVPO_PLAY);
    printf("DVPO play reg: 0x%08" PRIx32 "\n", v);
    v = de_read_reg(REG_CRC_STATUS);
    printf("CRC status reg: 0x%08" PRIx32 "\n", v);
    v = de_read_reg(REG_CRC_DATA0);
    printf("CRC DATA0 reg: 0x%08" PRIx32 "\n", v);
    v = de_read_reg(REG_CRC_DATA1);
    printf("CRC DATA1 reg: 0x%08" PRIx32 "\n", v);
}

static bool de_wait_int_status_mask(uint32_t mask, const char *phase_name)
{
    int count;
    uint32_t reg_to_confirm;

    for (count = 0; count < 26; count++) {
        if (count == 25) {
            printf("No interrupt was triggered again! (%s)\n", phase_name);
            reg_to_confirm = de_read_reg(REG_INT_STATUS);
            printf("REG_INT_STATUS = 0x%08" PRIx32 "\n", reg_to_confirm);
            printf("REG_DE_CNT: 0x%08" PRIx32 "\n", de_read_reg(REG_DE_CNT));
            return false;
        }
        /* First iteration: read immediately so we do not miss a latched IRQ before sleep */
        if (count != 0)
            usleep(20000U);
        //de_write_reg(0xFFFFFFFFU, 0xb8808024);
        reg_to_confirm = de_read_reg(REG_INT_STATUS);
        if ((reg_to_confirm & mask) != 0U) {
            printf("COUNT is : %d\n", count);
            printf("wait int time : %d ms\n", count * 20);
            return true;
        }
        reg_to_confirm = de_read_reg(REG_DE_CNT);
        printf("REG_DE_CNT debug = 0x%08" PRIx32 "\n", reg_to_confirm);
        printf("REG_dvpo debug = 0x%08" PRIx32 "\n", de_read_reg(0xb8808200));
    }
    return false;
}
static void de_dump_regs_0xb8808000(uint32_t reg_count, const char *out_path)
{
    uint32_t idx;
    uint32_t a;
    uint32_t v;
    FILE *fp;

    fp = fopen(out_path, "w");
    if (!fp) {
        printf("de_usb_test: cannot open dump file %s\n", out_path);
        return;
    }

    fprintf(fp, "Reading %" PRIu32 " registers starting from address 0x%08" PRIx32 ":\n",
            reg_count, (uint32_t)0xB8808000U);
    fprintf(fp, "Address\t\tValue\n");
    fprintf(fp, "-------------------\n");

    for (idx = 0; idx < reg_count; idx++) {
        a = 0xB8808000U + idx * 4U;
        v = de_read_reg(a);
        fprintf(fp, "0x%08" PRIx32 "\t0x%08" PRIx32 "\n", a, v);
    }

    fclose(fp);
    printf("de_usb_test: dumped %" PRIu32 " regs to %s\n", reg_count, out_path);
}

static void de_print_regs_0xb8808000(uint32_t reg_count)
{
    uint32_t idx;
    uint32_t a;
    uint32_t v;

    printf("Reading %" PRIu32 " registers starting from address 0x%08" PRIx32 ":\n",
           reg_count, (uint32_t)0xB8808000U);
    printf("Address\t\tValue\n");
    printf("-------------------\n");

    for (idx = 0; idx < reg_count; idx++) {
        a = 0xB8808000U + idx * 4U;
        v = de_read_reg(a);
        printf("0x%08" PRIx32 "\t0x%08" PRIx32 "\n", a, v);
    }
}


static int de_single_ptn_process(const char *usb_load_path)
{
    /*
     * reg_cfg + bufs used to live on stack (~13KB+); console tasks have a
     * small stack and printf/vfprintf then faulted (see stack overflow).
     */
    struct de_reg_cfg *reg_cfg = NULL;
    struct de_crc_cfg crc_cfg;
    struct de_fpga_buffer *bufs = NULL;
    int buffer_num = 0;
    int err = DE_FPGA_SUCCESS;
    int i;
    uint32_t reg_v;
    uint32_t read_v;
    uint32_t reg_to_confirm;
    int count;
    void *bin_heap[DE_MAX_BUFFERS];
    de_write_reg(0x00U, REG_DVPO_PLAY);
    usleep(100000U);
    
    de_write_reg(0xFFFFFFFF, REG_INT_STATUS);
    reg_cfg = calloc(1, sizeof(*reg_cfg));
    bufs = calloc((size_t)DE_MAX_BUFFERS, sizeof(*bufs));
    if (!reg_cfg || !bufs) {
        printf("de_usb_test: calloc reg/bufs failed\n");
        err |= DE_INI_MISSING;
        goto out;
    }
    memset(bin_heap, 0, sizeof(bin_heap));

    if (de_parse_usb_load_ini(usb_load_path, reg_cfg, &crc_cfg, bufs,
                              &buffer_num) != 0) {
        printf("de_usb_test: parse ini failed\n");
        err |= DE_INI_MISSING;
        goto out;
    }

    /* Input bins: malloc, set bufs[].buffer_addr to DRAM phys, then patch addr regs */
    for (i = 0; i < buffer_num; i++) {
        if (!bufs[i].valid)
            continue;
        if (!bufs[i].is_inputfile)
            continue;

        bin_heap[i] = malloc((size_t)bufs[i].size);
        if (!bin_heap[i]) {
            printf("de_usb_test: malloc File%d size %d failed\n", i,
                   bufs[i].size);
            err |= DE_WRITE_BUFFER_ERR;
            goto out;
        }
        bufs[i].buffer_addr = de_ptr_to_dram_phy(bin_heap[i]);
    }

    /* After ini parse and heap addrs: patch pointer regs in reg_cfg */
    de_patch_regs_from_heap_phy(reg_cfg, bufs, buffer_num);

    de_set_clk();

    for (i = 0; i < buffer_num; i++) {
        if (!bufs[i].valid)
            continue;
        if (bufs[i].is_inputfile) {
            if (!de_read_bin_into_heap(usb_load_path, bufs[i].path,
                                       bin_heap[i], bufs[i].size)) {
                err |= DE_WRITE_BUFFER_ERR;
                goto out;
            }
            usleep(100000U);
        } else {
            if (!de_flush_dram(bufs[i].size, bufs[i].buffer_addr)) {
                err |= DE_WRITE_BUFFER_ERR;
                goto out;
            }
        }
    }

    // printf("start to write reg...\n");
    // reg_v = 320U;
    // de_write_reg(reg_v << 16, REG_LINE_MEET);
    // read_v = de_read_reg(REG_LINE_MEET);
    // printf("WriteReg: value = 0x%08" PRIx32 ", addr = 0x%08" PRIx32 "\n",
    //        read_v, (uint32_t)REG_LINE_MEET);

    // reg_v = 640U;
    // de_write_reg(reg_v, REG_LINE_MEET);
    // read_v = de_read_reg(REG_LINE_MEET);
    // printf("WriteReg: value = 0x%08" PRIx32 ", addr = 0x%08" PRIx32 "\n",
    //        read_v, (uint32_t)REG_LINE_MEET);

    reg_v = 0x00U;
    de_write_reg(reg_v, REG_INT_EN);
    read_v = de_read_reg(REG_INT_EN);

    for (i = 0; i < reg_cfg->reg_num; i++) {
        if (reg_cfg->addr[i] == 0xB8808004U)
            reg_cfg->reg_value[i] |= (1U << 30);
        if (reg_cfg->addr[i] != 0xB8808000U && reg_cfg->addr[i] != 0xB8808200U)
            de_write_reg(reg_cfg->reg_value[i], reg_cfg->addr[i]);
    }

    //de_dbg_memcfg_mmio_vs_bin(bufs, buffer_num, bin_heap);
    de_write_reg(0x01U, 0xb8808000U);
    for (i = 0; i < 10; i++) {
        read_v = de_read_reg(REG_LUT_UPDATE);
        if (read_v == 0U)
            break;
        usleep(5000U);
    }
    de_write_reg(0x01U, REG_DVPO_PLAY);
    usleep(60000U);
    //  if (!de_wait_int_status_mask(REG_INT_FRAME_END, "frame_end")) {
    //      //de_reset();
    //     err |= DE_NO_INTERRUPT;
    //      goto out;
    //  }
    // if (!de_wait_int_status_mask(REG_INT_DONE, "done")) {
    //     reg_to_confirm = de_read_reg(REG_INT_STATUS);
    //     //de_reset();
    //     err |= DE_NO_INTERRUPT;
    //     goto out;
    // }
    de_write_reg(0x00U, REG_DVPO_PLAY);
    de_check_de_status();
    {
        uint32_t crc_reg_to_confirm = de_read_reg(REG_CRC_STATUS);

        printf("start check crc...\n");
        if (crc_reg_to_confirm & 0x01U) {
            if (!de_check_reg(crc_cfg.reg_value0, crc_cfg.addr0)) {
                err |= DE_CRC_ERR;
                printf("CRC0 Error!\n");
                usleep(10000U);
                printf("wait 10 ms and read crc0 again...\n");
                if (!de_check_reg(crc_cfg.reg_value0, crc_cfg.addr0)) {
                    printf("CRC0 error again...\n");
                    err |= DE_CRC_ERR;
                } else
                    printf("re read crc0 right!\n");
            }

            if (!de_check_reg(crc_cfg.reg_value1, crc_cfg.addr1)) {
                printf("CRC1 Error!\n");
                usleep(10000U);
                printf("wait 10 ms and read crc1 again...\n");
                if (!de_check_reg(crc_cfg.reg_value1, crc_cfg.addr1)) {
                    printf("CRC1 error again...\n");
                    err |= DE_CRC_ERR;
                } else
                    printf("re read crc1 right!\n");
            }
        } else {
            printf("CRC not ready!\n");
            err |= DE_CRC_ERR;
        }
        if ((err & DE_CRC_ERR)&&0) {
            de_print_regs_0xb8808000(0x800U); /* 0x800 regs = 0x2000 bytes */
            de_diag_crc_fail(usb_load_path, reg_cfg, &crc_cfg, bufs,
                             (void *const *)bin_heap, buffer_num);
        }
    }

    reg_to_confirm = de_read_reg(REG_INT_STATUS);
    if (reg_to_confirm & 0x02U) {
        printf("Under Flow !!!\n");
        de_write_reg(0xffffffffU, REG_INT_STATUS);
    }

    printf("clear ALL INT reg......\n");
    de_write_reg(0xffffffffU, REG_INT_STATUS);
    printf("final DE INI STATUS : 0x%08" PRIx32 "\n",
           de_read_reg(REG_INT_STATUS));

out:
    for (i = 0; i < DE_MAX_BUFFERS; i++) {
        if (bin_heap[i])
            free(bin_heap[i]);
    }
    de_write_reg(0x00U, REG_DVPO_PLAY);
    de_write_reg(0x00U, 0xb8808000U);
    free(reg_cfg);
    free(bufs);
    return err;
}

static int de_fpga_list_process(const char *list_path, int ptn_start_idx)
{
    FILE *lf;
    char line[DE_INI_LINE_MAX];
    char (*paths)[DE_INI_LINE_MAX] = NULL;
    int nlines = 0;
    int i;
    int err = DE_FPGA_SUCCESS;
    int error_ptn_num = 0;
    char log_err[DE_INI_LINE_MAX];
    char log_pass[DE_INI_LINE_MAX];
    FILE *fe = NULL;
    FILE *fp = NULL;
    char list_dir[DE_INI_LINE_MAX];

    paths = calloc((size_t)DE_LIST_MAX_LINES, sizeof(*paths));
    if (!paths) {
        printf("de_usb_test: calloc paths failed\n");
        return err | DE_LIST_MISSING;
    }

    lf = fopen(list_path, "r");
    if (!lf) {
        printf("de_usb_test: cannot open list %s\n", list_path);
        err |= DE_LIST_MISSING;
        goto list_out;
    }

    while (fgets(line, sizeof(line), lf) && nlines < DE_LIST_MAX_LINES) {
        de_trim(line);
        if (line[0] == '\0' || line[0] == '#')
            continue;
        snprintf(paths[nlines], sizeof(paths[nlines]), "%s", line);
        nlines++;
    }
    fclose(lf);
    lf = NULL;

    if (nlines == 0) {
        printf("de_usb_test: empty list\n");
        err |= DE_LIST_MISSING;
        goto list_out;
    }

    de_dirname(list_path, list_dir, sizeof(list_dir));
    snprintf(log_err, sizeof(log_err), "%s/error_ptn_log.txt", list_dir);
    snprintf(log_pass, sizeof(log_pass), "%s/pass_ptn_log.txt", list_dir);

    fe = fopen(log_err, "a");
    fp = fopen(log_pass, "a");

    for (i = ptn_start_idx; i < nlines; i++) {
        int e;

        printf("---- pattern %d / %d ----\n", i, nlines - 1);
        e = de_single_ptn_process(paths[i]);
        de_fpga_report_error(e);
        if (fe && e != DE_FPGA_SUCCESS)
            fprintf(fe, "%s err=0x%08x\n", paths[i], (unsigned int)e);
        if (fp && e == DE_FPGA_SUCCESS)
            fprintf(fp, "%s ok\n", paths[i]);
        if (e != DE_FPGA_SUCCESS)
            error_ptn_num++;
        printf("Ptn Num:%d  Cur ptn:%d  Error ptn:%d\n", nlines, i,
               error_ptn_num);
        printf("------------------------------------------ \n");
    }

    if (fe) {
        fprintf(fe, "list:%s total:%d errors:%d\n", list_path, nlines,
                error_ptn_num);
        fclose(fe);
    }
    if (fp)
        fclose(fp);

list_out:
    free(paths);
    return err;
}

/* --- Console -------------------------------------------------------------- */

static int de_usb_test_enter(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return 0;
}

static int de_usb_test_help(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    printf("DE USB pattern test (usb_load.ini / fpga_ptnlist.ini on /media/...)\n");
    printf("Put pattern tree under e.g. /media/usb0/pattern/ same as repo de_fpga_test_/pattern.\n");
    printf("Each line in fpga_ptnlist.ini is a full path to usb_load.ini on device.\n");
    printf("Bin Path= in ini may be Windows paths; basename is combined with usb_load.ini dir.\n\n");
    printf("de_usb_test list_start <fpga_ptnlist.ini>\n");
    printf("de_usb_test single     <usb_load.ini>\n");
    return 0;
}

static int de_usb_test_list_start(int argc, char *argv[])
{
    if (argc < 2) {
        printf("usage: list_start <fpga_ptnlist.ini>\n");
        return -1;
    }
    de_fpga_list_process(argv[1], 0);
    return 0;
}

static int de_usb_test_list_from(int argc, char *argv[])
{
    int idx;

    if (argc < 3) {
        printf("usage: list_from <fpga_ptnlist.ini> <start_index>\n");
        return -1;
    }
    idx = atoi(argv[2]);
    de_fpga_list_process(argv[1], idx);
    return 0;
}

static int de_usb_test_single(int argc, char *argv[])
{
    int e;

    if (argc < 2) {
        printf("usage: single <usb_load.ini> [<8024_hex> <8028_hex> <802c_hex>]\n");
        return -1;
    }
    if (argc >= 5) {
        g_de_lut_reg8024 = (uint32_t)strtoul(argv[2], NULL, 0);
        g_de_lut_reg8028 = (uint32_t)strtoul(argv[3], NULL, 0);
        g_de_lut_reg802c = (uint32_t)strtoul(argv[4], NULL, 0);
    }
    e = de_single_ptn_process(argv[1]);
    de_fpga_report_error(e);
    return e ? -1 : 0;
}

static int de_usb_test_read_reg(int argc, char *argv[])
{
    uint32_t addr;
    int i;

    if (argc < 2) {
        printf("usage: read_reg <addr_hex>\n");
        return -1;
    }
    addr = (uint32_t)strtoul(argv[1], NULL, 0);
    printf("Reading 40 registers from 0x%08" PRIx32 ":\n", addr);
    for (i = 0; i < 40; i++) {
        uint32_t a = addr + (uint32_t)(i * 4);
        uint32_t v = de_read_reg(a);

        printf("0x%08" PRIx32 "  0x%08" PRIx32 "\n", a, v);
    }
    return 0;
}

static int de_usb_test_read_buf(int argc, char *argv[])
{
    uint32_t addr;
    int size;
    uint8_t *buf;
    int i;

    if (argc < 3) {
        printf("usage: read_buf <addr_hex> <size>\n");
        return -1;
    }
    addr = (uint32_t)strtoul(argv[1], NULL, 0);
    size = atoi(argv[2]);
    if (size <= 0 || size > 1024 * 1024) {
        printf("size invalid\n");
        return -1;
    }
    buf = malloc((size_t)size);
    if (!buf)
        return -1;
    de_read_mem(buf, addr, (uint32_t)size);
    printf("Buffer @ 0x%08" PRIx32 ":\n", addr);
    for (i = 0; i < size; i++) {
        if (i % 16 == 0)
            printf("\n0x%08" PRIx32 ": ",
                   (uint32_t)((uintptr_t)addr + (uintptr_t)i));
        printf("%02x ", buf[i]);
    }
    printf("\n");
    free(buf);
    return 0;
}

static int de_usb_test_dump(int argc, char *argv[])
{
    uint32_t addr;
    int size;
    uint8_t *buf;
    FILE *out;

    if (argc < 4) {
        printf("usage: dump <addr_hex> <size> <save_path>\n");
        return -1;
    }
    addr = (uint32_t)strtoul(argv[1], NULL, 0);
    size = atoi(argv[2]);
    if (size <= 0 || size > 64 * 1024 * 1024) {
        printf("size invalid\n");
        return -1;
    }
    buf = malloc((size_t)size);
    if (!buf)
        return -1;
    de_read_mem(buf, addr, (uint32_t)size);
    out = fopen(argv[3], "wb");
    if (!out) {
        free(buf);
        printf("cannot open %s\n", argv[3]);
        return -1;
    }
    fwrite(buf, 1, (size_t)size, out);
    fclose(out);
    free(buf);
    printf("dumped %d bytes to %s\n", size, argv[3]);
    return 0;
}

static int de_usb_test_write_reg(int argc, char *argv[])
{
    uint32_t addr;
    uint32_t val;
    uint32_t rv;

    if (argc < 3) {
        printf("usage: write_reg <addr_hex> <value_hex>\n");
        return -1;
    }
    addr = (uint32_t)strtoul(argv[1], NULL, 0);
    val = (uint32_t)strtoul(argv[2], NULL, 0);
    rv = de_read_reg(addr);
    printf("read reg 0x%08" PRIx32 " = 0x%08" PRIx32 "\n", addr, rv);
    de_write_reg(val, addr);
    printf("write reg 0x%08" PRIx32 " = 0x%08" PRIx32 "\n", addr, val);
    rv = de_read_reg(addr);
    printf("read reg 0x%08" PRIx32 " = 0x%08" PRIx32 "\n", addr, rv);
    return 0;
}

static int de_usb_test_status(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    de_check_de_status();
    return 0;
}

CONSOLE_CMD(de_usb_test, NULL, de_usb_test_enter, CONSOLE_CMD_MODE_SELF,
            "DE pattern test (USB ini files)")
CONSOLE_CMD(help, "de_usb_test", de_usb_test_help, CONSOLE_CMD_MODE_SELF,
            "usage")
CONSOLE_CMD(list_start, "de_usb_test", de_usb_test_list_start,
            CONSOLE_CMD_MODE_SELF, "<fpga_ptnlist.ini>")
CONSOLE_CMD(single, "de_usb_test", de_usb_test_single,
            CONSOLE_CMD_MODE_SELF, "<usb_load.ini>")
