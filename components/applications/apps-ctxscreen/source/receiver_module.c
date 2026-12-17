#include "receiver_module.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/mount.h>
#include <unistd.h>
#include <kernel/dlfcn.h>
#include <nuttx/mtd/mtd.h>

#define CTXSCREEN_ROMFS_PATH "/hcdemo_files"
#define CTXSCREEN_MODULE_PATH CTXSCREEN_ROMFS_PATH "/ctxscreen.mod"

const ctxscreen_module_api_t *ctxscreen_api;

static int mount_receiver_romfs(void)
{
    static bool mounted;
    if (mounted || access(CTXSCREEN_MODULE_PATH, F_OK) == 0)
        return 0;

    int partition = get_mtd_device_index_nm("eromfs");
    if (partition < 0)
        return ENODEV;

    char device[32];
    snprintf(device, sizeof(device), "/dev/mtdblock%d", partition);
    if (mount(device, CTXSCREEN_ROMFS_PATH, "romfs", MS_RDONLY, NULL) != 0)
        return errno;
    mounted = true;
    return 0;
}

int ctxscreen_load_module(void)
{
    if (ctxscreen_api)
        return 0;

    int err = mount_receiver_romfs();
    if (err) {
        printf("[CTX] ROMFS mount failed at %s, error=%d\n", CTXSCREEN_ROMFS_PATH, err);
        return err;
    }
    if (access(CTXSCREEN_MODULE_PATH, R_OK) != 0) {
        err = errno;
        printf("[CTX] module unavailable: %s, error=%d\n", CTXSCREEN_MODULE_PATH, err);
        return err;
    }

    void *module = dlopen(CTXSCREEN_MODULE_PATH, RTLD_NOW);
    if (!module) {
        printf("[CTX] dlopen failed: %s\n", CTXSCREEN_MODULE_PATH);
        return ENOEXEC;
    }

    ctxscreen_get_module_api_fn get_api =
        (ctxscreen_get_module_api_fn)dlsym(module, "ctxscreen_get_module_api");
    const ctxscreen_module_api_t *api = get_api ? get_api() : NULL;
    if (!api) {
        printf("[CTX] module API unavailable: %s\n", CTXSCREEN_MODULE_PATH);
        dlclose(module);
        return ENOEXEC;
    }

    /* Keep the module loaded while receiver contexts and playback/UI tasks may use it. */
    ctxscreen_api = api;
    printf("[CTX] module loaded: %s\n", CTXSCREEN_MODULE_PATH);
    return 0;
}
