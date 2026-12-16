#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <nuttx/fs/fs.h>
#include <kernel/drivers/hcusb.h>

#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/time.h>
#include <time.h>
#include <string.h>
#include <pthread.h>
#include <errno.h>
#include <malloc.h>
#include <stdint.h>
#include <inttypes.h>
#include <sys/statfs.h>

/* Forward declarations for aligned memory functions */
static void *aligned_malloc(size_t alignment, size_t size);
static void aligned_free(void *aligned_ptr);

static uint32_t generate_random_u32(void)
{
    uint32_t random_high = (uint32_t)(rand() & 0xFFFF);
    uint32_t random_low = (uint32_t)(rand() & 0xFFFF);
    uint32_t mixed = (random_high << 16) | random_low;

    mixed ^= (uint32_t)time(NULL);
    mixed ^= (uint32_t)(uintptr_t)&mixed;

    return mixed;
}


/* ============================================================================
 * Generic pthread test wrapper
 * ============================================================================ */

typedef int (*test_func_t)(void *arg);

struct test_thread_arg {
    test_func_t test_func;      /* test function pointer */
    void *test_params;         /* test-specific parameters */
    int *result;                /* output: test result */
    pthread_t thread_id;
};

static void *test_thread_wrapper(void *arg)
{
    struct test_thread_arg *thread_arg = (struct test_thread_arg *)arg;
    
    if (thread_arg && thread_arg->test_func && thread_arg->test_params) {
        int ret = thread_arg->test_func(thread_arg->test_params);
        if (thread_arg->result) {
            *thread_arg->result = ret;
        }
    }
    
    return NULL;
}

/* Create a thread, run test_func(test_params), wait for completion and return result. */
static int run_test_in_thread(test_func_t test_func, void *test_params)
{
    struct test_thread_arg thread_arg;
    int result = -1;
    int ret;

    thread_arg.test_func = test_func;
    thread_arg.test_params = test_params;
    thread_arg.result = &result;

    ret = pthread_create(&thread_arg.thread_id, NULL, test_thread_wrapper, &thread_arg);
    if (ret != 0) {
        fprintf(stderr, "Failed to create test thread: %s\n", strerror(ret));
        return -1;
    }

    ret = pthread_join(thread_arg.thread_id, NULL);
    if (ret != 0) {
        fprintf(stderr, "Failed to join test thread: %s\n", strerror(ret));
        return -1;
    }
    
    return result;
}

/* ============================================================================
 * Test parameter structs
 * ============================================================================ */

struct read_speed_test_params {
    char path[512];
    size_t per_bytes;
    size_t total_bytes;
    int test_count;
    int enable_verify;   /* 1=enable data verification */
    int use_clib;        /* 0=POSIX, 1=C library */
    int use_aligned_buf; /* 1=32KB aligned, 0=non-aligned */
};

struct write_speed_test_params {
    char base_path[512];
    size_t per_bytes;
    size_t total_bytes;
    int test_count;
    int enable_verify;
    int use_clib;
    int use_aligned_buf;
};

struct speed_test_params {
    char path[512];
    size_t per_bytes;
    size_t total_bytes;
    int use_clib;
    int use_aligned_buf;
};

struct data_verify_test_params {
    char path[512];
    size_t test_size;
};

struct random_offset_read_test_params {
    char file_path[512];
    size_t file_size;
    int test_count;
    int use_clib;
    int use_aligned_buf;
    long long fixed_offset; /* -1=random, >=0=fixed offset */
    int skip_verify;        /* 1=skip verification, 0=enable */
};

struct udisk_bug_test_params {
    char file_path[512];
    char output_path[512];
    int use_clib;
    long long seek_pos;
    int use_aligned_buf;
    int skip_verify;
};

/* Forward declarations */

int read_speed_test(char *path, size_t per_bytes, size_t total_bytes, int test_count, int enable_verify, int use_clib, int use_aligned_buf);
int write_speed_test(char *base_path, size_t per_bytes, size_t total_bytes, int test_count, int enable_verify, int use_clib, int use_aligned_buf);
int speed_test(char *path, size_t per_bytes, size_t total_bytes, int use_clib, int use_aligned_buf);
int data_verify_test(char *path, size_t test_size);
int random_offset_read_test(char *file_path, size_t file_size, int test_count, int use_clib, int use_aligned_buf, long long fixed_offset, int skip_verify);
int udisk_bug_test(char *file_path, char *output_path, int use_clib, long long seek_pos, int use_aligned_buf, int skip_verify);
static void print_pressure_help(void);
int storage_device_pressure_test(int argc, char **argv);

/* Wrappers for pthread (pass struct pointer, call real test with fields) */

static int read_speed_test_wrapper(void *arg)
{
    struct read_speed_test_params *params = (struct read_speed_test_params *)arg;
    return read_speed_test(params->path, params->per_bytes, params->total_bytes, params->test_count, 
                          params->enable_verify, params->use_clib, params->use_aligned_buf);
}

static int write_speed_test_wrapper(void *arg)
{
    struct write_speed_test_params *params = (struct write_speed_test_params *)arg;
    return write_speed_test(params->base_path, params->per_bytes, params->total_bytes, params->test_count, 
                           params->enable_verify, params->use_clib, params->use_aligned_buf);
}

static int speed_test_wrapper(void *arg)
{
    struct speed_test_params *params = (struct speed_test_params *)arg;
    return speed_test(params->path, params->per_bytes, params->total_bytes, params->use_clib, params->use_aligned_buf);
}

static int data_verify_test_wrapper(void *arg)
{
    struct data_verify_test_params *params = (struct data_verify_test_params *)arg;
    return data_verify_test(params->path, params->test_size);
}


static int random_offset_read_test_wrapper(void *arg)
{
    struct random_offset_read_test_params *params = (struct random_offset_read_test_params *)arg;
    return random_offset_read_test(params->file_path, params->file_size, params->test_count,
                                   params->use_clib, params->use_aligned_buf, params->fixed_offset,
                                   params->skip_verify);
}

static int udisk_bug_test_wrapper(void *arg)
{
    struct udisk_bug_test_params *params = (struct udisk_bug_test_params *)arg;
    return udisk_bug_test(params->file_path, params->output_path, params->use_clib, 
                         params->seek_pos, params->use_aligned_buf, params->skip_verify);
}

/* ============================================================================
 * Help and parsing helpers
 * ============================================================================ */

/** Return 1 if -h appears in argv[1..argc-1], else 0. */
static int has_help_flag(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0)
            return 1;
    }
    return 0;
}

/** Parse size string: number with optional K/M suffix. No suffix = bytes. Return 0 on error. */
static size_t parse_size(const char *size_str)
{
    if (!size_str || *size_str == '\0')
        return 0;

    char *endptr;
    unsigned long long value = strtoull(size_str, &endptr, 10);

    if (endptr == size_str)
        return 0;

    if (*endptr == 'M' || *endptr == 'm')
        return value * 1024 * 1024;
    if (*endptr == 'K' || *endptr == 'k')
        return value * 1024;
    if (*endptr == '\0')
        return value;

    return 0;
}

/**
 * read_speed_test - Create test file, then read it repeatedly and measure speed.
 * If enable_verify: use deterministic pattern (byte[i] = (offset+i)&0xFF) and verify on read.
 * use_clib: 0=POSIX (open/read), 1=C library (fopen/fread). use_aligned_buf: 1=32KB aligned buffer.
 * Returns 0 on success, -1 on error.
 */
int read_speed_test(char *path, size_t per_bytes, size_t total_bytes, int test_count, int enable_verify, int use_clib, int use_aligned_buf)
{
    FILE *fp = NULL;
    int fd = -1;
    unsigned char *write_buf = NULL;
    unsigned char *read_buf = NULL;
    unsigned char *raw_buf = NULL; /* for freeing when non-aligned buffer */
    int ret = -1;
    int file_created = 0;
    size_t total_written = 0;

    if (!path || per_bytes == 0 || total_bytes == 0 || total_bytes % per_bytes != 0) {
        fprintf(stderr, "Invalid parameters\n");
        goto cleanup;
    }

    if (!(write_buf = (unsigned char*)malloc(per_bytes))) {
        fprintf(stderr, "Memory allocation failed for write buffer\n");
        goto cleanup;
    }

    if (use_aligned_buf) {
        read_buf = (unsigned char *)aligned_malloc(32 * 1024, per_bytes);
    } else {
        raw_buf = (unsigned char *)malloc(per_bytes + 32 * 1024 + 64);
        if (raw_buf) {
            read_buf = raw_buf + 44;
        }
    }

    if (!read_buf) {
        fprintf(stderr, "Memory allocation failed for read buffer\n");
        goto cleanup;
    }

    printf("Read buffer: %p (aligned: %s)\n", read_buf, use_aligned_buf ? "YES" : "NO");

    if (enable_verify) {
        for (size_t i = 0; i < per_bytes; i++)
            write_buf[i] = (unsigned char)(i & 0xFF);
    } else {
        srand((unsigned int)time(NULL));
        for (size_t i = 0; i < per_bytes; i++) {
            write_buf[i] = (unsigned char)(rand() % 256);
        }
    }

    if (!(fp = fopen(path, "wb+"))) {
        fprintf(stderr, "Failed to open file for writing: %s\n", path);
        goto cleanup;
    }
    file_created = 1;

    size_t iterations = total_bytes / per_bytes;
    printf("\t%s : preparing %lu bytes test file", path, total_bytes);
    if (enable_verify) {
        printf(" (with data verification)");
    }
    printf("\n");
    
    for (size_t i = 0; i < iterations; i++) {
        if (enable_verify) {
            for (size_t j = 0; j < per_bytes; j++) {
                write_buf[j] = (unsigned char)((total_written + j) & 0xFF);
            }
        }
        
        if (fwrite(write_buf, 1, per_bytes, fp) != per_bytes) {
            fprintf(stderr, "Write failed at iteration %lu\n", i);
            goto cleanup;
        }
        
        if (enable_verify) {
            total_written += per_bytes;
        }
    }
    fflush(fp);
    fclose(fp);
    fp = NULL;

    if (use_clib) {
        if (!(fp = fopen(path, "rb"))) {
            fprintf(stderr, "Failed to reopen file for reading (C lib): %s\n", path);
            goto cleanup;
        }
    } else {
        if ((fd = open(path, O_RDONLY)) < 0) {
            fprintf(stderr, "Failed to open file for reading (POSIX): %s\n", path);
            goto cleanup;
        }
    }
    
    printf("Test file created successfully. Starting read test (Mode: %s)...\n",
           use_clib ? "C-Lib" : "POSIX");

    if (test_count > 0) {
        printf("Starting read speed test (%d times)...\n", test_count);
    } else {
        printf("Starting continuous read speed test...\n");
    }
    
    int read_count = 0;
    while (test_count <= 0 || read_count < test_count) {
        struct timeval start, end;

        if (use_clib) {
            rewind(fp);
        } else {
            lseek(fd, 0, SEEK_SET);
        }

        gettimeofday(&start, NULL);

        size_t read_offset = 0;
        for (size_t i = 0; i < iterations; i++) {
            ssize_t bytes_read = 0;
            
            if (use_clib) {
                bytes_read = fread(read_buf, 1, per_bytes, fp);
            } else {
                bytes_read = read(fd, read_buf, per_bytes);
            }

            if (bytes_read != (ssize_t)per_bytes) {
                fprintf(stderr, "Read failed at iteration %lu: request %lu, got %ld\n", 
                        i, per_bytes, (long)bytes_read);
                goto cleanup;
            }

            if (enable_verify) {
                for (size_t j = 0; j < per_bytes; j++) {
                    unsigned char expected = (unsigned char)((read_offset + j) & 0xFF);
                    if (read_buf[j] != expected) {
                        fprintf(stderr, "Data verification failed at offset %lu: expected 0x%02x, got 0x%02x\n",
                                read_offset + j, expected, read_buf[j]);
                        goto cleanup;
                    }
                }
                read_offset += per_bytes;
            }
        }

        gettimeofday(&end, NULL);

        double read_time = (end.tv_sec - start.tv_sec) + 
                         (end.tv_usec - start.tv_usec) / 1000000.0;
        double read_speed = (total_bytes / (1024.0 * 1024.0)) / read_time;
        printf("Read #%d: speed %.2f MB/s (time: %.3f s)", read_count + 1, read_speed, read_time);
        if (enable_verify) {
            printf(" [verification PASSED]");
        }
        printf("\n");

        read_count++;
        if (test_count > 0 && read_count >= test_count)
            break;
    }

    ret = 0;

cleanup:
    if (fp) fclose(fp);
    if (fd >= 0) close(fd);
    free(write_buf);
    
    if (use_aligned_buf) {
        if (read_buf) aligned_free(read_buf);
    } else {
        if (raw_buf) free(raw_buf);
    }

    if (file_created) {
        if (remove(path) != 0) {
            fprintf(stderr, "Failed to delete test file: %s\n", path);
            if (ret == 0) ret = -1;
        } else {
            printf("Test file %s successfully removed\n", path);
        }
    }
    
    return ret;
}

/**
 * write_speed_test - Write test_count files under base_path, measure write speed per file.
 * If enable_verify: use deterministic data and read back to verify. use_clib: 0=POSIX, 1=C lib.
 * use_aligned_buf: 1=32KB aligned buffer. Returns 0 on success, -1 on error.
 */
int write_speed_test(char *base_path, size_t per_bytes, size_t total_bytes, int test_count, int enable_verify, int use_clib, int use_aligned_buf)
{
    FILE *fp = NULL;
    int fd = -1;
    unsigned char *write_buf = NULL;
    unsigned char *read_buf = NULL;
    unsigned char *raw_write_buf = NULL;
    unsigned char *raw_read_buf = NULL;
    char file_path[512];
    int ret = -1;
    int files_in_batch = 0;
    char file_list[10][512];  /* up to 10 names for batch delete */

    if (!base_path || per_bytes == 0 || total_bytes == 0 || total_bytes % per_bytes != 0) {
        fprintf(stderr, "Invalid parameters\n");
        return -1;
    }

    if (use_aligned_buf) {
        write_buf = (unsigned char*)aligned_malloc(32 * 1024, per_bytes);
    } else {
        raw_write_buf = (unsigned char*)malloc(per_bytes + 32 * 1024 + 64);
        if (raw_write_buf) write_buf = raw_write_buf + 44;
    }

    if (!write_buf) {
        fprintf(stderr, "Memory allocation failed for write buffer\n");
        return -1;
    }

    if (enable_verify) {
        if (use_aligned_buf) {
            read_buf = (unsigned char*)aligned_malloc(32 * 1024, per_bytes);
        } else {
            raw_read_buf = (unsigned char*)malloc(per_bytes + 32 * 1024 + 64);
            if (raw_read_buf) read_buf = raw_read_buf + 44;
        }

        if (!read_buf) {
            fprintf(stderr, "Memory allocation failed for read buffer\n");
            goto cleanup_buffers;
        }
    }

    printf("Write buffer: %p (aligned: %s)\n", write_buf, use_aligned_buf ? "YES" : "NO");
    printf("I/O Mode: %s\n", use_clib ? "C-Lib" : "POSIX");

    size_t iterations = total_bytes / per_bytes;
    printf("\t%s : write test %d times, %lu bytes per file", base_path, test_count, total_bytes);
    if (enable_verify) {
        printf(" (with data verification)");
    }
    printf("\n");

    for (int file_idx = 0; file_idx < test_count; file_idx++) {
        uint32_t magicnum = rand() & 0xfffff;
        snprintf(file_path, sizeof(file_path), "%s/hichip-write-test-%.5lx-%d.bin",
                 base_path, magicnum, file_idx);

        if (use_clib) {
            if (!(fp = fopen(file_path, "wb"))) {
                fprintf(stderr, "Failed to open file: %s\n", file_path);
                goto cleanup_files;
            }
        } else {
            if ((fd = open(file_path, O_WRONLY | O_CREAT | O_TRUNC, 0666)) < 0) {
                fprintf(stderr, "Failed to open file: %s\n", file_path);
                goto cleanup_files;
            }
        }

        if (files_in_batch < 10) {
            strncpy(file_list[files_in_batch], file_path, sizeof(file_list[0]) - 1);
            file_list[files_in_batch][sizeof(file_list[0]) - 1] = '\0';
            files_in_batch++;
        }

        struct timeval start, end;
        gettimeofday(&start, NULL);

        size_t write_offset = 0;
        for (size_t i = 0; i < iterations; i++) {
            if (enable_verify) {
                for (size_t j = 0; j < per_bytes; j++) {
                    write_buf[j] = (unsigned char)((write_offset + j) & 0xFF);
                }
            }
            
            ssize_t bytes_written = 0;
            if (use_clib) {
                bytes_written = fwrite(write_buf, 1, per_bytes, fp);
            } else {
                bytes_written = write(fd, write_buf, per_bytes);
            }

            if (bytes_written != (ssize_t)per_bytes) {
                fprintf(stderr, "Write failed at iteration %lu in file %d\n", i, file_idx);
                if (use_clib) { fclose(fp); fp = NULL; } else { close(fd); fd = -1; }
                goto cleanup_files;
            }
            
            if (enable_verify) {
                write_offset += per_bytes;
            }
        }
        
        if (use_clib) {
            fflush(fp);
            fclose(fp);
            fp = NULL;
        } else {
            fsync(fd);
            close(fd);
            fd = -1;
        }
        
        gettimeofday(&end, NULL);

        double write_time = (end.tv_sec - start.tv_sec) + 
                          (end.tv_usec - start.tv_usec) / 1000000.0;
        double write_speed = (total_bytes / (1024.0 * 1024.0)) / write_time;
        printf("File %d: Write speed: %.2f MB/s (time: %.3f s)",
               file_idx + 1, write_speed, write_time);

        if (enable_verify) {
            if (use_clib) {
                if (!(fp = fopen(file_path, "rb"))) {
                    fprintf(stderr, "Failed to reopen file for verify: %s\n", file_path);
                    goto cleanup_files;
                }
            } else {
                if ((fd = open(file_path, O_RDONLY)) < 0) {
                    fprintf(stderr, "Failed to reopen file for verify: %s\n", file_path);
                    goto cleanup_files;
                }
            }

            size_t read_offset = 0;
            for (size_t i = 0; i < iterations; i++) {
                ssize_t bytes_read = 0;
                if (use_clib) {
                    bytes_read = fread(read_buf, 1, per_bytes, fp);
                } else {
                    bytes_read = read(fd, read_buf, per_bytes);
                }

                if (bytes_read != (ssize_t)per_bytes) {
                    fprintf(stderr, "Read failed at iteration %lu in file %d\n", i, file_idx);
                    if (use_clib) { fclose(fp); fp = NULL; } else { close(fd); fd = -1; }
                    goto cleanup_files;
                }
                
                for (size_t j = 0; j < per_bytes; j++) {
                    unsigned char expected = (unsigned char)((read_offset + j) & 0xFF);
                    if (read_buf[j] != expected) {
                        fprintf(stderr, "Data verification failed in file %d at offset %lu: expected 0x%02x, got 0x%02x\n",
                                file_idx, read_offset + j, expected, read_buf[j]);
                        if (use_clib) { fclose(fp); fp = NULL; } else { close(fd); fd = -1; }
                        goto cleanup_files;
                    }
                }
                read_offset += per_bytes;
            }
            if (use_clib) { fclose(fp); fp = NULL; } else { close(fd); fd = -1; }
            printf(" [verification PASSED]");
        }
        printf("\n");

        if (files_in_batch >= 10) {
            printf("Deleting 10 test files...\n");
            for (int i = 0; i < 10; i++) {
                if (remove(file_list[i]) == 0)
                    printf("  Deleted: %s\n", file_list[i]);
                else
                    fprintf(stderr, "  Failed to delete: %s\n", file_list[i]);
            }
            files_in_batch = 0;
        }
    }

    if (files_in_batch > 0) {
        printf("Deleting remaining %d test files...\n", files_in_batch);
        for (int i = 0; i < files_in_batch; i++) {
            if (remove(file_list[i]) == 0) {
                printf("  Deleted: %s\n", file_list[i]);
            } else {
                fprintf(stderr, "  Failed to delete: %s\n", file_list[i]);
            }
        }
    }

    ret = 0;

cleanup_files:
    if (fp) fclose(fp);
    if (fd >= 0) close(fd);

cleanup_buffers:
    if (use_aligned_buf) {
        if (write_buf) aligned_free(write_buf);
        if (read_buf) aligned_free(read_buf);
    } else {
        if (raw_write_buf) free(raw_write_buf);
        if (raw_read_buf) free(raw_read_buf);
    }

    if (ret != 0 && files_in_batch > 0) {
        for (int i = 0; i < files_in_batch; i++) {
            remove(file_list[i]);
        }
    }
    
    return ret;
}




/**
 * speed_test - Write then read a single file, measure write/read speed and verify with memcmp.
 * use_clib: 0=POSIX, 1=C library. use_aligned_buf: 1=32KB aligned buffers.
 * Returns 0 on success, -1 on error.
 */
int speed_test(char *path, size_t per_bytes, size_t total_bytes, int use_clib, int use_aligned_buf)
{
    FILE *fp = NULL;
    int fd = -1;
    unsigned char *write_buf = NULL;
    unsigned char *read_buf = NULL;
    unsigned char *raw_write_buf = NULL;
    unsigned char *raw_read_buf = NULL;
    int ret = -1;
    int file_created = 0;

    if (!path || per_bytes == 0 || total_bytes == 0 || total_bytes % per_bytes != 0) {
        fprintf(stderr, "Invalid parameters\n");
        goto cleanup;
    }

    if (use_aligned_buf) {
        write_buf = (unsigned char*)aligned_malloc(32 * 1024, per_bytes);
        read_buf = (unsigned char*)aligned_malloc(32 * 1024, per_bytes);
    } else {
        raw_write_buf = (unsigned char*)malloc(per_bytes + 32 * 1024 + 64);
        if (raw_write_buf) write_buf = raw_write_buf + 44;
        
        raw_read_buf = (unsigned char*)malloc(per_bytes + 32 * 1024 + 64);
        if (raw_read_buf) read_buf = raw_read_buf + 44;
    }

    if (!write_buf || !read_buf) {
        fprintf(stderr, "Memory allocation failed\n");
        goto cleanup;
    }

    printf("Buffer Aligned: %s, I/O Mode: %s\n", use_aligned_buf ? "YES" : "NO", use_clib ? "C-Lib" : "POSIX");

    srand((unsigned int)time(NULL));
    for (size_t i = 0; i < per_bytes; i++) {
        write_buf[i] = (unsigned char)(rand() % 256);
    }

    if (use_clib) {
        if (!(fp = fopen(path, "wb+"))) {
            fprintf(stderr, "Failed to open file: %s\n", path);
            goto cleanup;
        }
    } else {
        if ((fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0666)) < 0) {
            fprintf(stderr, "Failed to open file: %s\n", path);
            goto cleanup;
        }
    }
    file_created = 1;

    struct timeval start, end;
    size_t iterations = total_bytes / per_bytes;

    printf("\t%s : total %lu\n", path, total_bytes);

    gettimeofday(&start, NULL);
    for (size_t i = 0; i < iterations; i++) {
        ssize_t written = 0;
        if (use_clib) {
            written = fwrite(write_buf, 1, per_bytes, fp);
        } else {
            written = write(fd, write_buf, per_bytes);
        }
        
        if (written != (ssize_t)per_bytes) {
            fprintf(stderr, "Write failed at iteration %lu\n", i);
            goto cleanup;
        }
    }
    
    if (use_clib) {
        fflush(fp);
        fclose(fp);
        fp = NULL;
    } else {
        fsync(fd);
        close(fd);
        fd = -1;
    }

    if (use_clib) {
        if (!(fp = fopen(path, "rb+"))) {
            fprintf(stderr, "Failed to reopen file: %s\n", path);
            goto cleanup;
        }
    } else {
        if ((fd = open(path, O_RDWR)) < 0) {
            fprintf(stderr, "Failed to reopen file: %s\n", path);
            goto cleanup;
        }
    }

    gettimeofday(&end, NULL);

    double write_time = (end.tv_sec - start.tv_sec) + 
                      (end.tv_usec - start.tv_usec) / 1000000.0;
    double write_speed = (total_bytes / (1024.0 * 1024.0)) / write_time;
    printf("Write speed: %.2f MB/s\n", write_speed);

    if (use_clib) {
        rewind(fp);
    } else {
        lseek(fd, 0, SEEK_SET);
    }

    gettimeofday(&start, NULL);
    for (size_t i = 0; i < iterations; i++) {
        ssize_t read_bytes = 0;
        if (use_clib) {
            read_bytes = fread(read_buf, 1, per_bytes, fp);
        } else {
            read_bytes = read(fd, read_buf, per_bytes);
        }
        
        if (read_bytes != (ssize_t)per_bytes) {
            fprintf(stderr, "Read failed at iteration %lu\n", i);
            goto cleanup;
        }
    }
    gettimeofday(&end, NULL);

    double read_time = (end.tv_sec - start.tv_sec) + 
                     (end.tv_usec - start.tv_usec) / 1000000.0;
    double read_speed = (total_bytes / (1024.0 * 1024.0)) / read_time;
    printf("Read speed: %.2f MB/s\n", read_speed);

    if (use_clib) {
        rewind(fp);
    } else {
        lseek(fd, 0, SEEK_SET);
    }

    for (size_t i = 0; i < iterations; i++) {
        ssize_t read_bytes = 0;
        if (use_clib) {
            read_bytes = fread(read_buf, 1, per_bytes, fp);
        } else {
            read_bytes = read(fd, read_buf, per_bytes);
        }
        
        if (read_bytes != (ssize_t)per_bytes) {
            fprintf(stderr, "Read failed at iteration %lu\n", i);
            goto cleanup;
        }

        if (memcmp(write_buf, read_buf, per_bytes) != 0) {
            fprintf(stderr, "Data verification failed at block %lu\n", i);
            goto cleanup;
        }
    }
    printf("Data verification successfully\n");

    ret = 0;

cleanup:
    if (fp) fclose(fp);
    if (fd >= 0) close(fd);
    
    if (use_aligned_buf) {
        if (write_buf) aligned_free(write_buf);
        if (read_buf) aligned_free(read_buf);
    } else {
        if (raw_write_buf) free(raw_write_buf);
        if (raw_read_buf) free(raw_read_buf);
    }

    if (file_created) {
        if (remove(path) != 0) {
            fprintf(stderr, "Failed to delete test file: %s\n", path);
            if (ret == 0) ret = -1;
        } else {
            printf("Test file %s successfully removed\n", path);
        }
    }

    return ret;
}


static void print_speed_help(void)
{
    fprintf(stderr, "Usage: speed [-t count] [-s size] [-i 0|1] [-a 0|1]\n");
    fprintf(stderr, "  -t <count>: Test count (-1=infinite loop, default)\n");
    fprintf(stderr, "  -s <size>: Test size in bytes, K, M (default: 2M)\n");
    fprintf(stderr, "  -i 0: POSIX I/O (open/read/write) (default)  -i 1: C library I/O\n");
    fprintf(stderr, "  -a 0: Non-aligned buffer (default)  -a 1: 32KB aligned buffer\n");
}

/** Console entry: run speed_test on each device under /media. See print_speed_help for options. */
int storage_device_speed_test(int argc, char **argv)
{
    DIR *dir;
    struct dirent *dp;
    char file_name[512] = { 0 };
    uint32_t magicnum;
    int test_count = -1;
    size_t test_size = 2 * 1024 * 1024;
    int use_clib = 0;   /* default: POSIX I/O (open/read/write) */
    int use_aligned_buf = 0;

    if (has_help_flag(argc, argv)) {
        print_speed_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            test_count = atoi(argv[i + 1]);
            /* -1 or negative = infinite loop; only 0 is invalid */
            if (test_count == 0) {
                fprintf(stderr, "Invalid test count: %s (use -1 for infinite)\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            test_size = parse_size(argv[i + 1]);
            if (test_size == 0) {
                fprintf(stderr, "Invalid size: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_clib = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_clib = 1;
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_aligned_buf = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_aligned_buf = 1;
            i++;
        }
    }

    int loop_count = 0;
    while (test_count < 0 || loop_count < test_count) {
        dir = opendir("/media");
        if (dir == NULL) {
            printf("Error: please plugin U-disk or SD/TF card\n");
            return -1;
        }

        srand((unsigned)time(NULL));
        magicnum = rand() & 0xfffff;

        while ((dp = readdir(dir)) != NULL) {
            if (strcmp(dp->d_name, ".") == 0 || strcmp(dp->d_name, "..") == 0) {
                continue;
            }
            printf("\n\t/media/%s: \n", dp->d_name);
            sprintf(&file_name[0], "/media/%s/hichip-test-%.5lx.bin", dp->d_name, magicnum);

            struct speed_test_params params;
            strncpy(params.path, file_name, sizeof(params.path) - 1);
            params.path[sizeof(params.path) - 1] = '\0';
            params.per_bytes = 16 * 1024;
            params.total_bytes = test_size;
            params.use_clib = use_clib;
            params.use_aligned_buf = use_aligned_buf;

            run_test_in_thread(speed_test_wrapper, &params);
        }

        closedir(dir);

        if (test_count > 0) {
            loop_count++;
            if (loop_count >= test_count) {
                break;
            }
        }
    }

	return 0;
}

static void print_read_speed_help(void)
{
    fprintf(stderr, "Usage: read_speed [-t count] [-s size] [-r] [-i 0|1] [-a 0|1]\n");
    fprintf(stderr, "  -t <count>: Test count (-1=infinite loop, default)\n");
    fprintf(stderr, "  -s <size>: Test size in bytes, K, M (default: 10M)\n");
    fprintf(stderr, "  -r: Enable data verification\n");
    fprintf(stderr, "  -i 0: POSIX I/O (default)  -i 1: C library I/O\n");
    fprintf(stderr, "  -a 0: Non-aligned buffer (default)  -a 1: 32KB aligned buffer\n");
}

/** Console entry: run read_speed_test on each device under /media. */
int storage_device_read_speed_test(int argc, char **argv)
{
    DIR *dir;
    struct dirent *dp;
    char file_name[512] = { 0 };
    uint32_t magicnum;
    int test_count = -1;
    size_t test_size = 10 * 1024 * 1024;
    int enable_verify = 0;
    int use_clib = 0;   /* default: POSIX I/O */
    int use_aligned_buf = 0;

    if (has_help_flag(argc, argv)) {
        print_read_speed_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            test_count = atoi(argv[i + 1]);
            if (test_count <= 0) {
                fprintf(stderr, "Invalid test count: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            test_size = parse_size(argv[i + 1]);
            if (test_size == 0) {
                fprintf(stderr, "Invalid size: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-r") == 0) {
            enable_verify = 1;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_clib = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_clib = 1;
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_aligned_buf = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_aligned_buf = 1;
            i++;
        }
    }

    dir = opendir("/media");
    if (dir == NULL) {
        printf("Error: please plugin U-disk or SD/TF card\n");
        return -1;
    }

    srand((unsigned)time(NULL));
    magicnum = rand() & 0xfffff;

    while ((dp = readdir(dir)) != NULL) {
        if (strcmp(dp->d_name, ".") == 0 || strcmp(dp->d_name, "..") == 0) {
            continue;
        }
        printf("\n\t/media/%s: \n", dp->d_name);
        sprintf(&file_name[0], "/media/%s/hichip-read-test-%.5lx.bin", dp->d_name, magicnum);

        struct read_speed_test_params params;
        strncpy(params.path, file_name, sizeof(params.path) - 1);
        params.path[sizeof(params.path) - 1] = '\0';
        params.per_bytes = 16 * 1024;
        params.total_bytes = test_size;
        params.test_count = test_count;
        params.enable_verify = enable_verify;
        params.use_clib = use_clib;
        params.use_aligned_buf = use_aligned_buf;

        run_test_in_thread(read_speed_test_wrapper, &params);
    }

    closedir(dir);

    return 0;
}

static void print_write_speed_help(void)
{
    fprintf(stderr, "Usage: write_speed [-t count] [-s size] [-r] [-i 0|1] [-a 0|1]\n");
    fprintf(stderr, "  -t <count>: Test count (default: 10)\n");
    fprintf(stderr, "  -s <size>: Test size in bytes, K, M (default: 2M)\n");
    fprintf(stderr, "  -r: Enable data verification\n");
    fprintf(stderr, "  -i 0: POSIX I/O (default)  -i 1: C library I/O\n");
    fprintf(stderr, "  -a 0: Non-aligned buffer (default)  -a 1: 32KB aligned buffer\n");
}

/** Console entry: run write_speed_test on each device under /media. */
int storage_device_write_speed_test(int argc, char **argv)
{
    DIR *dir;
    struct dirent *dp;
    char base_path[512] = { 0 };
    uint32_t magicnum;
    int test_count = 10;
    size_t test_size = 2 * 1024 * 1024;
    int enable_verify = 0;
    int use_clib = 0;   /* default: POSIX I/O */
    int use_aligned_buf = 0;

    if (has_help_flag(argc, argv)) {
        print_write_speed_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            test_count = atoi(argv[i + 1]);
            if (test_count <= 0) {
                fprintf(stderr, "Invalid test count: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            test_size = parse_size(argv[i + 1]);
            if (test_size == 0) {
                fprintf(stderr, "Invalid size: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-r") == 0) {
            enable_verify = 1;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_clib = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_clib = 1;
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_aligned_buf = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_aligned_buf = 1;
            i++;
        }
    }

    dir = opendir("/media");
    if (dir == NULL) {
        printf("Error: please plugin U-disk or SD/TF card\n");
        return -1;
    }

    srand((unsigned)time(NULL));
    magicnum = rand() & 0xfffff;

    while ((dp = readdir(dir)) != NULL) {
        if (strcmp(dp->d_name, ".") == 0 || strcmp(dp->d_name, "..") == 0) {
            continue;
        }
        printf("\n\t/media/%s: \n", dp->d_name);
        sprintf(&base_path[0], "/media/%s", dp->d_name);

        struct write_speed_test_params params;
        strncpy(params.base_path, base_path, sizeof(params.base_path) - 1);
        params.base_path[sizeof(params.base_path) - 1] = '\0';
        params.per_bytes = 16 * 1024;
        params.total_bytes = test_size;
        params.test_count = test_count;
        params.enable_verify = enable_verify;
        params.use_clib = use_clib;
        params.use_aligned_buf = use_aligned_buf;

        run_test_in_thread(write_speed_test_wrapper, &params);
    }

    closedir(dir);

    return 0;
}

/**
 * data_verify_test - Write deterministic data (byte[i]=i&0xFF) to path, read back, verify byte-by-byte.
 * On error reports first error and per-32KB-block stats; can save read data to path-read for comparison.
 * Returns 0 on success, -1 on error.
 */
int data_verify_test(char *path, size_t test_size)
{
    FILE *fp = NULL;
    unsigned char *write_buf = NULL;
    unsigned char *read_buf = NULL;
    size_t *block_errors = NULL;
    int ret = -1;
    int file_created = 0;
    size_t total_errors = 0;

    if (!path || test_size == 0) {
        fprintf(stderr, "Invalid parameters\n");
        return -1;
    }

    write_buf = (unsigned char*)malloc(test_size);
    if (!write_buf) {
        fprintf(stderr, "Memory allocation failed for write buffer\n");
        return -1;
    }

    for (size_t i = 0; i < test_size; i++) {
        write_buf[i] = (unsigned char)(i & 0xFF);
    }

    read_buf = (unsigned char*)malloc(test_size);
    if (!read_buf) {
        fprintf(stderr, "Memory allocation failed for read buffer\n");
        free(write_buf);
        return -1;
    }

    if (!(fp = fopen(path, "wb+"))) {
        fprintf(stderr, "Failed to open file: %s\n", path);
        goto cleanup;
    }
    file_created = 1;

    printf("\t%s : writing %lu bytes\n", path, test_size);

    if (fwrite(write_buf, 1, test_size, fp) != test_size) {
        fprintf(stderr, "Write failed\n");
        goto cleanup;
    }
    fflush(fp);
    fclose(fp);
    fp = NULL;
    if (!(fp = fopen(path, "rb"))) {
        fprintf(stderr, "Failed to reopen file for reading: %s\n", path);
        goto cleanup;
    }

    rewind(fp);

    printf("\t%s : reading and verifying %lu bytes\n", path, test_size);

    if (fread(read_buf, 1, test_size, fp) != test_size) {
        fprintf(stderr, "Read failed\n");
        goto cleanup;
    }

    #define BLOCK_SIZE_32KB (32 * 1024)
    size_t num_blocks = (test_size + BLOCK_SIZE_32KB - 1) / BLOCK_SIZE_32KB;
    block_errors = (size_t*)calloc(num_blocks, sizeof(size_t));
    if (!block_errors) {
        fprintf(stderr, "Memory allocation failed for block error tracking\n");
        goto cleanup;
    }

    size_t first_error_offset = 0;
    unsigned char first_error_expected = 0;
    unsigned char first_error_actual = 0;
    int first_error_found = 0;
    
    for (size_t i = 0; i < test_size; i++) {
        if (read_buf[i] != write_buf[i]) {
            if (!first_error_found) {
                first_error_offset = i;
                first_error_expected = write_buf[i];
                first_error_actual = read_buf[i];
                first_error_found = 1;
            }
            total_errors++;
            size_t block_idx = i / BLOCK_SIZE_32KB;
            if (block_idx < num_blocks) {
                block_errors[block_idx]++;
            }
        }
    }

    if (total_errors == 0) {
        printf("\t%s : Data verification PASSED (0 errors)\n", path);
        ret = 0;
    } else {
        fprintf(stderr, "\n=== Verification Summary ===\n");
        fprintf(stderr, "File: %s\n", path);
        fprintf(stderr, "Total errors: %lu bytes\n", total_errors);
        fprintf(stderr, "Error rate: %.2f%%\n", (total_errors * 100.0) / test_size);
        if (first_error_found) {
            fprintf(stderr, "First error at offset: 0x%lx (%lu)\n", first_error_offset, first_error_offset);
            fprintf(stderr, "Expected value: 0x%02x (%u)\n", first_error_expected, first_error_expected);
            fprintf(stderr, "Actual value:   0x%02x (%u)\n", first_error_actual, first_error_actual);
        }

        fprintf(stderr, "\nError regions (32KB blocks):\n");
        int error_blocks_count = 0;
        for (size_t block_idx = 0; block_idx < num_blocks; block_idx++) {
            if (block_errors[block_idx] > 0) {
                size_t block_start = block_idx * BLOCK_SIZE_32KB;
                size_t block_end = (block_start + BLOCK_SIZE_32KB < test_size) ? 
                                   (block_start + BLOCK_SIZE_32KB) : test_size;
                size_t block_size = block_end - block_start;
                double error_rate = (block_errors[block_idx] * 100.0) / block_size;
                
                fprintf(stderr, "  Block %lu: 0x%06lx - 0x%06lx (%lu bytes): "
                        "%lu errors (%.2f%%)\n",
                        block_idx, block_start, block_end, block_size,
                        block_errors[block_idx], error_rate);
                error_blocks_count++;
            }
        }
        if (error_blocks_count == 0) {
            fprintf(stderr, "  No error blocks found\n");
        } else {
            fprintf(stderr, "  Total error blocks: %d / %lu\n", error_blocks_count, num_blocks);
        }

        char read_data_path[512];
        const char *ext = strrchr(path, '.');
        if (ext) {
            size_t base_len = ext - path;
            strncpy(read_data_path, path, base_len);
            read_data_path[base_len] = '\0';
            strcat(read_data_path, "-read");
            strcat(read_data_path, ext);
        } else {
            snprintf(read_data_path, sizeof(read_data_path), "%s-read", path);
        }

        FILE *read_data_fp = fopen(read_data_path, "wb");
        if (read_data_fp) {
            if (fwrite(read_buf, 1, test_size, read_data_fp) == test_size) {
                fflush(read_data_fp);
                fclose(read_data_fp);
                read_data_fp = NULL;
                if ((read_data_fp = fopen(read_data_path, "rb"))) {
                    fclose(read_data_fp);
                    fprintf(stderr, "Read data saved to: %s (for PC comparison)\n", read_data_path);
                } else {
                    fprintf(stderr, "Warning: Failed to verify read data file: %s\n", read_data_path);
                }
            } else {
                fprintf(stderr, "Failed to write read data to: %s\n", read_data_path);
                fclose(read_data_fp);
            }
        } else {
            fprintf(stderr, "Failed to create read data file: %s\n", read_data_path);
        }

        ret = -1;
    }

cleanup:
    if (fp) fclose(fp);
    free(write_buf);
    free(read_buf);
    free(block_errors);

    if (file_created && total_errors == 0) {
        if (remove(path) != 0) {
            fprintf(stderr, "Failed to delete test file: %s\n", path);
        } else {
            printf("\t%s : Test file removed\n", path);
        }
    } else if (file_created && total_errors > 0) {
        fprintf(stderr, "\t%s : Test file kept for debugging (verification failed)\n", path);
    }

    return ret;
}

static void print_data_verify_help(void)
{
    fprintf(stderr, "Usage: data_verify [-t count] [-s size]\n");
    fprintf(stderr, "  Write data to file, read back and verify (byte-by-byte comparison)\n");
    fprintf(stderr, "  -t <count>: Test rounds (default: 1)\n");
    fprintf(stderr, "  -s <size>: Test size in bytes, K, M (default: 2M)\n");
}

/** Console entry: run data_verify_test on each device under /media for test_count rounds. */
int storage_device_data_verify_test(int argc, char **argv)
{
    DIR *dir;
    struct dirent *dp;
    char file_name[512] = { 0 };
    uint32_t magicnum;
    int test_count = 1;
    size_t test_size = 2 * 1024 * 1024;

    if (has_help_flag(argc, argv)) {
        print_data_verify_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            test_count = atoi(argv[i + 1]);
            if (test_count <= 0) {
                fprintf(stderr, "Invalid test count: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            test_size = parse_size(argv[i + 1]);
            if (test_size == 0) {
                fprintf(stderr, "Invalid size: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        }
    }

    printf("=== Data Verification Test ===\n");
    printf("Test size: %lu bytes (%.2f MB)\n", test_size, test_size / (1024.0 * 1024.0));
    printf("Test rounds: %d\n\n", test_count);

    for (int round = 0; round < test_count; round++) {
        if (test_count > 1) {
            printf("\n=== Round %d/%d ===\n", round + 1, test_count);
        }

        dir = opendir("/media");
        if (dir == NULL) {
            printf("Error: please plugin U-disk or SD/TF card\n");
            return -1;
        }

        srand((unsigned)time(NULL));
        magicnum = rand() & 0xfffff;

        int device_count = 0;
        int failed_count = 0;

        while ((dp = readdir(dir)) != NULL) {
            if (strcmp(dp->d_name, ".") == 0 || strcmp(dp->d_name, "..") == 0) {
                continue;
            }
            
            device_count++;
            printf("\n/media/%s:\n", dp->d_name);
            sprintf(&file_name[0], "/media/%s/hichip-verify-test-%.5lx.bin", dp->d_name, magicnum);

            struct data_verify_test_params params;
            strncpy(params.path, file_name, sizeof(params.path) - 1);
            params.path[sizeof(params.path) - 1] = '\0';
            params.test_size = test_size;
            
            if (run_test_in_thread(data_verify_test_wrapper, &params) != 0) {
                failed_count++;
                fprintf(stderr, "\nData verification failed, stopping test\n");
                closedir(dir);
                return -1;
            }
        }

        closedir(dir);

        if (device_count == 0) {
            printf("No storage devices found in /media\n");
            return -1;
        }

        printf("\n=== Round %d/%d Summary ===\n", round + 1, test_count);
        printf("Devices tested: %d\n", device_count);
        printf("All devices passed verification\n");
    }

    printf("\n=== Overall Test Summary ===\n");
    printf("Total rounds: %d\n", test_count);
    printf("All tests PASSED\n");

    return 0;
}


#define IS_BLOCK_USED(blocks, block_idx) \
    ((blocks) && ((blocks)[(block_idx) / 8] & (1 << ((block_idx) % 8))))

#define MARK_BLOCK_USED(blocks, block_idx) \
    do { \
        if (blocks) \
            (blocks)[(block_idx) / 8] |= (1 << ((block_idx) % 8)); \
    } while (0)

static size_t find_unused_block(unsigned char *used_blocks, size_t max_block_idx, size_t start_block)
{
    size_t search_range = max_block_idx + 1;
    for (size_t i = 0; i < search_range; i++) {
        size_t block_idx = (start_block + i) % search_range;
        if (!IS_BLOCK_USED(used_blocks, block_idx))
            return block_idx;
    }
    return (start_block + (rand() % search_range)) % search_range;
}

/**
 * random_offset_read_test - Read at random or fixed offset(s) from file and verify (expected: byte[i] = (offset+i)&0xFF).
 * fixed_offset < 0: random offsets; fixed_offset >= 0: use that offset. use_clib: 0=POSIX, 1=C lib.
 * use_aligned_buf: 1=32KB aligned buffer. skip_verify: 1=skip verification. Returns 0 on success, -1 on error.
 */
int random_offset_read_test(char *file_path, size_t file_size, int test_count, int use_clib, int use_aligned_buf, long long fixed_offset, int skip_verify)
{
    int fd = -1;
    FILE *fp = NULL;
    unsigned char *read_buf = NULL;
    unsigned char *raw_buf = NULL;
    int ret = 0;
    #define RANDOM_BLOCK_SIZE_32KB (4 * 1024)

    if (use_clib) {
        fp = fopen(file_path, "rb");
        if (!fp) {
        fprintf(stderr, "Failed to open file: %s\n", file_path);
        return -1;
    }
    } else {
        fd = open(file_path, O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "Failed to open file: %s\n", file_path);
            return -1;
        }
    }

    const size_t alignment = 32 * 1024;
    if (use_aligned_buf) {
        read_buf = (unsigned char *)aligned_malloc(alignment, RANDOM_BLOCK_SIZE_32KB);
    } else {
        raw_buf = (unsigned char *)malloc(RANDOM_BLOCK_SIZE_32KB + alignment + 64);
        if (raw_buf)
            read_buf = raw_buf + 44;
    }

    if (!read_buf) {
        fprintf(stderr, "Memory allocation failed for read buffer\n");
        if (use_clib) {
            if (fp) fclose(fp);
        } else {
            if (fd >= 0) close(fd);
        }
        if (raw_buf) free(raw_buf);
        return -1;
    }

    printf("=== Random Offset Read Test ===\n");
    printf("File: %s\n", file_path);
    printf("File size: %lu bytes (%.2f MB)\n", (unsigned long)file_size, file_size / (1024.0 * 1024.0));
    printf("Test count: %d\n", test_count);
    printf("Read size: %d bytes (32KB per read)\n", RANDOM_BLOCK_SIZE_32KB);
    printf("I/O mode: %s\n", use_clib ? "C library (fopen/fread/fseek)" : "POSIX (open/read/lseek)");
    printf("Buffer alignment: %d\n", (int)((uintptr_t)read_buf & 0x1F));
    printf("Is 32KB aligned: %s\n", (((uintptr_t)read_buf & 0x7FFF) == 0) ? "YES" : "NO");
    if (fixed_offset >= 0) {
        printf("Fixed offset: %lld (0x%llx)\n", fixed_offset, (unsigned long long)fixed_offset);
        printf("Offset alignment: %s (sector offset: %lld)\n",
               (fixed_offset % 512 == 0) ? "SECTOR ALIGNED" : "NON-ALIGNED",
               fixed_offset % 512);
    } else {
        printf("Offset mode: RANDOM\n");
    }
    printf("\n");

    size_t total_blocks = (file_size + RANDOM_BLOCK_SIZE_32KB - 1) / RANDOM_BLOCK_SIZE_32KB;

    unsigned char *used_blocks = NULL;
    size_t used_blocks_size = (total_blocks + 7) / 8;
    used_blocks = (unsigned char*)calloc(used_blocks_size, 1);

    int total_errors = 0;
    int failed_tests = 0;
    size_t read_size = RANDOM_BLOCK_SIZE_32KB;

    size_t max_offset = (file_size > read_size) ? (file_size - read_size) : 0;
    if (max_offset == 0) {
        fprintf(stderr, "File too small for read size %lu\n", (unsigned long)read_size);
        ret = -1;
        goto cleanup;
    }

    for (int test_idx = 0; test_idx < test_count; test_idx++) {
        size_t offset;

        if (fixed_offset >= 0) {
            offset = (size_t)fixed_offset;
            if (offset > max_offset) {
                offset = max_offset;
            }
        } else {
            size_t max_block_idx = (max_offset / RANDOM_BLOCK_SIZE_32KB);
            if (max_block_idx >= total_blocks)
                max_block_idx = total_blocks - 1;

            size_t start_block_idx;
            if (used_blocks) {
                start_block_idx = find_unused_block(used_blocks, max_block_idx, rand() % (max_block_idx + 1));
                if (start_block_idx < total_blocks)
                    MARK_BLOCK_USED(used_blocks, start_block_idx);
            } else {
                start_block_idx = rand() % (max_block_idx + 1);
            }

            size_t block_start_offset = start_block_idx * RANDOM_BLOCK_SIZE_32KB;
            size_t block_end_offset = (start_block_idx + 1) * RANDOM_BLOCK_SIZE_32KB;

            if (block_end_offset > file_size) {
                block_end_offset = file_size;
            }
            if (block_end_offset > max_offset + 1) {
                block_end_offset = max_offset + 1;
            }

            size_t offset_range;
            if (block_end_offset > block_start_offset + read_size)
                offset_range = block_end_offset - block_start_offset - read_size + 1;
            else
                offset_range = (max_offset > block_start_offset) ? (max_offset - block_start_offset + 1) : 1;

            offset = block_start_offset + (rand() % offset_range);

            if (offset + read_size > file_size)
                offset = file_size - read_size;
        }

        printf("Test %d/%d: offset=0x%lx (%lu), size=%lu bytes (32KB)\n",
               test_idx + 1, test_count, (unsigned long)offset, (unsigned long)offset, (unsigned long)read_size);

        ssize_t bytes_read = -1;
        if (use_clib) {
            if (fseek(fp, offset, SEEK_SET) < 0) {
                fprintf(stderr, "  Failed to seek to offset 0x%lx\n", (unsigned long)offset);
                failed_tests++;
                continue;
            }
            bytes_read = fread(read_buf, 1, read_size, fp);
        } else {
            off_t seek_result = lseek(fd, offset, SEEK_SET);
            if (seek_result < 0) {
                fprintf(stderr, "  Failed to seek to offset 0x%lx\n", (unsigned long)offset);
                failed_tests++;
                continue;
            }
            bytes_read = read(fd, read_buf, read_size);
        }

        if (bytes_read != (ssize_t)read_size) {
            fprintf(stderr, "  Failed to read %lu bytes, only read %ld bytes\n",
                    (unsigned long)read_size, (long)bytes_read);
            failed_tests++;
            continue;
        }

        if (skip_verify) {
            printf("  Result: READ OK (verification skipped)\n");
            continue;
        }

        int test_errors = 0;
        size_t first_error_in_test = 0;
        unsigned char first_error_expected = 0;
        unsigned char first_error_actual = 0;
        int first_error_found = 0;
        
        for (size_t i = 0; i < read_size; i++) {
            unsigned char expected = (offset + i) & 0xFF;
            if (read_buf[i] != expected) {
                if (!first_error_found) {
                    first_error_in_test = i;
                    first_error_expected = expected;
                    first_error_actual = read_buf[i];
                    first_error_found = 1;
                }
                test_errors++;
            }
        }
        
        if (test_errors == 0) {
            printf("  Result: PASSED (0 errors)\n");
        } else {
            fprintf(stderr, "  Result: FAILED (%d errors, %.2f%%)\n", 
                    test_errors, (test_errors * 100.0) / read_size);
            fprintf(stderr, "  First error at relative offset 0x%lx: expected 0x%02x, got 0x%02x\n",
                    (unsigned long)first_error_in_test, first_error_expected, first_error_actual);
            fprintf(stderr, "  Absolute offset: 0x%lx\n", (unsigned long)(offset + first_error_in_test));
            total_errors += test_errors;
            failed_tests++;
            ret = -1;
        }
    }

    size_t used_blocks_count = 0;
    if (used_blocks && fixed_offset < 0) {
        for (size_t i = 0; i < total_blocks; i++) {
            if (IS_BLOCK_USED(used_blocks, i)) {
                used_blocks_count++;
            }
        }
    }

    printf("\n=== Test Summary ===\n");
    printf("Total tests: %d\n", test_count);
    printf("Passed tests: %d\n", test_count - failed_tests);
    printf("Failed tests: %d\n", failed_tests);
    if (total_errors > 0) {
        printf("Total errors: %d bytes\n", total_errors);
    }
    if (fixed_offset < 0) {
        printf("Total 32KB blocks in file: %lu\n", (unsigned long)total_blocks);
    printf("Different 32KB blocks tested: %lu (%.2f%%)\n",
               (unsigned long)used_blocks_count, (used_blocks_count * 100.0) / total_blocks);
    }

cleanup:
    if (use_clib) {
        if (fp) fclose(fp);
        if (use_aligned_buf) {
            if (read_buf) aligned_free(read_buf);
        } else {
            if (raw_buf) free(raw_buf);
        }
    } else {
        if (fd >= 0) close(fd);
        if (use_aligned_buf) {
            if (read_buf) aligned_free(read_buf);
        } else {
            if (raw_buf) free(raw_buf);
        }
    }
    if (used_blocks) free(used_blocks);

    return ret;
}

static void print_random_read_help(void)
{
    fprintf(stderr, "Usage: random_read -F <file_path> [-t count] [-i 0|1] [-a 0|1] [-s offset] [-v]\n");
    fprintf(stderr, "  Read data at random/fixed offset from file and verify byte-by-byte.\n");
    fprintf(stderr, "  Expected file content: byte[i] = (i & 0xFF), i.e. 0,1,2,... from offset 0\n");
    fprintf(stderr, "  -F <file_path>: Input file path (required)\n");
    fprintf(stderr, "  -t <count>: Test count (default: 10)\n");
    fprintf(stderr, "  -i 0: POSIX I/O (default)  -i 1: C library I/O\n");
    fprintf(stderr, "  -a 1: 32KB aligned buffer (default)  -a 0: Non-aligned buffer\n");
    fprintf(stderr, "  -s <offset>: Fixed offset (default: random)\n");
    fprintf(stderr, "  -v: Read only, skip data verification\n");
    fprintf(stderr, "\nE1~E5 examples:\n");
    fprintf(stderr, "  random_read -F file -s 1081344 -i 0 -a 1  # E1: aligned + POSIX + aligned buf\n");
    fprintf(stderr, "  random_read -F file -s 1081388 -i 0 -a 1  # E2: non-aligned + POSIX + aligned (bug)\n");
    fprintf(stderr, "  random_read -F file -s 1081388 -i 1 -a 0  # E4: non-aligned + C lib + malloc\n");
    fprintf(stderr, "  random_read -F file -s 1081388 -i 0 -a 0  # E5: non-aligned + POSIX + non-aligned\n");
}

/** Console entry: run random_offset_read_test. Requires -F <file_path>. */
int storage_device_random_offset_read_test(int argc, char **argv)
{
    char *file_path = NULL;
    int test_count = 10;
    int use_clib = 0;
    int use_aligned_buf = 1;
    long long fixed_offset = -1;
    int skip_verify = 0;

    if (has_help_flag(argc, argv)) {
        print_random_read_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-F") == 0 && i + 1 < argc) {
            file_path = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            test_count = atoi(argv[i + 1]);
            if (test_count <= 0) {
                fprintf(stderr, "Invalid test count: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) {
                use_clib = 0;
            } else if (strcmp(argv[i + 1], "1") == 0) {
                use_clib = 1;
            }
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_aligned_buf = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_aligned_buf = 1;
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            fixed_offset = atoll(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "-v") == 0) {
            skip_verify = 1;
        }
    }

    if (!file_path) {
        fprintf(stderr, "Error: -F parameter is required\n");
        print_random_read_help();
        return -1;
    }

    struct stat st;
    if (stat(file_path, &st) < 0) {
        fprintf(stderr, "Failed to get file size: %s\n", file_path);
        return -1;
    }
    size_t file_size = (size_t)st.st_size;
    
    if (file_size == 0) {
        fprintf(stderr, "File is empty: %s\n", file_path);
        return -1;
    }

    struct random_offset_read_test_params params;
    memset(&params, 0, sizeof(params));
    strncpy(params.file_path, file_path, sizeof(params.file_path) - 1);
    params.file_path[sizeof(params.file_path) - 1] = '\0';
    params.file_size = file_size;
    params.test_count = test_count;
    params.use_clib = use_clib;
    params.use_aligned_buf = use_aligned_buf;
    params.fixed_offset = fixed_offset;
    params.skip_verify = skip_verify;

    return run_test_in_thread(random_offset_read_test_wrapper, &params);
}

static void print_pressure_help(void)
{
    fprintf(stderr, "Usage: pressure [-h] [-t count] [-s size] [-n max_files] [-i 0|1] [-a 0|1]\n");
    fprintf(stderr, "  Fill storage with multiple files of given size,\n");
    fprintf(stderr, "  then read all files back and delete them, repeat.\n");
    fprintf(stderr, "  -t <count>: Test rounds per device (-1=infinite, default)\n");
    fprintf(stderr, "  -s <size>: Per-file size in bytes, K, M (default: 5M)\n");
    fprintf(stderr, "  -n <max_files>: Max files per round (<=0 means unlimited)\n");
    fprintf(stderr, "  -i 0: POSIX I/O (open/read/write/lseek) (default)\n");
    fprintf(stderr, "  -i 1: C library I/O (fopen/fread/fwrite/fseek)\n");
    fprintf(stderr, "  -a 0: Non-aligned buffer (default)\n");
    fprintf(stderr, "  -a 1: 32KB aligned buffer\n");
}

static int pressure_one_device(const char *base_path, size_t file_size,
                               int use_clib, int use_aligned_buf,
                               int rounds, int max_files);

struct pressure_test_params {
    int test_rounds;
    size_t file_size;
    int use_clib;
    int use_aligned_buf;
    int max_files;
};

static int pressure_test_wrapper(void *arg)
{
    struct pressure_test_params *params = (struct pressure_test_params *)arg;
    DIR *dir;
    struct dirent *dp;
    char base_path[512] = { 0 };

    if (!params) {
        fprintf(stderr, "pressure: invalid params\n");
        return -1;
    }

    dir = opendir("/media");
    if (dir == NULL) {
        printf("Error: please plugin U-disk or SD/TF card\n");
        return -1;
    }

    while ((dp = readdir(dir)) != NULL) {
        if (strcmp(dp->d_name, ".") == 0 || strcmp(dp->d_name, "..") == 0) {
            continue;
        }

        printf("\n\t/media/%s:\n", dp->d_name);
        snprintf(base_path, sizeof(base_path), "/media/%s", dp->d_name);

        pressure_one_device(base_path, params->file_size, params->use_clib,
                            params->use_aligned_buf, params->test_rounds,
                            params->max_files);
    }

    closedir(dir);
    return 0;
}

static int pressure_one_device(const char *base_path, size_t file_size,
                               int use_clib, int use_aligned_buf,
                               int rounds, int max_files)
{
    const size_t per_bytes = 256 * 1024;
    unsigned char *buf = NULL;
    unsigned char *raw_buf = NULL;
    char **file_list = NULL;
    int file_cap = 0;
    int file_cnt = 0;
    int ret = -1;

    if (!base_path || file_size == 0 || per_bytes == 0) {
        fprintf(stderr, "pressure: invalid parameters\n");
        return -1;
    }

    if (use_aligned_buf) {
        buf = (unsigned char *)aligned_malloc(32 * 1024, per_bytes);
    } else {
        raw_buf = (unsigned char *)malloc(per_bytes + 32 * 1024 + 64);
        if (raw_buf)
            buf = raw_buf + 44;
    }
    if (!buf) {
        fprintf(stderr, "pressure: failed to allocate IO buffer\n");
        goto out;
    }

    srand((unsigned int)time(NULL));
    for (size_t i = 0; i < per_bytes; i++) {
        buf[i] = (unsigned char)(rand() % 256);
    }

    int round = 0;

    while (rounds < 0 || round < rounds) {
        file_cnt = 0;

        uint32_t magicnum = generate_random_u32();

        printf("\n[pressure] %s: round %d start, file size %lu bytes (%.2f MB)\n",
               base_path, round + 1, (unsigned long)file_size,
               file_size / (1024.0 * 1024.0));

        while (1) {
            char path[512];
            int fd = -1;
            FILE *fp = NULL;
            int disk_full = 0;
            size_t written = 0;
            int idx = file_cnt;

            if (max_files > 0 && idx >= max_files) {
                printf("[pressure] reached max_files (%d) on %s\n",
                       max_files, base_path);
                break;
            }

            snprintf(path, sizeof(path), "%s/hichip-pressure-%08" PRIx32 "-%d.bin",
                     base_path, magicnum, idx);

            if (use_clib) {
                fp = fopen(path, "wb");
                if (!fp) {
                    if (errno == ENOSPC) {
                        disk_full = 1;
                    } else {
                        fprintf(stderr, "pressure: open file failed: %s (%s)\n",
                                path, strerror(errno));
                    }
                    break;
                }
            } else {
                fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                if (fd < 0) {
                    if (errno == ENOSPC) {
                        disk_full = 1;
                    } else {
                        fprintf(stderr, "pressure: open file failed: %s (%s)\n",
                                path, strerror(errno));
                    }
                    break;
                }
            }

            if (file_cnt >= file_cap) {
                int old_cap = file_cap;
                int new_cap = (file_cap == 0) ? 16 : file_cap * 2;
                char **new_list = (char **)realloc(file_list, new_cap * sizeof(char *));
                if (!new_list) {
                    fprintf(stderr, "pressure: realloc file list failed\n");
                    if (use_clib)
                        fclose(fp);
                    else
                        close(fd);
                    remove(path);
                    goto out;
                }
                file_list = new_list;
                file_cap = new_cap;

                if (file_cap > old_cap) {
                    memset(&file_list[old_cap], 0, (size_t)(file_cap - old_cap) * sizeof(char *));
                }
            }

            file_list[file_cnt] = (char *)malloc(strlen(path) + 1);
            if (!file_list[file_cnt]) {
                fprintf(stderr, "pressure: alloc filename failed\n");
                if (use_clib)
                    fclose(fp);
                else
                    close(fd);
                remove(path);
                goto out;
            }
            strcpy(file_list[file_cnt], path);
            file_cnt++;

            printf("[pressure] writing file #%d: %s\n", idx, path);

            struct timeval w_start, w_end;
            gettimeofday(&w_start, NULL);

            while (written < file_size) {
                size_t remain = file_size - written;
                size_t chunk = (remain > per_bytes) ? per_bytes : remain;
                ssize_t n = 0;

                if (use_clib) {
                    n = fwrite(buf, 1, chunk, fp);
                    if (n <= 0) {
                        if (ferror(fp) && errno == ENOSPC) {
                            disk_full = 1;
                        } else {
                            fprintf(stderr, "pressure: fwrite failed on %s\n", path);
                        }
                        break;
                    }
                } else {
                    n = write(fd, buf, chunk);
                    if (n <= 0) {
                        if (errno == ENOSPC) {
                            disk_full = 1;
                        } else {
                            fprintf(stderr, "pressure: write failed on %s (%s)\n",
                                    path, strerror(errno));
                        }
                        break;
                    }
                }

                written += (size_t)n;
                double percent = (written * 100.0) / file_size;
                printf("\r[pressure] WRITE %s: %.1f%% (%lu/%lu bytes)",
                       path, percent, (unsigned long)written, (unsigned long)file_size);
                fflush(stdout);
            }
            printf("\n");

            gettimeofday(&w_end, NULL);
            double w_time = (w_end.tv_sec - w_start.tv_sec) +
                            (w_end.tv_usec - w_start.tv_usec) / 1000000.0;
            if (w_time > 0.0) {
                double w_speed = (written / (1024.0 * 1024.0)) / w_time;
                printf("[pressure] WRITE done #%d: %.2f MB/s (time: %.3f s, bytes: %lu)\n",
                       idx, w_speed, w_time, (unsigned long)written);
            } else {
                printf("[pressure] WRITE done #%d: time too small (bytes: %lu)\n",
                       idx, (unsigned long)written);
            }

            if (use_clib) {
                fflush(fp);
                fclose(fp);
            } else {
                fsync(fd);
                close(fd);
            }

            struct statfs sfs_file;
            if (statfs(base_path, &sfs_file) == 0) {
                unsigned long long free_bytes =
                    (unsigned long long)sfs_file.f_bsize *
                    (unsigned long long)sfs_file.f_bavail;
                unsigned long long total_bytes =
                    (unsigned long long)sfs_file.f_bsize *
                    (unsigned long long)sfs_file.f_blocks;
                double free_mb = free_bytes / (1024.0 * 1024.0);
                double total_mb = total_bytes / (1024.0 * 1024.0);
                printf("[pressure] after file #%d written, %s free: %.2f MB / total: %.2f MB\n",
                       idx, base_path, free_mb, total_mb);
            } else {
                printf("[pressure] after file #%d written on %s (statfs failed: %s)\n",
                       idx, base_path, strerror(errno));
            }

            if (written < file_size) {
                printf("[pressure] stop writing files on %s (disk full or error)\n", base_path);
                break;
            }
        }

        if (file_cnt == 0) {
            printf("[pressure] no file created on %s (disk full or error)\n", base_path);
            break;
        }

        printf("[pressure] start reading %d files on %s\n", file_cnt, base_path);

        for (int i = 0; i < file_cnt; i++) {
            const char *path = file_list[i];
            int fd = -1;
            FILE *fp = NULL;
            size_t total_read = 0;

            if (use_clib) {
                fp = fopen(path, "rb");
                if (!fp) {
                    fprintf(stderr, "pressure: fopen for read failed: %s (%s)\n",
                            path, strerror(errno));
                    continue;
                }
            } else {
                fd = open(path, O_RDONLY);
                if (fd < 0) {
                    fprintf(stderr, "pressure: open for read failed: %s (%s)\n",
                            path, strerror(errno));
                    continue;
                }
            }

            printf("[pressure] reading file #%d: %s\n", i, path);

            struct timeval r_start, r_end;
            gettimeofday(&r_start, NULL);

            while (1) {
                ssize_t n = 0;
                if (use_clib) {
                    n = fread(buf, 1, per_bytes, fp);
                } else {
                    n = read(fd, buf, per_bytes);
                }

                if (n < 0) {
                    fprintf(stderr, "pressure: read error on %s (%s)\n",
                            path, strerror(errno));
                    break;
                }
                if (n == 0) {
                    break;
                }

                total_read += (size_t)n;
                double percent = (file_size > 0) ?
                                 ((total_read * 100.0) / file_size) : 0.0;
                printf("\r[pressure] READ  %s: %.1f%% (%lu bytes)",
                       path, percent, (unsigned long)total_read);
                fflush(stdout);
            }
            printf("\n");

            gettimeofday(&r_end, NULL);
            double r_time = (r_end.tv_sec - r_start.tv_sec) +
                            (r_end.tv_usec - r_start.tv_usec) / 1000000.0;
            if (r_time > 0.0) {
                double r_speed = (total_read / (1024.0 * 1024.0)) / r_time;
                printf("[pressure] READ  done #%d: %.2f MB/s (time: %.3f s, bytes: %lu)\n",
                       i, r_speed, r_time, (unsigned long)total_read);
            } else {
                printf("[pressure] READ  done #%d: time too small (bytes: %lu)\n",
                       i, (unsigned long)total_read);
            }

            if (use_clib)
                fclose(fp);
            else
                close(fd);
        }

        printf("[pressure] deleting %d files on %s\n", file_cnt, base_path);
        for (int i = 0; i < file_cnt; i++) {
            if (file_list[i]) {
                if (remove(file_list[i]) == 0) {
                    printf("  deleted: %s\n", file_list[i]);
                } else {
                    fprintf(stderr, "  failed to delete: %s (%s)\n",
                            file_list[i], strerror(errno));
                }
                free(file_list[i]);
                file_list[i] = NULL;
            }
        }
        file_cnt = 0;

        struct statfs sfs;
        if (statfs(base_path, &sfs) == 0) {
            unsigned long long free_bytes =
                (unsigned long long)sfs.f_bsize * (unsigned long long)sfs.f_bavail;
            double free_mb = free_bytes / (1024.0 * 1024.0);
            printf("[pressure] round %d finished on %s, free space: %.2f MB\n",
                   round + 1, base_path, free_mb);
        } else {
            printf("[pressure] round %d finished on %s (statfs failed: %s)\n",
                   round + 1, base_path, strerror(errno));
        }

        round++;
        if (rounds > 0 && round >= rounds)
            break;
    }

    ret = 0;

out:
    if (file_list) {
        for (int i = 0; i < file_cap; i++) {
            if (file_list[i])
                free(file_list[i]);
        }
        free(file_list);
    }
    if (use_aligned_buf) {
        if (buf)
            aligned_free(buf);
    } else {
        if (raw_buf)
            free(raw_buf);
    }

    return ret;
}

int storage_device_pressure_test(int argc, char **argv)
{
    struct pressure_test_params params;

    memset(&params, 0, sizeof(params));
    params.test_rounds = -1;
    params.file_size = 5 * 1024 * 1024;
    params.use_clib = 0;
    params.use_aligned_buf = 0;
    params.max_files = -1;

    if (has_help_flag(argc, argv)) {
        print_pressure_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            params.test_rounds = atoi(argv[i + 1]);
            if (params.test_rounds == 0) {
                fprintf(stderr, "pressure: invalid test count: %s (use -1 for infinite)\n",
                        argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            params.file_size = parse_size(argv[i + 1]);
            if (params.file_size == 0) {
                fprintf(stderr, "pressure: invalid size: %s\n", argv[i + 1]);
                return -1;
            }
            i++;
        } else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            params.max_files = atoi(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) params.use_clib = 0;
            else if (strcmp(argv[i + 1], "1") == 0) params.use_clib = 1;
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) params.use_aligned_buf = 0;
            else if (strcmp(argv[i + 1], "1") == 0) params.use_aligned_buf = 1;
            i++;
        }
    }
    return run_test_in_thread(pressure_test_wrapper, &params);
}

/** Allocate size bytes with alignment (must be power of 2). Returns aligned pointer or NULL. */
static void *aligned_malloc(size_t alignment, size_t size)
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        return NULL;
    }

    size_t total_size = size + alignment - 1 + sizeof(void *);
    void *raw_ptr = malloc(total_size);
    if (!raw_ptr)
        return NULL;

    uintptr_t raw_addr = (uintptr_t)raw_ptr + sizeof(void *);
    uintptr_t aligned_addr = (raw_addr + alignment - 1) & ~(alignment - 1);

    void **ptr_save = (void **)(aligned_addr - sizeof(void *));
    *ptr_save = raw_ptr;

    return (void *)aligned_addr;
}

/** Free buffer allocated with aligned_malloc. */
static void aligned_free(void *aligned_ptr)
{
    if (!aligned_ptr)
        return;

    void **ptr_save = (void **)((uintptr_t)aligned_ptr - sizeof(void *));
    void *raw_ptr = *ptr_save;
    free(raw_ptr);
}


/**
 * udisk_bug_test - Seek to position (default 1081388), read to EOF; optionally write to output_path and verify.
 * use_clib: 0=POSIX, 1=C library. use_aligned_buf: 1=32KB aligned buffer. skip_verify: 1=skip verification.
 * Expected file content: byte[i] = (i & 0xFF). Returns 0 on success, -1 on error.
 */
int udisk_bug_test(char *file_path, char *output_path, int use_clib, long long seek_pos, int use_aligned_buf, int skip_verify)
{
    int fd = -1;
    FILE *fp = NULL;
    int out_fd = -1;
    FILE *out_fp = NULL;
    unsigned char *read_buf = NULL;
    unsigned char *raw_buf = NULL;
    int ret = -1;
    const size_t read_size = 32 * 1024;

    if (seek_pos < 0) {
        seek_pos = 1081388;
    }

    if (!file_path) {
        fprintf(stderr, "Invalid parameters: file path is NULL\n");
        return -1;
    }

    printf("=== UDisk Bug Test ===\n");
    printf("File: %s\n", file_path);
    printf("I/O mode: %s\n", use_clib ? "C library (fopen/fread/fseek)" : "POSIX (open/read/lseek)");
    printf("Seek position: %lld (0x%llx)\n", seek_pos, (unsigned long long)seek_pos);
    printf("Read size: %u bytes (32KB)\n", (unsigned int)read_size);
    if (output_path && output_path[0] != '\0') {
        printf("Output file: %s\n", output_path);
    }
    printf("\n");

    if (use_clib) {
        fp = fopen(file_path, "rb");
        if (!fp) {
            fprintf(stderr, "Failed to open file: %s\n", file_path);
            return -1;
        }
    } else {
        fd = open(file_path, O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "Failed to open file: %s\n", file_path);
            return -1;
        }
    }

    if (output_path && output_path[0] != '\0') {
        if (use_clib) {
            out_fp = fopen(output_path, "wb");
            if (!out_fp) {
                fprintf(stderr, "Failed to open output file: %s\n", output_path);
                goto cleanup;
            }
        } else {
            out_fd = open(output_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (out_fd < 0) {
                fprintf(stderr, "Failed to open output file: %s\n", output_path);
                goto cleanup;
            }
        }
    }

    if (use_clib) {
        read_buf = (unsigned char *)malloc(read_size);
    } else {
        if (use_aligned_buf) {
            read_buf = (unsigned char *)aligned_malloc(32 * 1024, read_size);
        } else {
            raw_buf = (unsigned char *)malloc(read_size + 32 * 1024 + 64);
            if (raw_buf)
                read_buf = raw_buf + 44;
        }
    }
    if (!read_buf) {
        fprintf(stderr, "Memory allocation failed for read buffer\n");
        goto cleanup;
    }

    if (!use_clib) {
        printf("Buffer address: %p\n", (void *)read_buf);
        printf("Buffer alignment: %d\n", (int)((uintptr_t)read_buf & 0x1F));
        printf("Is 32KB aligned: %s\n", (((uintptr_t)read_buf & 0x7FFF) == 0) ? "YES" : "NO");
    }
    printf("\n");

    printf("=== Phase: Seeking to position %lld ===\n", seek_pos);
    if (use_clib) {
        if (fseek(fp, seek_pos, SEEK_SET) != 0) {
            fprintf(stderr, "Failed to seek to position %lld\n", seek_pos);
            goto cleanup;
        }
    } else {
        off_t seek_result = lseek(fd, seek_pos, SEEK_SET);
        if (seek_result < 0) {
            fprintf(stderr, "Failed to seek to position %lld: %s\n", seek_pos, strerror(errno));
            goto cleanup;
        }
        if (seek_result != seek_pos) {
            fprintf(stderr, "Seek position mismatch: expected %lld, got %lld\n",seek_pos, (long long)seek_result);
            goto cleanup;
        }
    }
    printf("Seek to position %lld: OK\n\n", seek_pos);

    printf("=== Phase: Reading from position %lld until EOF ===\n", seek_pos);
    size_t current_offset = (size_t)seek_pos;
    int block_count = 0;
    int failed_blocks = 0;

    struct timeval start, end;
    if (skip_verify) {
        gettimeofday(&start, NULL);
    }

    while (1) {
        ssize_t bytes_read;
        size_t bytes_read_size_t;

        if (use_clib) {
            bytes_read_size_t = fread(read_buf, 1, read_size, fp);
            if (bytes_read_size_t < read_size) {
                if (feof(fp)) {
                    printf("  Block %d: Reached end of file (EOF)\n", block_count + 1);
                } else if (bytes_read_size_t > 0) {
                    printf("  Block %d: Partial read %zu bytes\n", block_count + 1, bytes_read_size_t);
                } else {
                    fprintf(stderr, "  Block %d: fread failed\n", block_count + 1);
                }
                break;
            }
            bytes_read = (ssize_t)bytes_read_size_t;
        } else {
            bytes_read = read(fd, read_buf, read_size);
            if (bytes_read < 0) {
                fprintf(stderr, "  Block %d: Read failed at offset %u: %s\n",
                        block_count + 1, (unsigned int)current_offset, strerror(errno));
                goto cleanup;
            }
            if (bytes_read == 0) {
                printf("  Block %d: Reached end of file (EOF)\n", block_count + 1);
                break;
            }
        }

        if (output_path && output_path[0] != '\0') {
            if (use_clib) {
                size_t bytes_written = fwrite(read_buf, 1, bytes_read, out_fp);
                if (bytes_written != (size_t)bytes_read) {
                    fprintf(stderr, "  Block %d: Write to output file failed\n", block_count + 1);
                    goto cleanup;
                }
            } else {
                ssize_t bytes_written = write(out_fd, read_buf, bytes_read);
                if (bytes_written != bytes_read) {
                    fprintf(stderr, "  Block %d: Write to output file failed: %s\n",
                            block_count + 1, strerror(errno));
                    goto cleanup;
                }
            }
        }

        if (skip_verify) {
            current_offset += bytes_read;
            block_count++;
            continue;
        }

        int verify_errors = 0;
        size_t first_error_offset = 0;
        unsigned char first_error_expected = 0;
        unsigned char first_error_actual = 0;

        for (size_t j = 0; j < (size_t)bytes_read; j++) {
            unsigned char expected = (unsigned char)((current_offset + j) & 0xFF);
            if (read_buf[j] != expected) {
                if (verify_errors == 0) {
                    first_error_offset = current_offset + j;
                    first_error_expected = expected;
                    first_error_actual = read_buf[j];
                }
                verify_errors++;
            }
        }

        if (verify_errors == 0) {
            printf("  Block %d: PASSED (offset: 0x%x, size: %ld bytes)\n",
                   block_count + 1, (unsigned int)current_offset, bytes_read);
        } else {
            fprintf(stderr, "  Block %d: FAILED (%d errors, %.2f%%)\n",
                    block_count + 1, verify_errors, (verify_errors * 100.0) / bytes_read);
            fprintf(stderr, "    First error at offset 0x%x: expected 0x%02x, got 0x%02x\n",
                    (unsigned int)first_error_offset, first_error_expected, first_error_actual);
            failed_blocks++;
        }

        current_offset += bytes_read;
        block_count++;
    }

    if (skip_verify) {
        gettimeofday(&end, NULL);
        double time_taken = (end.tv_sec - start.tv_sec) + (end.tv_usec - start.tv_usec) / 1000000.0;
        size_t total_bytes = current_offset - (size_t)seek_pos;
        double speed = (total_bytes / (1024.0 * 1024.0)) / time_taken;
        printf("\nRead time: %.3f s, Speed: %.2f MB/s, Total read: %lu bytes\n", time_taken, speed, (unsigned long)total_bytes);
    }

    printf("\n=== Test Summary ===\n");
    printf("Total blocks read: %d\n", block_count);
    printf("Failed blocks: %d\n", failed_blocks);
    if (failed_blocks == 0) {
        printf("All data verification PASSED\n");
    } else {
        printf("Data verification completed with %d error(s)\n", failed_blocks);
    }

    ret = 0;

cleanup:
    if (use_clib) {
        if (fp) fclose(fp);
        if (out_fp) fclose(out_fp);
        if (read_buf) free(read_buf);
    } else {
        if (fd >= 0) close(fd);
        if (out_fd >= 0) close(out_fd);
        if (use_aligned_buf) {
            if (read_buf) aligned_free(read_buf);
        } else {
            if (raw_buf) free(raw_buf);
        }
    }

    return ret;
}

static void print_udisk_bug_test_help(void)
{
    fprintf(stderr, "Usage: udisk_bug_test -F <file_path> [-O <output_file>] [-i 0|1] [-s <seek_pos>] [-a 0|1] [-v]\n");
    fprintf(stderr, "  -F <file_path>: Input file path (required)\n");
    fprintf(stderr, "  -O <output_file>: Output file path\n");
    fprintf(stderr, "  -i 0: POSIX I/O (default)  -i 1: C library I/O\n");
    fprintf(stderr, "  -s <seek_pos>: Seek position (default: 1081388)\n");
    fprintf(stderr, "  -a 1: 32KB aligned buffer (default)  -a 0: Non-aligned buffer\n");
    fprintf(stderr, "  -v: Read only, skip data verification\n");
}

/** Console entry: run udisk_bug_test. Requires -F <file_path>. */
int storage_device_udisk_bug_test(int argc, char **argv)
{
    char *file_path = NULL;
    char *output_path = NULL;
    int use_clib = 0;
    long long seek_pos = -1;
    int use_aligned_buf = 1;
    int skip_verify = 0;

    if (has_help_flag(argc, argv)) {
        print_udisk_bug_test_help();
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-F") == 0 && i + 1 < argc) {
            file_path = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "-O") == 0 && i + 1 < argc) {
            output_path = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_clib = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_clib = 1;
            i++;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            seek_pos = atoll(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
            if (strcmp(argv[i + 1], "0") == 0) use_aligned_buf = 0;
            else if (strcmp(argv[i + 1], "1") == 0) use_aligned_buf = 1;
            i++;
        } else if (strcmp(argv[i], "-v") == 0) {
            skip_verify = 1;
        }
    }

    if (!file_path) {
        fprintf(stderr, "Error: -F parameter is required\n");
        print_udisk_bug_test_help();
        return -1;
    }

    struct udisk_bug_test_params params;
    memset(&params, 0, sizeof(params));
    strncpy(params.file_path, file_path, sizeof(params.file_path) - 1);
    params.file_path[sizeof(params.file_path) - 1] = '\0';
    if (output_path) {
        strncpy(params.output_path, output_path, sizeof(params.output_path) - 1);
        params.output_path[sizeof(params.output_path) - 1] = '\0';
    }
    params.use_clib = use_clib;
    params.seek_pos = seek_pos;
    params.use_aligned_buf = use_aligned_buf;
    params.skip_verify = skip_verify;

    return run_test_in_thread(udisk_bug_test_wrapper, &params);
}

#include <kernel/lib/console.h>
CONSOLE_CMD(speed, NULL, storage_device_speed_test, CONSOLE_CMD_MODE_SELF,
	    "speed test for storage device [-h] [-t count] [-s size] [-i 0|1] [-a 0|1]")
CONSOLE_CMD(read_speed, NULL, storage_device_read_speed_test, CONSOLE_CMD_MODE_SELF,
	    "read speed test for storage device [-h] [-t count] [-s size] [-r] [-i 0|1] [-a 0|1]")
CONSOLE_CMD(write_speed, NULL, storage_device_write_speed_test, CONSOLE_CMD_MODE_SELF,
	    "write speed test for storage device [-h] [-t count] [-s size] [-r] [-i 0|1] [-a 0|1]")
CONSOLE_CMD(data_verify, NULL, storage_device_data_verify_test, CONSOLE_CMD_MODE_SELF,
	    "data verification test for storage device [-h] [-t count] [-s size]")
CONSOLE_CMD(random_read, NULL, storage_device_random_offset_read_test, CONSOLE_CMD_MODE_SELF,
	    "random offset read test [-h] [-F file] [-t count] [-i 0|1] [-a 0|1] [-s offset] [-v]")
CONSOLE_CMD(udisk_bug_test, NULL, storage_device_udisk_bug_test, CONSOLE_CMD_MODE_SELF,
	    "UDisk bug test [-h] [-F file] [-O output_file] [-i 0|1] [-s seek_pos] [-a 0|1] [-v]")
CONSOLE_CMD(pressure, NULL, storage_device_pressure_test, CONSOLE_CMD_MODE_SELF,
	    "pressure test for storage device [-h] [-t count] [-s size] [-i 0|1] [-a 0|1]")