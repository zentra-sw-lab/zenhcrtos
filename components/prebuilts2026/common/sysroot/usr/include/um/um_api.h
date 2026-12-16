#ifndef __UM_API_H__
#define __UM_API_H__

typedef enum
{
    UM_SLAVE_GADGET_IUM = 1,
    UM_SLAVE_GADGET_IUM_UAC,
    UM_SLAVE_GADGET_WCID_UAC,
    UM_SLAVE_GADGET_IUM_HID,
    UM_SLAVE_GADGET_IUM_UAC_HID,
} um_slave_gadget_type_e;

#define UM_SLAVE_USER_FFS_MAX           5
#define UM_SLAVE_USER_FFS_DEV_NAME_MAX  32

/*
 * Register extra FunctionFS functions to be composited with the usbmirror
 * gadget. The caller must register before starting the slave gadget.
 *
 * On HcRTOS FFS backend, usbmirror adds each dev_name as an hcusb_func_ffs
 * function and calls start() before hcusb_composite_init(). The start()
 * callback owns the user FunctionFS implementation: open /dev/ffs-<dev>/ep0,
 * write descriptors/strings, handle ep0 events, and manage data endpoints.
 *
 * Native RTOS and Linux backends do not support this extension and return
 * -ENOTSUP from the register/unregister APIs.
 */
typedef int (*um_slave_user_ffs_start_cb)(unsigned char usb_port,
        const char *dev_name, void *priv);
typedef void (*um_slave_user_ffs_stop_cb)(unsigned char usb_port,
        const char *dev_name, void *priv);

typedef struct
{
    const char *dev_name;
    um_slave_user_ffs_start_cb start;
    um_slave_user_ffs_stop_cb stop;
    void *priv;
} um_slave_user_ffs_func_t;

int um_slave_user_ffs_register(const um_slave_user_ffs_func_t *funcs, int count);
int um_slave_user_ffs_unregister_all(void);

#endif
