/**
 * @file bt_config_path.h
 * @brief Bluetooth config directory path configuration
 *
 * Set the base directory for bluedroid config files (bt_config.conf, bt_stack.conf, etc.)
 * before initializing the Bluetooth stack. Default on HCRTOS: /media/sda1/bluedroid/
 */

#ifndef BT_CONFIG_PATH_H
#define BT_CONFIG_PATH_H

#ifdef __cplusplus
extern "C" {
#endif

/** Default path for HCRTOS builds */
#define BT_CONFIG_PATH_DEFAULT "/media/sda1/bluedroid/"

/**
 * @brief Set the bluedroid config directory path.
 *        Must be called before bt_adapter_init().
 * @param path Directory path (trailing '/' added if missing), e.g. "/media/sda1/bluedroid"
 */
void bt_config_set_path(const char* path);

/**
 * @brief Get the current bluedroid config directory path.
 * @return Path string (never NULL)
 */
const char* bt_config_get_path(void);

#ifdef __cplusplus
}
#endif

#endif /* BT_CONFIG_PATH_H */
